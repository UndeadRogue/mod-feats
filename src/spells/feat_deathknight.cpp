/*
 * mod-feats: Death Knight feat scripts (Feats v6, ANALYSIS.md D22): Conversion (MoP's base-runic-power-only
 * rule), Purgatory.
 * Our own code on AzerothCore's script API. Purgatory follows MoP's mechanism as LoA Pandaria implements it
 * (spell_dk_purgatory / spell_dk_purgatory_absorb, src/server/scripts/Spells/spell_dk.cpp; credited in BUILD.md):
 * absorb the killing blow, health to 1, a heal-absorb debt that kills on expiry. Every other feat is spell data
 * (tools/feats_v6.py).
 */

#include "Player.h"
#include "ScriptMgr.h"
#include "Spell.h"
#include "SpellAuraEffects.h"
#include "SpellInfo.h"
#include "SpellScript.h"
#include "SpellScriptLoader.h"
#include "feat_common.h"

#include <vector>

using namespace FeatScripts;

namespace
{
    enum DeathKnightFeatSpells : uint32
    {
        SPELL_FEAT_CONVERSION          = 119975,
        SPELL_FEAT_PURGATORY           = 114556,
        SPELL_FEAT_SHROUD_OF_PURGATORY = 116888, // heal absorb = the damage prevented, 3 s
        SPELL_FEAT_PERDITION           = 123981, // 3 min lockout
        SPELL_FEAT_PURGATORY_KILL      = 123982, // instakill when the debt is unpaid

        SPELL_DK_FROST_PRESENCE        = 48263,  // the 3.3.5 tank presence: no Purgatory (hybrid rule)
    };
}

// 119975 - Conversion is a toggle: casting it while active cancels it. The runic power drain is the spell's
// ManaPerSecond (the core removes the aura when runic power runs out).
class spell_feat_conversion : public SpellScript
{
    PrepareSpellScript(spell_feat_conversion);

    SpellCastResult CheckCast()
    {
        Unit* caster = GetCaster();
        if (caster && caster->HasAura(SPELL_FEAT_CONVERSION))
        {
            caster->RemoveAurasDueToSpell(SPELL_FEAT_CONVERSION);
            return SPELL_FAILED_DONT_REPORT;
        }
        return SPELL_CAST_OK;
    }

    void Register() override
    {
        OnCheckCast += SpellCheckCastFn(spell_feat_conversion::CheckCast);
    }
};

// 114556 - Purgatory: fatal damage is absorbed, the Death Knight drops to 1 health and gets Shroud of Purgatory with
// a heal absorb equal to the damage prevented, plus Perdition (no second Purgatory for 3 min). Damage taken while the
// Shroud is up is absorbed too. Nothing in Frost Presence.
class spell_feat_purgatory : public AuraScript
{
    PrepareAuraScript(spell_feat_purgatory);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_FEAT_SHROUD_OF_PURGATORY, SPELL_FEAT_PERDITION, SPELL_FEAT_PURGATORY_KILL });
    }

    void CalculateAmount(AuraEffect const* /*aurEff*/, int32& amount, bool& /*canBeRecalculated*/)
    {
        amount = -1;
    }

    void Absorb(AuraEffect* /*aurEff*/, DamageInfo& dmgInfo, uint32& absorbAmount)
    {
        absorbAmount = 0;
        Unit* target = GetTarget();
        if (target->HasAura(SPELL_FEAT_SHROUD_OF_PURGATORY))
        {
            absorbAmount = dmgInfo.GetDamage();
            return;
        }

        if (dmgInfo.GetDamage() < target->GetHealth() || target->HasAura(SPELL_FEAT_PERDITION)
            || target->HasAura(SPELL_DK_FROST_PRESENCE))
            return;

        int32 debt = int32(dmgInfo.GetDamage());
        target->CastCustomSpell(target, SPELL_FEAT_SHROUD_OF_PURGATORY, &debt, nullptr, nullptr, true);
        target->CastSpell(target, SPELL_FEAT_PERDITION, true);
        target->SetHealth(1);
        absorbAmount = dmgInfo.GetDamage();
    }

    void Register() override
    {
        DoEffectCalcAmount += AuraEffectCalcAmountFn(spell_feat_purgatory::CalculateAmount, EFFECT_0,
            SPELL_AURA_SCHOOL_ABSORB);
        OnEffectAbsorb += AuraEffectAbsorbFn(spell_feat_purgatory::Absorb, EFFECT_0);
    }
};

// 116888 - Shroud of Purgatory: if it runs out with healing still owed, the Death Knight dies. A paid debt removes it
// early (the heal absorb reaching 0), which is not an expiry.
class spell_feat_shroud_of_purgatory : public AuraScript
{
    PrepareAuraScript(spell_feat_shroud_of_purgatory);

    void HandleRemove(AuraEffect const* aurEff, AuraEffectHandleModes /*mode*/)
    {
        if (GetTargetApplication()->GetRemoveMode() != AURA_REMOVE_BY_EXPIRE || aurEff->GetAmount() <= 0)
            return;

        Unit* target = GetTarget();
        if (target->IsAlive())
            target->CastSpell(target, SPELL_FEAT_PURGATORY_KILL, true);
    }

