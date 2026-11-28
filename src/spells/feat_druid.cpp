/*
 * mod-feats: Druid feat scripts (Feats v6, ANALYSIS.md D22): Stampeding Roar, Mass Entanglement.
 * Our own code on AzerothCore's script API; no upstream script is mirrored. Every other feat is spell data
 * (tools/feats_v6.py).
 */

#include "CellImpl.h"
#include "GridNotifiers.h"
#include "GridNotifiersImpl.h"
#include "Player.h"
#include "ScriptMgr.h"
#include "Spell.h"
#include "SpellInfo.h"
#include "SpellScript.h"
#include "SpellScriptLoader.h"
#include "feat_common.h"

#include <list>

using namespace FeatScripts;

namespace
{
    enum DruidFeatSpells : uint32
    {
        SPELL_FEAT_MASS_ENTANGLEMENT = 102359,

        SPELL_DRUID_BEAR_FORM        = 5487,
        SPELL_DRUID_DIRE_BEAR_FORM   = 9634,
    };

    constexpr float MassEntanglementSpread = 15.0f; // yd; MoP data has no radius, Legion's 15 yd (BUILD.md)
    constexpr std::size_t MassEntanglementMaxTargets = 5; // MoP 5.0-5.3: the target and 4 more (README.release.md)
    constexpr std::size_t MassEntanglementMaxSpreadPlayers = 1; // PvP: one extra player at most (README.release.md)
}

// 77761 - Stampeding Roar: outside Cat and Bear Form the druid shifts into Bear Form (Dire Bear Form once known), as
// in MoP.
class spell_feat_stampeding_roar : public SpellScript
{
    PrepareSpellScript(spell_feat_stampeding_roar);

    void HandleAfterCast()
    {
        Player* player = GetCaster() ? GetCaster()->ToPlayer() : nullptr;
        if (!player)
            return;

        ShapeshiftForm const form = player->GetShapeshiftForm();
        if (form == FORM_CAT || form == FORM_BEAR || form == FORM_DIREBEAR)
            return;

        uint32 const bear = player->HasSpell(SPELL_DRUID_DIRE_BEAR_FORM) ? SPELL_DRUID_DIRE_BEAR_FORM
            : SPELL_DRUID_BEAR_FORM;
        if (player->HasSpell(bear))
            player->CastSpell(player, bear, true);
    }

    void Register() override
    {
        AfterCast += SpellCastFn(spell_feat_stampeding_roar::HandleAfterCast);
    }
};

// 102359 - Mass Entanglement: the root spreads from the target to the nearest other enemies of the druid within
// 15 yd of it, 5 targets in all (MoP 5.0-5.3's cap; 5.4.0 removed it), of which at most 1 more player character
// (pets and totems count only towards the 5): without it the spread rooted a whole 3v3 team (README.release.md).
// The spread copies are triggered casts of the same spell, so the controlled-root DR group applies to each.
class spell_feat_mass_entanglement : public SpellScript
{
    PrepareSpellScript(spell_feat_mass_entanglement);

    void HandleSpread(SpellEffIndex /*effIndex*/)
    {
        Unit* caster = GetCaster();
        Unit* target = GetHitUnit();
        if (!caster || !target || GetSpell()->IsTriggered())
            return;

        std::list<Unit*> enemies;
        Acore::AnyUnfriendlyUnitInObjectRangeCheck check(target, caster, MassEntanglementSpread);
        Acore::UnitListSearcher<Acore::AnyUnfriendlyUnitInObjectRangeCheck> searcher(target, enemies, check);
        Cell::VisitObjects(target, searcher, MassEntanglementSpread);
        enemies.remove_if([caster, target](Unit* enemy)
        {
            return enemy == target || !enemy->IsAlive() || !caster->IsValidAttackTarget(enemy);
        });
        enemies.sort([target](Unit const* a, Unit const* b)
        {
            return target->GetExactDistSq(a) < target->GetExactDistSq(b);
        });

        std::size_t spread = 0;
        std::size_t players = 0;
        for (Unit* enemy : enemies)
        {
            if (spread + 1 >= MassEntanglementMaxTargets)
                break;
            if (enemy->IsPlayer() && players++ >= MassEntanglementMaxSpreadPlayers)
                continue;
            ++spread;
            caster->CastSpell(enemy, SPELL_FEAT_MASS_ENTANGLEMENT, true);
        }
    }

    void Register() override
    {
        OnEffectHitTarget += SpellEffectFn(spell_feat_mass_entanglement::HandleSpread, EFFECT_0,
            SPELL_EFFECT_APPLY_AURA);
    }
};

void AddSC_feat_spells_druid()
{
    RegisterSpellScript(spell_feat_stampeding_roar);
    RegisterSpellScript(spell_feat_mass_entanglement);
}
