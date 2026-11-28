/*
 * mod-feats: Rogue feat scripts: Cloak and Dagger; Deadened Nerves and Cheat Death (BUILD.md "Rogue row 3
 * rebalance").
 * Our own code on AzerothCore's script API; no upstream script is mirrored. Every other rogue feat is spell data
 * (tools/feats_v6.py).
 */

#include "AllSpellScript.h"
#include "Player.h"
#include "PlayerScript.h"
#include "ScriptMgr.h"
#include "Spell.h"
#include "SpellAuraEffects.h"
#include "SpellAuras.h"
#include "SpellInfo.h"
#include "SpellMgr.h"
#include "SpellScript.h"
#include "SpellScriptLoader.h"
#include "UnitScript.h"
#include "feat_common.h"

#include <algorithm>
#include <array>

using namespace FeatScripts;

namespace
{
    enum RogueFeatSpells : uint32
    {
        SPELL_FEAT_CLOAK_AND_DAGGER = 138106, // passive (range +25 on the openers)
        SPELL_FEAT_SHADOWSTEP_TELEPORT = 880062, // Shadowstep's teleport behind the target (36563 copy, no buffs)
        SPELL_FEAT_GLYPH_OF_KICK    = 880017, // s1 cooldown +4 s (modifier), s2 ms off on a successful interrupt
        SPELL_FEAT_COMBO_RESERVE    = 114015, // passive marker
        SPELL_FEAT_COMBO_STACKS     = 880019, // stored combo points (stacks)

        SPELL_ROGUE_KICK            = 1766,
        SPELL_ROGUE_AMBUSH          = 8676,
        SPELL_ROGUE_GARROTE         = 703,
        SPELL_ROGUE_CHEAP_SHOT      = 1833,

        SPELL_FEAT_DEADENED_NERVES  = 31383, // moved talent 1723, max rank; s2 = extra % off creature damage
        SPELL_ROGUE_CHEAT_DEATH_CD  = 31231, // the core's Cheat Death spell cooldown (spell_rog_cheat_death)
        SPELL_ROGUE_CHEATING_DEATH  = 45182, // the core casts it when Cheat Death triggers
    };

    constexpr std::array<uint32, 3> Openers = { SPELL_ROGUE_AMBUSH, SPELL_ROGUE_GARROTE, SPELL_ROGUE_CHEAP_SHOT };

    constexpr uint32 CheatDeathFeatCooldownMs = 90 * IN_MILLISECONDS; // MoP Cheated Death 45181; 3.3.5: 60 s

    // The opener's own cast checks that do not depend on range or position, run before Cloak and Dagger teleports:
    // a hostile, non-immune target, enough energy, no stun/silence/pacify, and stealth (or an aura that lifts the
    // form requirement, as Shadow Dance does), the same tests as Spell::CheckCast. Without them the teleport happened
    // even when the opener then failed, a free gap closer.
    bool OpenerWouldCast(Spell* spell, Player* player, Unit* target)
    {
        SpellInfo const* info = spell->GetSpellInfo();
        if (!player->IsValidAttackTarget(target) || target->IsImmunedToSpell(info)
            || spell->CheckCasterAuras(false) != SPELL_CAST_OK)
            return false;

        if (info->PowerType == POWER_ENERGY
            && player->GetPower(POWER_ENERGY) < info->CalcPowerCost(player, info->GetSchoolMask(), spell))
            return false;

        for (AuraEffect const* ignore : player->GetAuraEffectsByType(SPELL_AURA_MOD_IGNORE_SHAPESHIFT))
            if (ignore->IsAffectedOnSpell(info))
                return true;

        if (info->CheckShapeshift(player->GetShapeshiftForm()) != SPELL_CAST_OK)
            return false;

        return !info->HasAttribute(SPELL_ATTR0_ONLY_STEALTHED) || player->HasStealthAura();
    }

    // Deadened Nerves' creature-only part. A creature is an attacker that is not a player, nor a player's pet, totem
    // or charmed creature; an unknown attacker (a despawned caster's damage over time) gets no extra reduction.
    void ApplyDeadenedNerves(Unit* target, Unit* attacker, uint32& damage)
    {
        if (!damage || !attacker || !target->IsPlayer() || target->getClass() != CLASS_ROGUE || OwnerPlayer(attacker))
            return;

        if (AuraEffect const* aurEff = target->GetAuraEffect(SPELL_FEAT_DEADENED_NERVES, EFFECT_1))
            damage = CalculatePct(damage, 100 - std::clamp(aurEff->GetAmount(), 0, 100));
    }
}

