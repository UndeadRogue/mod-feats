/*
 * mod-feats: Mage feat scripts (Feats v6, ANALYSIS.md D22): Alter Time, Momentum, Ring of Frost, Frostjaw, Greater
 * Invisibility. Our own code on AzerothCore's script API; no upstream script is mirrored. Every other feat is spell
 * data (tools/feats_v6.py).
 */

#include "DynamicObject.h"
#include "Player.h"
#include "ScriptMgr.h"
#include "Spell.h"
#include "SpellAuraEffects.h"
#include "SpellAuras.h"
#include "SpellInfo.h"
#include "SpellMgr.h"
#include "SpellScript.h"
#include "SpellScriptLoader.h"
#include "WorldPacket.h"
#include "feat_common.h"

#include <cmath>
#include <mutex>
#include <unordered_map>
#include <unordered_set>

using namespace FeatScripts;

namespace
{
    enum MageFeatSpells : uint32
    {
        SPELL_FEAT_ALTER_TIME        = 108978,
        SPELL_FEAT_ALTER_TIME_AURA   = 110909, // 6 s
        SPELL_FEAT_ALTER_TIME_RETURN = 127140, // the recast, swapped in while the aura is up
        SPELL_FEAT_MOMENTUM          = 880067, // passive marker (MoP Glyph of Momentum)
        SPELL_FEAT_RING_OF_FROST_FREEZE = 82691,
    };

    constexpr uint32 RingOfFrostArmingMs = 2000; // MoP 5.2.0
    constexpr uint32 RingOfFrostMaxTargets = 10; // MoP 5.1.0
    constexpr float RingOfFrostBand = 2.0f;      // the ring's edge: the outer 2 yd of its 10 yd radius
    constexpr int32 RingOfFrostPlayerPct = 80;   // Cataclysm 4.0.6: 8 s of the 10 s freeze on players
    constexpr uint8 GreaterInvisibilityDots = 2; // MoP: damage over time effects removed
    constexpr float AlterTimeMaxDistance = 100.0f; // MoP: no return from farther than this (LoA spell_mage_alter_time)

    // Alter Time: where and how healthy each mage was when the mark was set.
    struct AlterTimeMark
    {
        WorldLocation Location;
        uint32 Health = 0;
    };

    std::mutex sAlterTimeLock;
    std::unordered_map<ObjectGuid, AlterTimeMark> sAlterTimeMarks;

    // Ring of Frost: the targets each ring (dynamic object) has already frozen.
    std::mutex sRingLock;
    std::unordered_map<ObjectGuid, std::unordered_set<ObjectGuid>> sRingTargets;

    void SendSuperceded(Player* player, uint32 oldSpell, uint32 newSpell)
    {
        WorldPacket data(SMSG_SUPERCEDED_SPELL, 4 + 4);
        data << uint32(oldSpell);
        data << uint32(newSpell);
        player->SendDirectMessage(&data);
    }
}

// 108978 - Alter Time: marks the mage's place and health; the 110909 aura it triggers does the rest.
class spell_feat_alter_time_mark : public SpellScript
{
    PrepareSpellScript(spell_feat_alter_time_mark);

    void HandleCast()
    {
        Unit* caster = GetCaster();
        if (!caster)
            return;

        AlterTimeMark mark;
        mark.Location.WorldRelocate(caster->GetMapId(), caster->GetPositionX(), caster->GetPositionY(),
            caster->GetPositionZ(), caster->GetOrientation());
        mark.Health = caster->GetHealth();
        std::lock_guard<std::mutex> guard(sAlterTimeLock);
        sAlterTimeMarks[caster->GetGUID()] = mark;
    }

    void Register() override
    {
        OnCast += SpellCastFn(spell_feat_alter_time_mark::HandleCast);
    }
};

