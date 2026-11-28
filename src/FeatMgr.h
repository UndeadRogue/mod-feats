/*
 * mod-feats: Feats, an extra talent tab (Talents | Feats | Glyphs) for AzerothCore 3.3.5a.
 *
 * A feat is one pick out of a row ("tier") of choices. The number of rows, their unlock level and their
 * individual-progression stage are data (mod_feats_tier), the choices are data (mod_feats_feat and its child tables),
 * and the picks are per character and per talent spec (mod_feats_character, through the module's own database pool).
 *
 * Feat spells are ordinary character spells learned for the active spec only (character_spell spec mask), so action
 * buttons survive relogs and AzerothCore's own ActivateSpec swaps them on a spec change. Refresh() reconciles the
 * known spells with the picks and the row gates after every change (pick, reset, level, stage, spec, talents).
 * The client addon FeatsUI talks to this module through addon whispers (prefix "FEAT"); see README.md.
 */

#ifndef MOD_FEATS_MGR_H
#define MOD_FEATS_MGR_H

#include "DataMap.h"
#include "Define.h"
#include "SharedDefines.h"

#include <array>
#include <functional>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

class Player;
class Spell;
struct TalentEntry;

namespace Feats
{
    constexpr char const* AddonPrefix = "FEAT";
    constexpr uint8 MaxSpecs = 2;       // MAX_TALENT_SPECS
    constexpr uint8 MaxTiers = 16;      // hard upper bound for the data (the client UI scrolls past 6 rows)

    enum FeatSpellRole : uint8
    {
        ROLE_LEARN = 0, // learned while the feat is picked and its row is active
        ROLE_BONUS = 1, // learned only while additionally the talent `talent_id` is known at rank >= `min_rank`
    };

    enum ExclusionMode : uint8
    {
        EXCLUSION_EXCLUSIVE = 0, // option A: feat and talent block each other, first come first served
        EXCLUSION_REMOVED = 1,   // option B: the talent can no longer be learned at all (the feat is its only home)
    };

    struct Tier
    {
        uint8 Id = 0;            // 1-based row number
        uint8 Level = 0;         // required character level
        std::array<uint8, MAX_CLASSES> ClassLevel{}; // per-class override of Level (0 = Level), mod_feats_tier_class
        uint8 Progression = 0;   // required mod-individual-progression state (0 = none)
        std::string Name;        // shown on the row (e.g. "Vanilla", "Burning Crusade")
    };

    struct FeatSpell
    {
        uint32 SpellId = 0;
        uint8 Role = ROLE_LEARN;
        uint32 Replaces = 0;     // a spell (all its ranks) taken away while this one is known, with an action-bar swap
        uint32 TalentId = 0;     // ROLE_BONUS condition
        uint8 MinRank = 0;       // ROLE_BONUS condition, 1-based
    };

    struct Exclusion
    {
        uint32 TalentId = 0;
        uint8 Mode = EXCLUSION_EXCLUSIVE;
    };

    struct Feat
    {
        uint32 Id = 0;
        uint8 ClassId = 0;
        uint8 Tier = 0;
        uint8 Col = 0;
        uint32 DisplaySpell = 0; // the spell whose icon and tooltip the client shows (0 = first learned spell)
        std::string Name;
        std::string Description; // optional, overrides the tooltip text of DisplaySpell in FeatsUI
        std::vector<FeatSpell> Spells;
        std::vector<Exclusion> Exclusions;
    };

    // mod_feats_proc: casting any rank of a trigger spell while having `Aura` casts `Cast` (Bounding Stride after
    // Charge, Long Arm of the Law after a Judgement, Posthaste after Disengage, ...).
    struct Proc
    {
        uint32 Aura = 0;
        uint32 Cast = 0;
        uint8 Target = 0;        // 0 self, 1 the trigger spell's unit target
        float Chance = 100.0f;   // percent
        bool Bound = false;      // `Cast` is removed again once the caster has no aura of the trigger spell's chain
        uint32 Trigger = 0;      // first rank of the trigger spell
    };

    // mod_feats_cooldown_floor: while having `Aura`, the cooldown of `Spell` (any rank) never ends sooner than MinMs
    // after a cast (D4/6.0 floors, e.g. Charge 10 s, Disengage 15 s, Deterrence 60 s).
    struct CooldownFloor
    {
        uint32 Aura = 0;
        uint32 MinMs = 0;
    };

    struct BotChoice
    {
        uint32 FeatId = 0;
        uint8 Priority = 0;
    };

    // Per-player state, kept in Player::CustomData (only touched from that player's own update context).
    struct PlayerData : public DataMap::Base
    {
        bool Loaded = false;
        uint32 LoadId = 0;
        bool HelloPending = false;
        bool Dirty = false;                                        // Refresh() on the next update
        uint32 GateTimer = 0;                                      // ms until the next row-gate check
        uint32 GateMask = 0;                                       // active rows at the last check
        std::array<std::map<uint8, uint32>, MaxSpecs> Picks;       // spec -> tier -> feat id
        std::array<std::set<uint32>, MaxSpecs> Replaced;           // spec -> base spells the module took away
        std::map<uint32, uint32> Bound;                            // bound helper -> first rank of its trigger
        uint32 BoundTimer = 0;
    };