    void Register() override
    {
        AfterEffectRemove += AuraEffectRemoveFn(spell_feat_shroud_of_purgatory::HandleRemove, EFFECT_0,
            SPELL_AURA_SCHOOL_HEAL_ABSORB, AURA_EFFECT_HANDLE_REAL);
    }
};

// 119975 - Conversion (aura): MoP's "only base runic power generation while active". Runic power an ability gains
// from its own rune cost (the core's Spell::TakeRunePower) is base; everything else is bonus and stops while the
// aura is up: the energize spells below (spell_feat_conversion_bonus_power) and runic power regeneration auras
// (Butchery), which are set to 0 on apply and restored on removal.
class spell_feat_conversion_aura : public AuraScript
{
    PrepareAuraScript(spell_feat_conversion_aura);

    void HandleApply(AuraEffect const* /*aurEff*/, AuraEffectHandleModes /*mode*/)
    {
        _paused.clear();
        // A copy: changing an amount re-applies the effect, so the live list is not iterated while doing it.
        Unit::AuraEffectList const regens = GetTarget()->GetAuraEffectsByType(SPELL_AURA_MOD_POWER_REGEN);
        for (AuraEffect* regen : regens)
        {
            if (regen->GetMiscValue() != POWER_RUNIC_POWER || !regen->GetAmount())
                continue;

            _paused.push_back({ regen->GetId(), regen->GetEffIndex(), regen->GetAmount() });
            regen->ChangeAmount(0);
        }
    }

    void HandleRemove(AuraEffect const* /*aurEff*/, AuraEffectHandleModes /*mode*/)
    {
        for (PausedRegen const& paused : _paused)
            if (AuraEffect* regen = GetTarget()->GetAuraEffect(paused.SpellId, paused.EffIndex))
                if (!regen->GetAmount())
                    regen->ChangeAmount(paused.Amount);
        _paused.clear();
    }

    void Register() override
    {
        AfterEffectApply += AuraEffectApplyFn(spell_feat_conversion_aura::HandleApply, EFFECT_0,
            SPELL_AURA_PERIODIC_TRIGGER_SPELL, AURA_EFFECT_HANDLE_REAL);
        AfterEffectRemove += AuraEffectRemoveFn(spell_feat_conversion_aura::HandleRemove, EFFECT_0,
            SPELL_AURA_PERIODIC_TRIGGER_SPELL, AURA_EFFECT_HANDLE_REAL);
    }

private:
    struct PausedRegen
    {
        uint32 SpellId;
        uint8 EffIndex;
        int32 Amount;
    };

    std::vector<PausedRegen> _paused;
};

// 50480 Chill of the Grave, 51206 Dirge, 50163 Butchery, 50422 Scent of Blood, 49088 Anti-Magic Shell: bonus runic
// power (talents and Anti-Magic Shell's absorb), none of it from spending runes, so nothing while Conversion is up.
class spell_feat_conversion_bonus_power : public SpellScript
{
    PrepareSpellScript(spell_feat_conversion_bonus_power);

    void HandleEnergize(SpellEffIndex effIndex)
    {
        if (Unit* target = GetHitUnit())
            if (target->HasAura(SPELL_FEAT_CONVERSION))
                PreventHitDefaultEffect(effIndex);
    }

    void Register() override
    {
        OnEffectHitTarget += SpellEffectFn(spell_feat_conversion_bonus_power::HandleEnergize, EFFECT_0,
            SPELL_EFFECT_ENERGIZE);
    }
};

// -57330 Horn of Winter, 47568 Empower Rune Weapon: their runic power is not from spending runes (Horn of Winter's
// comes through its rune cost row, Empower Rune Weapon's through 53258), so none while Conversion is up. Runic power
// is noted before the cast (before TakePower) and any gain is taken back after it; neither spell costs runic power.
class spell_feat_conversion_no_rune_power : public SpellScript
{
    PrepareSpellScript(spell_feat_conversion_no_rune_power);

    void HandleBeforeCast()
    {
        Unit* caster = GetCaster();
        _before = caster && caster->HasAura(SPELL_FEAT_CONVERSION) ? int32(caster->GetPower(POWER_RUNIC_POWER)) : -1;
    }

    void HandleAfterCast()
    {
        Unit* caster = GetCaster();
        if (caster && _before >= 0 && int32(caster->GetPower(POWER_RUNIC_POWER)) > _before)
            caster->SetPower(POWER_RUNIC_POWER, uint32(_before));
    }

    void Register() override
    {
        BeforeCast += SpellCastFn(spell_feat_conversion_no_rune_power::HandleBeforeCast);
        AfterCast += SpellCastFn(spell_feat_conversion_no_rune_power::HandleAfterCast);
    }

private:
    int32 _before = -1;
};

void AddSC_feat_spells_deathknight()
{
    RegisterSpellScript(spell_feat_conversion_no_rune_power);
    RegisterSpellScript(spell_feat_conversion);
    RegisterSpellScript(spell_feat_conversion_aura);
    RegisterSpellScript(spell_feat_conversion_bonus_power);
    RegisterSpellScript(spell_feat_purgatory);
    RegisterSpellScript(spell_feat_shroud_of_purgatory);
}
