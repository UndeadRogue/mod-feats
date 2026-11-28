/*
 * mod-feats: Shaman feat scripts (Feats v6, ANALYSIS.md D22): Earthgrab, Frozen Power (MoP version), Totemic
 * Projection. Our own code on AzerothCore's script API; no upstream script is mirrored. Every other feat is spell data
 * (tools/feats_v6.py).
 */

#include "DBCStores.h"
#include "ObjectAccessor.h"
#include "Player.h"
#include "ScriptMgr.h"
#include "Spell.h"
#include "SpellAuras.h"
#include "SpellInfo.h"
#include "SpellMgr.h"
#include "SpellScript.h"
#include "SpellScriptLoader.h"
#include "UnitScript.h"
#include "feat_common.h"

#include <vector>

using namespace FeatScripts;

namespace
{
    enum ShamanFeatSpells : uint32
    {
        SPELL_FEAT_EARTHGRAB          = 880035, // passive marker
        SPELL_FEAT_EARTHGRAB_ROOT     = 880036,
        SPELL_FEAT_EARTHGRAB_IMMUNE   = 880037,

        SPELL_SHAMAN_EARTHBIND        = 3600,   // the totem's pulse
        SPELL_SHAMAN_FROZEN_POWER_ROOT = 63685, // Freeze, 5 s root
        SPELL_SHAMAN_MANA_TIDE        = 16190,
        SPELL_SHAMAN_FIRE_ELEMENTAL   = 2894,
        SPELL_SHAMAN_EARTH_ELEMENTAL  = 2062,
    };
}

// Earthgrab (MoP Earthgrab Totem as an Earthbind enhancement): the first Earthbind pulse on an enemy also roots it for
// 5 s; it cannot be rooted that way again for 15 s.
class FeatEarthgrabUnitScript : public UnitScript
{
public:
    FeatEarthgrabUnitScript() : UnitScript("FeatEarthgrabUnitScript", true, { UNITHOOK_ON_AURA_APPLY }) { }

    void OnAuraApply(Unit* unit, Aura* aura) override
    {
        if (aura->GetId() != SPELL_SHAMAN_EARTHBIND || unit->HasAura(SPELL_FEAT_EARTHGRAB_IMMUNE))
            return;

        Player* owner = OwnerPlayer(aura->GetCaster());
        if (!owner || !owner->HasAura(SPELL_FEAT_EARTHGRAB))
            return;

        owner->CastSpell(unit, SPELL_FEAT_EARTHGRAB_ROOT, true);
        owner->CastSpell(unit, SPELL_FEAT_EARTHGRAB_IMMUNE, true);
    }
};

// 880063 - Frozen Power (feat, MoP version): Frost Shock roots its target for 5 s at any range (s2 % chance, 100);
// the 3.3.5 rank's script refuses targets within 15 yd, so the feat spell has its own.
class spell_feat_frozen_power : public AuraScript
{
    PrepareAuraScript(spell_feat_frozen_power);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_SHAMAN_FROZEN_POWER_ROOT });
    }

    bool CheckProc(ProcEventInfo& eventInfo)
    {
        return eventInfo.GetActionTarget() && roll_chance_i(GetEffect(EFFECT_1)->GetAmount());
    }

    void HandleProc(AuraEffect const* aurEff, ProcEventInfo& eventInfo)
    {
        PreventDefaultAction();
        if (Unit* target = eventInfo.GetActionTarget())
            GetTarget()->CastSpell(target, SPELL_SHAMAN_FROZEN_POWER_ROOT, true, nullptr, aurEff);
    }

    void Register() override
    {
        DoCheckProc += AuraCheckProcFn(spell_feat_frozen_power::CheckProc);
        OnEffectProc += AuraEffectProcFn(spell_feat_frozen_power::HandleProc, EFFECT_1, SPELL_AURA_DUMMY);
    }
};

// 108287 - Totemic Projection: the shaman's active totems move to the targeted point, keeping their arrangement
// around their centre (MoP relocates them around an anchor). Their area auras follow on the next update.
class spell_feat_totemic_projection : public SpellScript
{
    PrepareSpellScript(spell_feat_totemic_projection);

    void HandleDummy(SpellEffIndex /*effIndex*/)
    {
        Unit* caster = GetCaster();
        WorldLocation const* dest = GetHitDest();
        if (!caster || !dest)
            return;

        std::vector<Creature*> totems;
        float cx = 0.0f, cy = 0.0f;
        for (uint8 slot = SUMMON_SLOT_TOTEM_FIRE; slot < MAX_TOTEM_SLOT; ++slot)
        {
            if (!caster->m_SummonSlot[slot])
                continue;
            Creature* totem = ObjectAccessor::GetCreature(*caster, caster->m_SummonSlot[slot]);
            if (!totem || !totem->IsTotem() || !totem->IsAlive())
                continue;
            totems.push_back(totem);
            cx += totem->GetPositionX();
            cy += totem->GetPositionY();
        }
        if (totems.empty())
            return;

        cx /= totems.size();
        cy /= totems.size();
        for (Creature* totem : totems)
        {
            float x = dest->GetPositionX() + totem->GetPositionX() - cx;
            float y = dest->GetPositionY() + totem->GetPositionY() - cy;
            float z = dest->GetPositionZ();
            totem->UpdateAllowedPositionZ(x, y, z);
            totem->NearTeleportTo(x, y, z, totem->GetOrientation());
        }
    }

    void Register() override
    {
        OnEffectHit += SpellEffectFn(spell_feat_totemic_projection::HandleDummy, EFFECT_0, SPELL_EFFECT_DUMMY);
    }
};

void AddSC_feat_spells_shaman()
{
    RegisterSpellScript(spell_feat_frozen_power);
    RegisterSpellScript(spell_feat_totemic_projection);
    new FeatEarthgrabUnitScript();
}