    class Mgr
    {
    public:
        static Mgr* instance();

        void LoadConfig();
        void LoadData();      // world tables (OnStartup and .feat reload)
        void ApplyTuning();   // mod_feats_tuning on the spell store

        [[nodiscard]] bool IsEnabled() const { return _enabled && _databaseReady; }
        void SetDatabaseReady(bool ready) { _databaseReady = ready; }
        [[nodiscard]] bool IsDatabaseReady() const { return _databaseReady; }

        [[nodiscard]] Feat const* GetFeat(uint32 featId) const;
        [[nodiscard]] Tier const* GetTier(uint8 tier) const;
        [[nodiscard]] std::vector<Tier> const& GetTiers() const { return _tiers; }
        [[nodiscard]] std::vector<Feat const*> const& GetClassFeats(uint8 classId) const;
        [[nodiscard]] std::size_t GetFeatCount() const { return _feats.size(); }

        static PlayerData* GetData(Player* player);

        // hooks
        void OnLogin(Player* player);
        void OnDelete(uint32 guidLow);
        void OnUpdate(Player* player, uint32 diff);
        void OnLevelChanged(Player* player);
        void OnSpecChanged(Player* player);
        void OnLearnSpell(Player* player, uint32 spellId);
        void OnLearnTalent(Player* player);
        void OnTalentsReset(Player* player, bool noCost);
        void OnSpellCast(Player* player, Spell* spell);
        [[nodiscard]] bool CanLearnTalent(Player* player, TalentEntry const* talent) const;
        bool HandleAddonWhisper(Player* player, std::string const& msg);

        // actions; an empty return string is success, otherwise an error code for the client ("ERR <code>")
        std::string Pick(Player* player, uint32 featId, bool force);
        std::string Unpick(Player* player, uint8 tier, bool force);
        void ResetSpec(Player* player, uint8 spec);
        void Refresh(Player* player);

        // queries
        [[nodiscard]] bool IsTierActive(Player* player, Tier const& tier) const;
        [[nodiscard]] static uint8 GetTierLevel(Tier const& tier, uint8 classId);
        [[nodiscard]] uint32 GetGateMask(Player* player) const;
        [[nodiscard]] uint8 GetTalentRank(Player* player, uint32 talentId) const;
        [[nodiscard]] uint32 GetBlockingFeat(Player* player, uint32 talentId) const; // the picked feat blocking it
        [[nodiscard]] uint32 GetBlockingTalent(Player* player, Feat const& feat) const; // a known excluded talent
        [[nodiscard]] static bool IsBot(Player* player);
        [[nodiscard]] static uint32 GetLevelRank(uint32 spellId, uint8 level); // highest chain rank for a level
        void SendState(Player* player);
        void SendAddon(Player* player, std::string_view payload) const; // one FEAT line to the player's FeatsUI
        // Called at the end of every SendState (HELLO, picks, resets): class scripts send their own FEAT lines.
        void AddStateListener(std::function<void(Player*)> listener) { _stateListeners.push_back(std::move(listener)); }

    private:
        void LoadPlayer(Player* player);
        void ApplyBotPicks(Player* player, PlayerData* data);
        [[nodiscard]] uint8 GetMainTalentTab(Player* player) const;
        void SaveReplaced(Player* player, uint8 spec, uint32 spellId, bool add) const;
        void UpdateBound(Player* player, PlayerData* data);
        void SendDefinitions(Player* player);

        bool _enabled = true;
        bool _databaseReady = false;
        bool _resetWithTalents = true;
        bool _freeRespec = false;
        bool _useProgression = false;
        bool _announce = true;
        bool _botsEnabled = true;
        uint32 _gateCheckInterval = 5000;
        std::vector<std::function<void(Player*)>> _stateListeners;

        std::vector<Tier> _tiers;                                      // sorted by Id
        std::unordered_map<uint32, Feat> _feats;
        std::array<std::vector<Feat const*>, MAX_CLASSES> _byClass;
        std::unordered_map<uint32, std::vector<uint32>> _blockedBy;    // talent id -> feat ids (EXCLUSIVE)
        std::unordered_set<uint32> _removedTalents;                    // talent ids (REMOVED)
        std::unordered_map<uint32, uint32> _replacedRanks;             // replaced spell rank -> feat spell
        std::unordered_set<uint32> _featSpells;                        // every rank of every feat spell
        std::array<std::vector<uint32>, MAX_CLASSES> _classSpells;      // the same, per class
        std::unordered_map<uint32, std::vector<Proc>> _procs;             // first rank of the trigger -> procs
        std::unordered_map<uint32, std::vector<CooldownFloor>> _floors;   // first rank of the spell -> floors
        std::map<std::pair<uint8, uint8>, std::map<uint8, std::vector<BotChoice>>> _botTemplate; // (class,tab)->tier
        std::map<std::pair<uint32, uint8>, int32> _tuningOriginal;     // (spell, effect) -> stock BasePoints
    };
}

#define sFeatMgr Feats::Mgr::instance()

#endif
