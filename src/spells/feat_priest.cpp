/*
 * mod-feats: Priest feat scripts (Feats v6, ANALYSIS.md D22): Cowering Scream, Angelic Bulwark.
 * Our own code on AzerothCore's script API; no upstream script is mirrored. Every other feat is spell data
 * (tools/feats_v6.py).
 */

#include "Player.h"
#include "ScriptMgr.h"
#include "Spell.h"
#include "SpellAuraEffects.h"
#include "SpellAuras.h"
#include "SpellInfo.h"
#include "SpellScript.h"
#include "SpellScriptLoader.h"
#include "UnitScript.h"
#include "feat_common.h"

using namespace FeatScripts;

namespace
{
    enum PriestFeatSpells : uint32
    {
        SPELL_FEAT_COWERING_SCREAM     = 880065, // passive marker (MoP Glyph of Psychic Scream)
        SPELL_FEAT_COWERING_SCREAM_AURA = 880066, // cower: stun with the fear mechanic, 8 s, breaks on damage
        SPELL_FEAT_ANGELIC_BULWARK     = 108945, // s1 = health threshold %, s2 = shield % of max health
        SPELL_FEAT_ANGELIC_SHIELD      = 114214,
        SPELL_FEAT_ANGELIC_COOLDOWN    = 880025,
        SPELL_FEAT_SEARING_DISPEL      = 119864, // passive marker
        SPELL_FEAT_SEARING_DISPEL_DMG  = 119856,
    };

    constexpr int32 AngelicBulwarkCooldownMs = 90000;
}

// -8122 - Psychic Scream with Cowering Scream (MoP Glyph of Psychic Scream): the targets tremble in place (880066:
// stun with the fear mechanic, so the fear DR group applies; breaks on damage) instead of fleeing.
class spell_feat_cowering_scream : public SpellScript
{
    PrepareSpellScript(spell_feat_cowering_scream);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_FEAT_COWERING_SCREAM, SPELL_FEAT_COWERING_SCREAM_AURA });
    }

    void HandleFear(SpellEffIndex effIndex)
    {
        Unit* caster = GetCaster();
        Unit* target = GetHitUnit();
        if (!caster || !target || !caster->HasAura(SPELL_FEAT_COWERING_SCREAM))
            return;

        PreventHitDefaultEffect(effIndex);
        if (effIndex == EFFECT_0)
            caster->CastSpell(target, SPELL_FEAT_COWERING_SCREAM_AURA, true);
    }

    void Register() override
    {
        OnEffectHitTarget += SpellEffectFn(spell_feat_cowering_scream::HandleFear, EFFECT_0, SPELL_EFFECT_APPLY_AURA);
        OnEffectHitTarget += SpellEffectFn(spell_feat_cowering_scream::HandleFear, EFFECT_1, SPELL_EFFECT_APPLY_AURA);
    }
};

// 108945 - Angelic Bulwark: damage that leaves the priest below s1 % health gives a shield of s2 % of maximum health
// for 20 s, at most once every 90 s.
class FeatAngelicBulwarkUnitScript : public UnitScript
{
public:
    FeatAngelicBulwarkUnitScript() : UnitScript("FeatAngelicBulwarkUnitScript", true, { UNITHOOK_ON_DAMAGE }) { }

    void OnDamage(Unit* /*attacker*/, Unit* victim, uint32& damage) override
    {
        if (!victim || !victim->IsPlayer() || victim->getClass() != CLASS_PRIEST || !damage
            || damage >= victim->GetHealth()
            || !victim->HasAura(SPELL_FEAT_ANGELIC_BULWARK) || victim->HasAura(SPELL_FEAT_ANGELIC_COOLDOWN))
            return;

        uint32 const threshold = uint32(FeatValue(victim, SPELL_FEAT_ANGELIC_BULWARK, EFFECT_0, 30));
        if (victim->GetHealth() - damage >= victim->CountPctFromMaxHealth(threshold))
            return;

        int32 shield = int32(victim->CountPctFromMaxHealth(
            uint32(FeatValue(victim, SPELL_FEAT_ANGELIC_BULWARK, EFFECT_1, 20))));
        victim->CastCustomSpell(victim, SPELL_FEAT_ANGELIC_SHIELD, &shield, nullptr, nullptr, true);
        victim->CastSpell(victim, SPELL_FEAT_ANGELIC_COOLDOWN, true);
        if (Aura* cooldown = victim->GetAura(SPELL_FEAT_ANGELIC_COOLDOWN))
        {
            cooldown->SetMaxDuration(AngelicBulwarkCooldownMs);
            cooldown->SetDuration(AngelicBulwarkCooldownMs);
        }
    }
};

void AddSC_feat_spells_priest()
{
    RegisterSpellScript(spell_feat_cowering_scream);
    new FeatAngelicBulwarkUnitScript();
}