// 110909 - Alter Time (aura): while it is up the button is the return spell 127140 (SMSG_SUPERCEDED_SPELL, as the
// module's replacing feats); when it ends, by expiry or by the recast, the mage returns to the mark. Death negates it,
// and an aura restored at login (no mark in this session) is dropped.
class spell_feat_alter_time : public AuraScript
{
    PrepareAuraScript(spell_feat_alter_time);

    void HandleApply(AuraEffect const* /*aurEff*/, AuraEffectHandleModes /*mode*/)
    {
        Player* player = GetTarget()->ToPlayer();
        if (!player)
            return;

        bool marked;
        {
            std::lock_guard<std::mutex> guard(sAlterTimeLock);
            marked = sAlterTimeMarks.count(player->GetGUID()) != 0;
        }
        if (!marked)
        {
            Later(player, [player]() { player->RemoveAurasDueToSpell(SPELL_FEAT_ALTER_TIME_AURA); });
            return;
        }

        player->learnSpell(SPELL_FEAT_ALTER_TIME_RETURN, true);
        SendSuperceded(player, SPELL_FEAT_ALTER_TIME, SPELL_FEAT_ALTER_TIME_RETURN);
    }

    void HandleRemove(AuraEffect const* /*aurEff*/, AuraEffectHandleModes /*mode*/)
    {
        Player* player = GetTarget()->ToPlayer();
        if (!player)
            return;

        AlterTimeMark mark;
        bool marked = false;
        {
            std::lock_guard<std::mutex> guard(sAlterTimeLock);
            auto itr = sAlterTimeMarks.find(player->GetGUID());
            if (itr != sAlterTimeMarks.end())
            {
                mark = itr->second;
                marked = true;
                sAlterTimeMarks.erase(itr);
            }
        }

        if (player->HasSpell(SPELL_FEAT_ALTER_TIME_RETURN))
        {
            SendSuperceded(player, SPELL_FEAT_ALTER_TIME_RETURN, SPELL_FEAT_ALTER_TIME);
            player->removeSpell(SPELL_FEAT_ALTER_TIME_RETURN, SPEC_MASK_ALL, true);
        }

        AuraRemoveMode removeMode = GetTargetApplication()->GetRemoveMode();
        // MoP negates the return at long distance: the mage's past self must be within 100 yd.
        if (!marked || removeMode == AURA_REMOVE_BY_DEATH || !player->IsAlive()
            || mark.Location.GetMapId() != player->GetMapId()
            || !player->IsWithinDist3d(&mark.Location, AlterTimeMaxDistance))
            return;

        player->SetHealth(std::min(mark.Health, player->GetMaxHealth()));
        player->NearTeleportTo(mark.Location.GetPositionX(), mark.Location.GetPositionY(),
            mark.Location.GetPositionZ(), mark.Location.GetOrientation());
    }

    void Register() override
    {
        AfterEffectApply += AuraEffectApplyFn(spell_feat_alter_time::HandleApply, EFFECT_0, SPELL_AURA_DUMMY,
            AURA_EFFECT_HANDLE_REAL);
        AfterEffectRemove += AuraEffectRemoveFn(spell_feat_alter_time::HandleRemove, EFFECT_0, SPELL_AURA_DUMMY,
            AURA_EFFECT_HANDLE_REAL);
    }
};

// 127140 - Alter Time (return): ends the aura now, which returns the mage.
class spell_feat_alter_time_return : public SpellScript
{
    PrepareSpellScript(spell_feat_alter_time_return);

    void HandleDummy(SpellEffIndex /*effIndex*/)
    {
        if (Unit* caster = GetCaster())
            caster->RemoveAurasDueToSpell(SPELL_FEAT_ALTER_TIME_AURA, ObjectGuid::Empty, 0, AURA_REMOVE_BY_CANCEL);
    }

    void Register() override
    {
        OnEffectHit += SpellEffectFn(spell_feat_alter_time_return::HandleDummy, EFFECT_0, SPELL_EFFECT_DUMMY);
    }
};