// Ambush, Garrote, Cheap Shot with Cloak and Dagger: from beyond melee range (the feat adds 25 yd), the rogue is first
// teleported behind the target and the opener is cast again once there. The 3.3.5 core checks "behind" in CheckCast,
// before any spell script, and a player's near teleport completes on the client's acknowledgement, so the opener cannot
// be cast in the same step.
class FeatCloakAndDaggerSpellScript : public AllSpellScript
{
public:
    FeatCloakAndDaggerSpellScript() : AllSpellScript("FeatCloakAndDaggerSpellScript", { ALLSPELLHOOK_CAN_PREPARE }) { }

    bool CanPrepare(Spell* spell, SpellCastTargets const* targets, AuraEffect const* triggeredByAura) override
    {
        if (triggeredByAura || spell->IsTriggered())
            return true;

        Player* player = spell->GetCaster() ? spell->GetCaster()->ToPlayer() : nullptr;
        if (!player || player->getClass() != CLASS_ROGUE)
            return true;

        uint32 const spellId = spell->GetSpellInfo()->Id;
        if (std::find(Openers.begin(), Openers.end(), sSpellMgr->GetFirstSpellInChain(spellId)) == Openers.end()
            || !player->HasAura(SPELL_FEAT_CLOAK_AND_DAGGER))
            return true;

        Unit* target = targets->GetUnitTarget();
        if (!target || player->IsWithinMeleeRange(target) || !player->IsWithinLOSInMap(target)
            || !player->IsWithinDist(target, 30.0f) || !OpenerWouldCast(spell, player, target))
            return true;

        // Shadowstep's own teleport (880062: 36563 without its damage and threat buffs), so the landing spot is the
        // core's TARGET_DEST_TARGET_BACK with its wall and object check, exactly as Shadowstep's.
        player->CastSpell(target, SPELL_FEAT_SHADOWSTEP_TELEPORT, true);

        ObjectGuid const targetGuid = target->GetGUID();
        Later(player, [player, targetGuid, spellId]()
        {
            if (Unit* unit = ObjectAccessor::GetUnit(*player, targetGuid))
                player->CastSpell(unit, spellId, TRIGGERED_IGNORE_GCD);
        }, 300ms);
        return false;
    }
};

// 31383 - Deadened Nerves (feat): the 3.3.5 -6 % on all damage (effect 0) plus -s2 % on damage from creatures, so
// PvP keeps the 3.3.5 value (V6-DECISIONS.md, rogue row 3). Covers melee swings, spell hits and damage-over-time ticks;
// heals passing through the periodic hook are skipped. The aura's own -6 % applies in the core's damage-taken bonus,
// so the two multiply (about -11.6 % from creatures).
class FeatDeadenedNervesUnitScript : public UnitScript
{
public:
    FeatDeadenedNervesUnitScript() : UnitScript("FeatDeadenedNervesUnitScript", true,
        { UNITHOOK_MODIFY_MELEE_DAMAGE, UNITHOOK_MODIFY_SPELL_DAMAGE_TAKEN,
          UNITHOOK_MODIFY_PERIODIC_DAMAGE_AURAS_TICK })
    { }

    void ModifyMeleeDamage(Unit* target, Unit* attacker, uint32& damage) override
    {
        ApplyDeadenedNerves(target, attacker, damage);
    }

    void ModifySpellDamageTaken(Unit* target, Unit* attacker, int32& damage, SpellInfo const* /*spellInfo*/) override
    {
        if (damage <= 0)
            return;

        uint32 amount = uint32(damage);
        ApplyDeadenedNerves(target, attacker, amount);
        damage = int32(amount);
    }

    void ModifyPeriodicDamageAurasTick(Unit* target, Unit* attacker, uint32& damage,
        SpellInfo const* spellInfo) override
    {
        if (spellInfo && spellInfo->IsPositive())
            return;

        ApplyDeadenedNerves(target, attacker, damage);
    }
};

// 31230 - Cheat Death (feat): MoP's 90 s internal cooldown (every spec, as MoP) instead of 3.3.5's 1 min
// (V6-DECISIONS.md, rogue row 3). The core's absorb script (spell_rog_cheat_death) casts Cheating Death and then sets
// the 1 min cooldown, so the longer one is set on the next tick.
class FeatCheatDeathUnitScript : public UnitScript
{
public:
    FeatCheatDeathUnitScript() : UnitScript("FeatCheatDeathUnitScript", true, { UNITHOOK_ON_AURA_APPLY }) { }

    void OnAuraApply(Unit* unit, Aura* aura) override
    {
        if (aura->GetId() != SPELL_ROGUE_CHEATING_DEATH || !unit->IsPlayer())
            return;

        Player* player = unit->ToPlayer();
        Later(player, [player]()
        {
            player->AddSpellCooldown(SPELL_ROGUE_CHEAT_DEATH_CD, 0, CheatDeathFeatCooldownMs);
        });
    }
};

void AddSC_feat_spells_rogue()
{
    new FeatCloakAndDaggerSpellScript();
    new FeatDeadenedNervesUnitScript();
    new FeatCheatDeathUnitScript();
}
