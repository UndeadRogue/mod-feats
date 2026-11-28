/*
 * mod-feats: Paladin feat scripts: Acts of Sacrifice; Clemency's charges (README.release.md "Balance").
 * Our own code on AzerothCore's script API; no upstream script is mirrored. Every other paladin feat is spell data
 * (tools/feats_v6.py).
 */

#include "DataMap.h"
#include "FeatMgr.h"
#include "GameTime.h"
#include "Player.h"
#include "PlayerScript.h"
#include "ScriptMgr.h"
#include "Spell.h"
#include "SpellAuraEffects.h"
#include "SpellInfo.h"
#include "SpellMgr.h"
#include "SpellScript.h"
#include "SpellScriptLoader.h"
#include "feat_common.h"

#include <algorithm>
#include <array>
#include <map>
#include <mutex>
#include <unordered_map>
#include <vector>

using namespace FeatScripts;

namespace
{
    enum PaladinFeatSpells : uint32
    {
        SPELL_FEAT_HOLY_WRATH          = 880007, // passive marker
        SPELL_FEAT_HOLY_WRATH_STUN     = 880008,
        SPELL_FEAT_ACTS_OF_SACRIFICE   = 880009, // passive marker
        SPELL_FEAT_UNBREAKABLE_SPIRIT  = 114154, // s1 = ms off per builder

        SPELL_PALADIN_CRUSADER_STRIKE  = 35395,
        SPELL_PALADIN_HOLY_SHOCK       = 20473,
        SPELL_PALADIN_HAMMER_RIGHTEOUS = 53595,
        SPELL_PALADIN_JUDGEMENT_LIGHT  = 20271,
        SPELL_PALADIN_JUDGEMENT_WISDOM = 53408,
        SPELL_PALADIN_JUDGEMENT_JUSTICE = 53407,
        SPELL_PALADIN_DIVINE_SHIELD    = 642,
        SPELL_PALADIN_DIVINE_PROTECTION = 498,
        SPELL_PALADIN_LAY_ON_HANDS     = 633,

        SPELL_FEAT_CLEMENCY            = 105622, // passive marker: the Hands below have 2 charges
        SPELL_PALADIN_HAND_OF_FREEDOM  = 1044,
        SPELL_PALADIN_HAND_OF_SALVATION = 1038,
    };

    // Clemency (MoP 105622): 3.3.5a has no spell charges, so they are emulated on the spell cooldown. Each Hand keeps
    // a charge count and one recharge timer; a recharge takes the Hand's own cooldown (read from the cooldown the core
    // sets on the cast, so talents that change it apply) and charges come back one at a time, as MoP's did. With a
    // charge left the core's cooldown is removed; with none it is set to end when the next charge is back. State is
    // per session: a relog starts with full charges unless the Hand is on cooldown.
    constexpr uint8 ClemencyMaxCharges = 2;

    struct HandCharges
    {
        uint8 Charges = ClemencyMaxCharges;
        uint64 RechargeEnd = 0; // game time ms; 0 = not recharging
        uint32 Duration = 0;    // ms per charge
        uint32 Generation = 0;  // ties a pending recharge event to this state
    };

    std::mutex sClemencyLock;
    std::unordered_map<ObjectGuid, std::map<uint32, HandCharges>> sClemency;
    uint32 sClemencyGeneration = 0;

    uint64 NowMs()
    {
        return uint64(GameTime::GetGameTimeMS().count());
    }

    // FeatsUI: "CHARGES <spell>:<charges>:<max>:<ms to next charge>:<ms per charge>,..." or "CHARGES -" (no charges).
    void SendClemencyCharges(Player* player)
    {
        if (!player->HasAura(SPELL_FEAT_CLEMENCY))
        {
            sFeatMgr->SendAddon(player, "CHARGES -");
            return;
        }

        std::string line = "CHARGES ";
        uint64 const now = NowMs();
        std::lock_guard<std::mutex> guard(sClemencyLock);
        auto const itr = sClemency.find(player->GetGUID());
        for (uint32 spellId : { SPELL_PALADIN_HAND_OF_FREEDOM, SPELL_PALADIN_HAND_OF_SALVATION })
        {
            HandCharges state;
            if (itr != sClemency.end())
                if (auto const hand = itr->second.find(spellId); hand != itr->second.end())
                    state = hand->second;

            uint64 const remaining = state.RechargeEnd > now ? state.RechargeEnd - now : 0;
            if (line.back() != ' ')
                line += ',';
            line += Acore::StringFormat("{}:{}:{}:{}:{}", spellId, state.Charges, ClemencyMaxCharges, remaining,
                state.Duration);
        }
        sFeatMgr->SendAddon(player, line);
    }

    void ScheduleClemencyRecharge(Player* player, uint32 spellId, uint32 generation, uint64 delay);