// 1953 - Blink with Momentum (MoP Glyph of Momentum): the mage blinks the way it is moving (forward, backward,
// strafing or diagonal) instead of the way it faces; standing still it blinks forward as usual. The facing is kept.
class spell_feat_blink_momentum : public SpellScript
{
    PrepareSpellScript(spell_feat_blink_momentum);

    void ChangeDestination(SpellDestination& dest)
    {
        Unit* caster = GetCaster();
        if (!caster || !caster->HasAura(SPELL_FEAT_MOMENTUM))
            return;

        uint32 const flags = caster->GetUnitMovementFlags();
        float dx = 0.0f, dy = 0.0f;
        if (flags & MOVEMENTFLAG_FORWARD)
            dx += 1.0f;
        if (flags & MOVEMENTFLAG_BACKWARD)
            dx -= 1.0f;
        if (flags & MOVEMENTFLAG_STRAFE_LEFT)
            dy += 1.0f;
        if (flags & MOVEMENTFLAG_STRAFE_RIGHT)
            dy -= 1.0f;
        if ((dx == 0.0f && dy == 0.0f) || (dx > 0.0f && dy == 0.0f))
            return;

        float const dist = GetSpellInfo()->Effects[EFFECT_0].CalcRadius(caster);
        Position pos = caster->GetPosition();
        caster->MovePositionToFirstCollision(pos, dist, std::atan2(dy, dx));
        pos.SetOrientation(caster->GetOrientation());
        dest.Relocate(pos);
    }

    void Register() override
    {
        OnDestinationTargetSelect += SpellDestinationTargetSelectFn(spell_feat_blink_momentum::ChangeDestination,
            EFFECT_0, TARGET_DEST_CASTER_FRONT_LEAP);
    }
};

// 113724 - Ring of Frost: a 100 ms periodic dummy on enemies within the ring's 10 yd. After the 2 s arming period an
// enemy in the edge band (crossing the ring, in or out) is frozen (82691), once per ring, at most 10 per ring.
class spell_feat_ring_of_frost : public AuraScript
{
    PrepareAuraScript(spell_feat_ring_of_frost);

    void HandlePeriodic(AuraEffect const* aurEff)
    {
        Aura* aura = GetAura();
        Unit* caster = GetCaster();
        Unit* target = GetTarget();
        if (!caster || !target || aura->GetType() != DYNOBJ_AURA_TYPE
            || uint32(aura->GetMaxDuration() - aura->GetDuration()) < RingOfFrostArmingMs
            || target->HasAura(SPELL_FEAT_RING_OF_FROST_FREEZE))
            return;

        DynamicObject* ring = aura->GetDynobjOwner();
        float const radius = aurEff->GetSpellInfo()->Effects[EFFECT_0].CalcRadius(caster);
        float const dist = target->GetExactDist2d(ring);
        if (dist < radius - RingOfFrostBand || dist > radius)
            return;

        {
            std::lock_guard<std::mutex> guard(sRingLock);
            if (sRingTargets.size() > 1000)
                sRingTargets.clear();
            std::unordered_set<ObjectGuid>& frozen = sRingTargets[ring->GetGUID()];
            if (frozen.size() >= RingOfFrostMaxTargets || !frozen.insert(target->GetGUID()).second)
                return;
        }

        caster->CastSpell(target, SPELL_FEAT_RING_OF_FROST_FREEZE, true);
    }

    void HandleRemove(AuraEffect const* /*aurEff*/, AuraEffectHandleModes /*mode*/)
    {
        Aura* aura = GetAura();
        if (aura->GetType() == DYNOBJ_AURA_TYPE && aura->IsExpired())
        {
            std::lock_guard<std::mutex> guard(sRingLock);
            sRingTargets.erase(aura->GetDynobjOwner()->GetGUID());
        }
    }

