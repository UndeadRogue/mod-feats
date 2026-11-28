/*
 * mod-feats: Warlock feat scripts (Feats v5, ANALYSIS.md 16.11): Burning Rush, Glyph of Fear.
 * Our own code on AzerothCore's script API; no upstream script is mirrored. Every other v5 feat is spell data
 * (tools/feats_v5.py).
 */

#include "CellImpl.h"
#include "GridNotifiers.h"
#include "GridNotifiersImpl.h"
#include "Player.h"
#include "ScriptMgr.h"
#include "Spell.h"
#include "SpellAuraEffects.h"
#include "SpellInfo.h"
#include "SpellScript.h"
#include "SpellScriptLoader.h"
#include "feat_common.h"

#include <list>

using namespace FeatScripts;

namespace
{
    enum WarlockFeatSpells : uint32
    {
        SPELL_FEAT_BURNING_RUSH       = 111400,
        SPELL_FEAT_CURSE_ELEMENTS     = 146963, // s1 = additional targets
        SPELL_FEAT_TREMBLING_FEAR     = 880046, // passive marker
        SPELL_FEAT_TREMBLING_FEAR_AURA = 880047,
    };
}

// 111400 - Burning Rush is a toggle: casting it while active cancels it.
class spell_feat_burning_rush : public SpellScript
{
    PrepareSpellScript(spell_feat_burning_rush);

    SpellCastResult CheckCast()
    {
        Unit* caster = GetCaster();
        if (caster && caster->HasAura(SPELL_FEAT_BURNING_RUSH))
        {
            caster->RemoveAurasDueToSpell(SPELL_FEAT_BURNING_RUSH);
            return SPELL_FAILED_DONT_REPORT;
        }
        return SPELL_CAST_OK;
    }

    void Register() override
    {
        OnCheckCast += SpellCheckCastFn(spell_feat_burning_rush::CheckCast);
    }
};

// -5782 - Fear with the MoP Glyph of Fear: the target trembles in place (880047: stun with the fear mechanic, so the
// fear DR group applies; breaks on damage) instead of fleeing.
class spell_feat_trembling_fear : public SpellScript
{
    PrepareSpellScript(spell_feat_trembling_fear);

    void HandleFear(SpellEffIndex effIndex)
    {
        Unit* caster = GetCaster();
        Unit* target = GetHitUnit();
        if (!caster || !target || !caster->HasAura(SPELL_FEAT_TREMBLING_FEAR))
            return;

        PreventHitDefaultEffect(effIndex);
        if (effIndex == EFFECT_0)
            caster->CastSpell(target, SPELL_FEAT_TREMBLING_FEAR_AURA, true);
    }

    void Register() override
    {
        OnEffectHitTarget += SpellEffectFn(spell_feat_trembling_fear::HandleFear, EFFECT_0, SPELL_EFFECT_APPLY_AURA);
        OnEffectHitTarget += SpellEffectFn(spell_feat_trembling_fear::HandleFear, EFFECT_1, SPELL_EFFECT_APPLY_AURA);
    }
};

void AddSC_feat_spells_warlock()
{
    RegisterSpellScript(spell_feat_burning_rush);
    RegisterSpellScript(spell_feat_trembling_fear);
}