    // A charge is back: count it, start the next recharge if one is still missing, and make the Hand usable.
    void ClemencyRecharge(Player* player, uint32 spellId, uint32 generation)
    {
        uint64 next = 0;
        {
            std::lock_guard<std::mutex> guard(sClemencyLock);
            auto const itr = sClemency.find(player->GetGUID());
            if (itr == sClemency.end())
                return;
            auto const hand = itr->second.find(spellId);
            if (hand == itr->second.end() || hand->second.Generation != generation)
                return;

            HandCharges& state = hand->second;
            state.Charges = std::min<uint8>(state.Charges + 1, ClemencyMaxCharges);
            if (state.Charges < ClemencyMaxCharges)
            {
                state.RechargeEnd = NowMs() + state.Duration;
                next = state.Duration;
            }
            else
                state.RechargeEnd = 0;
        }

        if (player->HasSpellCooldown(spellId))
            player->RemoveSpellCooldown(spellId, true);
        if (next)
            ScheduleClemencyRecharge(player, spellId, generation, next);
        SendClemencyCharges(player);
    }

    void ScheduleClemencyRecharge(Player* player, uint32 spellId, uint32 generation, uint64 delay)
    {
        Later(player, [player, spellId, generation]() { ClemencyRecharge(player, spellId, generation); },
            std::chrono::milliseconds(delay));
    }

    // After a Hand is cast (the core has just set its full cooldown): spend a charge.
    void ClemencyHandUsed(Player* player, uint32 spellId)
    {
        if (!player->HasAura(SPELL_FEAT_CLEMENCY))
        {
            std::lock_guard<std::mutex> guard(sClemencyLock);
            sClemency.erase(player->GetGUID());
            return;
        }

        uint32 const cooldown = player->GetSpellCooldownDelay(spellId);
        if (!cooldown)
            return;

        uint8 charges;
        uint64 remaining;
        uint32 generation;
        bool schedule = false;
        {
            std::lock_guard<std::mutex> guard(sClemencyLock);
            HandCharges& state = sClemency[player->GetGUID()][spellId];
            if (!state.Generation)
                state.Generation = ++sClemencyGeneration;
            if (state.Charges)
                --state.Charges;

            uint64 const now = NowMs();
            if (!state.RechargeEnd)
            {
                state.Duration = cooldown;
                state.RechargeEnd = now + cooldown;
                schedule = true;
            }
            charges = state.Charges;
            remaining = state.RechargeEnd > now ? state.RechargeEnd - now : 0;
            generation = state.Generation;
        }

        if (charges)
            player->RemoveSpellCooldown(spellId, true);
        else
            player->ModifySpellCooldown(spellId, int32(remaining) - int32(cooldown));
        if (schedule)
            ScheduleClemencyRecharge(player, spellId, generation, remaining);
        SendClemencyCharges(player);
    }
}

// 4987 - Cleanse with Acts of Sacrifice: cleansing yourself also removes one snare or root.
class spell_feat_acts_of_sacrifice : public SpellScript
{
    PrepareSpellScript(spell_feat_acts_of_sacrifice);

    void HandleAfterHit()
    {
        Unit* caster = GetCaster();
        if (!caster || GetHitUnit() != caster || !caster->HasAura(SPELL_FEAT_ACTS_OF_SACRIFICE))
            return;

        uint32 const mask = (1 << MECHANIC_SNARE) | (1 << MECHANIC_ROOT);
        for (auto const& [id, aurApp] : caster->GetAppliedAuras())
        {
            Aura* aura = aurApp->GetBase();
            if (!aurApp->IsPositive() && (aura->GetSpellInfo()->GetAllEffectsMechanicMask() & mask))
            {
                caster->RemoveAura(aurApp, AURA_REMOVE_BY_ENEMY_SPELL);
                return;
            }
        }
    }

    void Register() override
    {
        AfterHit += SpellHitFn(spell_feat_acts_of_sacrifice::HandleAfterHit);
    }
};

// 1044 Hand of Freedom, 1038 Hand of Salvation with Clemency: spend a charge once the core has set the cooldown.
class spell_feat_clemency_hand : public SpellScript
{
    PrepareSpellScript(spell_feat_clemency_hand);

    void HandleAfterCast()
    {
        Player* player = GetCaster() ? GetCaster()->ToPlayer() : nullptr;
        if (!player)
            return;

        uint32 const spellId = GetSpellInfo()->Id;
        Later(player, [player, spellId]() { ClemencyHandUsed(player, spellId); });
    }

    void Register() override
    {
        AfterCast += SpellCastFn(spell_feat_clemency_hand::HandleAfterCast);
    }
};

// Clemency's charge state is per session; FeatsUI gets it with every state update (HELLO, picks, resets).
class FeatClemencyPlayerScript : public PlayerScript
{
public:
    FeatClemencyPlayerScript() : PlayerScript("FeatClemencyPlayerScript", { PLAYERHOOK_ON_LOGOUT }) { }

    void OnPlayerLogout(Player* player) override
    {
        std::lock_guard<std::mutex> guard(sClemencyLock);
        sClemency.erase(player->GetGUID());
    }
};

void AddSC_feat_spells_paladin()
{
    RegisterSpellScript(spell_feat_acts_of_sacrifice);
    RegisterSpellScript(spell_feat_clemency_hand);
    new FeatClemencyPlayerScript();
    sFeatMgr->AddStateListener([](Player* player)
    {
        if (player->getClass() == CLASS_PALADIN)
            SendClemencyCharges(player);
    });
}