    void Register() override
    {
        OnEffectPeriodic += AuraEffectPeriodicFn(spell_feat_ring_of_frost::HandlePeriodic, EFFECT_0,
            SPELL_AURA_PERIODIC_DUMMY);
        AfterEffectRemove += AuraEffectRemoveFn(spell_feat_ring_of_frost::HandleRemove, EFFECT_0,
            SPELL_AURA_PERIODIC_DUMMY, AURA_EFFECT_HANDLE_REAL);
    }
};

// 102051 - Frostjaw (and any feat CC with a MoP "half as long versus players" rule): halves the duration on player
// targets, after diminishing returns.
class spell_feat_pvp_half_duration : public AuraScript
{
    PrepareAuraScript(spell_feat_pvp_half_duration);

    void HandleApply(AuraEffect const* /*aurEff*/, AuraEffectHandleModes /*mode*/)
    {
        if (!GetTarget()->IsPlayer())
            return;

        int32 const duration = GetAura()->GetMaxDuration() / 2;
        GetAura()->SetMaxDuration(duration);
        GetAura()->SetDuration(duration);
    }

    void Register() override
    {
        AfterEffectApply += AuraEffectApplyFn(spell_feat_pvp_half_duration::HandleApply, EFFECT_0, SPELL_AURA_ANY,
            AURA_EFFECT_HANDLE_REAL);
    }
};

// 110959 - Greater Invisibility: also removes up to 2 of the mage's damage over time effects, as MoP (the same
// mechanism as LoA Pandaria's spell_mage_greater_invisibility: periodic damage, then percent periodic damage).
class spell_feat_greater_invisibility : public SpellScript
{
    PrepareSpellScript(spell_feat_greater_invisibility);

    void HandleAfterCast()
    {
        Unit* caster = GetCaster();
        if (!caster)
            return;

        uint8 remaining = GreaterInvisibilityDots;
        for (AuraType type : { SPELL_AURA_PERIODIC_DAMAGE, SPELL_AURA_PERIODIC_DAMAGE_PERCENT })
        {
            while (remaining && !caster->GetAuraEffectsByType(type).empty())
            {
                caster->GetAuraEffectsByType(type).front()->GetBase()->Remove(AURA_REMOVE_BY_ENEMY_SPELL);
                --remaining;
            }
        }
    }

    void Register() override
    {
        AfterCast += SpellCastFn(spell_feat_greater_invisibility::HandleAfterCast);
    }
};

// 82691 - Ring of Frost (freeze): 8 s instead of 10 s on players, as Cataclysm 4.0.6 (its cooldown is Cataclysm's
// too, README.release.md). Scaled after diminishing returns, so a second freeze in the window is 4 s, not 5.
class spell_feat_ring_of_frost_freeze : public AuraScript
{
    PrepareAuraScript(spell_feat_ring_of_frost_freeze);

    void HandleApply(AuraEffect const* /*aurEff*/, AuraEffectHandleModes /*mode*/)
    {
        if (!GetTarget()->IsPlayer())
            return;

        int32 const duration = GetAura()->GetMaxDuration() * RingOfFrostPlayerPct / 100;
        GetAura()->SetMaxDuration(duration);
        GetAura()->SetDuration(duration);
    }

    void Register() override
    {
        AfterEffectApply += AuraEffectApplyFn(spell_feat_ring_of_frost_freeze::HandleApply, EFFECT_0, SPELL_AURA_ANY,
            AURA_EFFECT_HANDLE_REAL);
    }
};

void AddSC_feat_spells_mage()
{
    RegisterSpellScript(spell_feat_ring_of_frost_freeze);
    RegisterSpellScript(spell_feat_alter_time_mark);
    RegisterSpellScript(spell_feat_alter_time);
    RegisterSpellScript(spell_feat_alter_time_return);
    RegisterSpellScript(spell_feat_blink_momentum);
    RegisterSpellScript(spell_feat_ring_of_frost);
    RegisterSpellScript(spell_feat_pvp_half_duration);
    RegisterSpellScript(spell_feat_greater_invisibility);
}
