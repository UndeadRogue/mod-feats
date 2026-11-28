/*
 * mod-feats: Hunter feat scripts (Feats v5, ANALYSIS.md 16.11): Trap Launcher.
 * Our own code on AzerothCore's script API; no upstream script is mirrored. Every other v5 feat is spell data
 * (tools/feats_v5.py).
 */

#include "Pet.h"
#include "Player.h"
#include "ScriptMgr.h"
#include "Spell.h"
#include "SpellAuraEffects.h"
#include "SpellInfo.h"
#include "SpellMgr.h"
#include "SpellScript.h"
#include "SpellScriptLoader.h"
#include "UnitScript.h"
#include "feat_common.h"

using namespace FeatScripts;

namespace
{
    enum HunterFeatSpells : uint32
    {
        SPELL_FEAT_DISTRACTING_SHOT = 123632, // passive marker
        SPELL_FEAT_SOLACE           = 119407, // passive marker
        SPELL_FEAT_TRAP_LAUNCHER    = 77769,  // buff: the next trap is launched at the target
        SPELL_FEAT_BLIND            = 91299,  // Rogue: Glyph of Blind (same DoT removal, handled here)

        SPELL_PET_GROWL             = 2649,
        SPELL_HUNTER_FREEZING_TRAP  = 3355,   // Freezing Trap Effect, rank 1
        SPELL_HUNTER_SCATTER_SHOT   = 19503,
        SPELL_ROGUE_BLIND           = 2094,
    };

    constexpr float TrapLauncherRange = 40.0f;
}

// Traps (Freezing, Immolation, Frost, Explosive, Snake) with Trap Launcher up: the trap lands at the hunter's target
// (up to 40 yd, in line of sight) instead of at the hunter's feet, and the buff is used up.
class spell_feat_trap_launcher : public SpellScript
{
    PrepareSpellScript(spell_feat_trap_launcher);

    void HandleDest(SpellDestination& dest)
    {
        Player* player = GetCaster() ? GetCaster()->ToPlayer() : nullptr;
        if (!player || !player->HasAura(SPELL_FEAT_TRAP_LAUNCHER))
            return;

        Unit* target = player->GetSelectedUnit();
        if (!target || target == player || !player->IsWithinDist(target, TrapLauncherRange)
            || !player->IsWithinLOSInMap(target))
            return;

        dest.Relocate({ target->GetPositionX(), target->GetPositionY(), target->GetPositionZ(),
            player->GetOrientation() });
        player->RemoveAurasDueToSpell(SPELL_FEAT_TRAP_LAUNCHER);
    }

    void Register() override
    {
        OnDestinationTargetSelect += SpellDestinationTargetSelectFn(spell_feat_trap_launcher::HandleDest, EFFECT_0,
            TARGET_DEST_CASTER_FRONT);
    }
};

void AddSC_feat_spells_hunter()
{
    RegisterSpellScript(spell_feat_trap_launcher);
}
