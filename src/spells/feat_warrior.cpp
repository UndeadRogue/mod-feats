/*
 * mod-feats: Warrior feat scripts (Feats v6, ANALYSIS.md D22): Heroic Leap's landing, Staggering Shout, Enraged
 * Speed, Impending Victory.
 * Our own code on AzerothCore's script API; no upstream script is mirrored. Every other feat is spell data
 * (tools/feats_v6.py).
 */

#include "DataMap.h"
#include "MoveSpline.h"
#include "Player.h"
#include "PlayerScript.h"
#include "ScriptMgr.h"
#include "Spell.h"
#include "SpellAuraEffects.h"
#include "SpellInfo.h"
#include "SpellScript.h"
#include "SpellScriptLoader.h"
#include "UnitScript.h"
#include "feat_common.h"

#include <algorithm>
#include <array>

using namespace FeatScripts;

namespace
{
    enum WarriorFeatSpells : uint32
    {
        SPELL_FEAT_ENRAGED_SPEED          = 880000, // passive marker
        SPELL_FEAT_ENRAGED_SPEED_BUFF     = 880001, // aura 31 +20 %, 4 s
        SPELL_FEAT_ENRAGED_SPEED_COOLDOWN = 880002, // 20 s internal cooldown
        SPELL_FEAT_RUDE_INTERRUPTION      = 880004, // passive marker
        SPELL_FEAT_RUDE_INTERRUPTION_BUFF = 86663,
        SPELL_FEAT_IMPENDING_VICTORY      = 103840,
        SPELL_FEAT_HEROIC_LEAP_LANDING    = 880069, // 52174 without effects: the landing burst, visual only
        SPELL_WARRIOR_VICTORIOUS          = 32216,  // the core's "killed something worth it" state for Victory Rush

        SPELL_WARRIOR_RECKLESSNESS        = 1719,
        SPELL_WARRIOR_SHIELD_WALL         = 871,
        SPELL_WARRIOR_BLADESTORM          = 46924,
        SPELL_WARRIOR_RETALIATION         = 20230,
    };
}

// 880064 - Heroic Leap: casts the landing burst 880069 when the jump ends (MoP's 52174 lands with the warrior; ours
// has no damage, so it is a visual-only spell). Skipped when another movement replaced the jump (knockback, death).
class spell_feat_heroic_leap : public SpellScript
{
    PrepareSpellScript(spell_feat_heroic_leap);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_FEAT_HEROIC_LEAP_LANDING });
    }

    void HandleJump(SpellEffIndex /*effIndex*/)
    {
        // The core starts the jump spline after this handler: read it on the next world tick.
        Unit* caster = GetCaster();
        Later(caster, [caster]()
        {
            if (caster->movespline->Finalized())
                return;
            uint32 splineId = caster->movespline->GetId();
            Later(caster, [caster, splineId]()
            {
                if (caster->IsAlive() && caster->movespline->GetId() == splineId)
                    caster->CastSpell(caster, SPELL_FEAT_HEROIC_LEAP_LANDING, true);
            }, std::chrono::milliseconds(std::max<int32>(caster->movespline->timeElapsed(), 1)));
        });
    }

    void Register() override
    {
        OnEffectHit += SpellEffectFn(spell_feat_heroic_leap::HandleJump, EFFECT_0, SPELL_EFFECT_JUMP_DEST);
    }
};

// 107566 - Staggering Shout: only roots enemies that already carry a snare of the caster.
class spell_feat_staggering_shout : public SpellScript
{
    PrepareSpellScript(spell_feat_staggering_shout);

    void FilterTargets(std::list<WorldObject*>& targets)
    {
        ObjectGuid casterGuid = GetCaster()->GetGUID();
        targets.remove_if([casterGuid](WorldObject* object)
        {
            Unit* unit = object->ToUnit();
            return !unit || !unit->HasAuraTypeWithCaster(SPELL_AURA_MOD_DECREASE_SPEED, casterGuid);
        });
    }

    void Register() override
    {
        OnObjectAreaTargetSelect += SpellObjectAreaTargetSelectFn(spell_feat_staggering_shout::FilterTargets, EFFECT_0,
            TARGET_UNIT_SRC_AREA_ENEMY);
    }
};

// 880000 - Enraged Speed: gaining an Enrage effect gives +20 % speed for 4 s, at most once every 20 s (D19 default).
class FeatEnragedSpeedUnitScript : public UnitScript
{
public:
    FeatEnragedSpeedUnitScript() : UnitScript("FeatEnragedSpeedUnitScript", true, { UNITHOOK_ON_AURA_APPLY }) { }

    void OnAuraApply(Unit* unit, Aura* aura) override
    {
        if (!unit->IsPlayer() || unit->getClass() != CLASS_WARRIOR)
            return;

        SpellInfo const* info = aura->GetSpellInfo();
        if (info->Dispel != DISPEL_ENRAGE || !info->IsPositive() || !unit->HasAura(SPELL_FEAT_ENRAGED_SPEED)
            || unit->HasAura(SPELL_FEAT_ENRAGED_SPEED_COOLDOWN))
            return;

        unit->CastSpell(unit, SPELL_FEAT_ENRAGED_SPEED_BUFF, true);
        unit->CastSpell(unit, SPELL_FEAT_ENRAGED_SPEED_COOLDOWN, true);
    }
};

// 103840 - Impending Victory: a kill that yields experience or honor resets its cooldown. The core marks such a kill
// with the Victorious aura (32216, Victory Rush's state), so its application is the trigger.
class FeatImpendingVictoryUnitScript : public UnitScript
{
public:
    FeatImpendingVictoryUnitScript() : UnitScript("FeatImpendingVictoryUnitScript", true, { UNITHOOK_ON_AURA_APPLY })
    { }

    void OnAuraApply(Unit* unit, Aura* aura) override
    {
        if (aura->GetId() != SPELL_WARRIOR_VICTORIOUS || !unit->IsPlayer())
            return;

        Player* player = unit->ToPlayer();
        if (player->HasSpell(SPELL_FEAT_IMPENDING_VICTORY) && player->HasSpellCooldown(SPELL_FEAT_IMPENDING_VICTORY))
            player->RemoveSpellCooldown(SPELL_FEAT_IMPENDING_VICTORY, true);
    }
};

void AddSC_feat_spells_warrior()
{
    RegisterSpellScript(spell_feat_heroic_leap);
    RegisterSpellScript(spell_feat_staggering_shout);
    new FeatEnragedSpeedUnitScript();
    new FeatImpendingVictoryUnitScript();
}
