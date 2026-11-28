/*
 * mod-feats: helpers shared by the class feat scripts (src/spells/feat_<class>.cpp).
 */

#ifndef MOD_FEATS_COMMON_H
#define MOD_FEATS_COMMON_H

#include "Player.h"
#include "SpellAuraEffects.h"
#include "SpellAuras.h"
#include "SpellInfo.h"
#include "Unit.h"

#include <chrono>
#include <functional>
#include <vector>

namespace FeatScripts
{
    using namespace std::chrono_literals;

    // Runs `fn` on the next world tick of the unit (the core applies a cast's cooldown after the script hooks).
    inline void Later(Unit* unit, std::function<void()> fn, std::chrono::milliseconds delay = 1ms)
    {
        unit->m_Events.AddEventAtOffset([fn]() { fn(); }, delay);
    }

    // The player behind a caster: itself, or the owner of its totem, pet or trap.
    inline Player* OwnerPlayer(Unit* unit)
    {
        return unit ? unit->GetCharmerOrOwnerPlayerOrPlayerItself() : nullptr;
    }

    // A target that is casting or channeling a spell an interrupt would stop.
    inline bool IsCasting(Unit* target)
    {
        return target && target->IsNonMeleeSpellCast(false, false, true);
    }

    // Magic auras that a dispel or Spellsteal could take (counted before and after the hit).
    inline uint32 CountMagicAuras(Unit* target, bool positive)
    {
        uint32 count = 0;
        for (auto const& [id, aurApp] : target->GetAppliedAuras())
            if (aurApp->GetBase()->GetSpellInfo()->Dispel == DISPEL_MAGIC && aurApp->IsPositive() == positive)
                ++count;
        return count;
    }

    // Effect `effIndex` value of a feat passive the player has, or `fallback`.
    inline int32 FeatValue(Unit* unit, uint32 spellId, uint8 effIndex, int32 fallback)
    {
        if (AuraEffect const* aurEff = unit->GetAuraEffect(spellId, effIndex))
            return aurEff->GetAmount();
        return fallback;
    }
}

#endif
