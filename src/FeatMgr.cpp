/*
 * mod-feats: data, picks, row gating, spell reconciliation, exclusions, bots and the addon protocol. See FeatMgr.h.
 */

#include "FeatMgr.h"

#include "Chat.h"
#include "Config.h"
#include "DatabaseEnv.h"
#include "DBCStores.h"
#include "FeatsDatabase.h"
#include "Log.h"
#include "ObjectAccessor.h"
#include "Player.h"
#include "Spell.h"
#include "SpellInfo.h"
#include "SpellMgr.h"
#include "StringConvert.h"
#include "StringFormat.h"
#include "Tokenize.h"
#include "World.h"
#include "WorldPacket.h"
#include "WorldSession.h"

#include <algorithm>
#include <chrono>

using namespace std::chrono_literals;

#if __has_include("PlayerbotMgr.h")
#include "PlayerbotMgr.h"
#define FEATS_HAS_PLAYERBOTS 1
#endif

#if __has_include("IndividualProgression.h")
#include "IndividualProgression.h"
#define FEATS_HAS_PROGRESSION 1
#endif

namespace
{
    constexpr char const* DataKey = "mod-feats";

    // Addon whisper text is "FEAT\t<payload>"; the client limits a whole addon message to 254 bytes.
    constexpr std::size_t MaxPayload = 240;

    std::vector<Feats::Feat const*> const EmptyFeats;

    // Feat names and descriptions travel inside space-separated messages: spaces become '_' (the client undoes it).
    std::string Escape(std::string text)
    {
        for (char& c : text)
            if (c == ' ' || c == '\t' || c == '\n' || c == '|')
                c = '_';
        return text;
    }

    // Every rank of the chain that `spellId` belongs to, lowest first.
    std::vector<uint32> ChainRanks(uint32 spellId)
    {
        std::vector<uint32> ranks;
        uint32 rank = sSpellMgr->GetFirstSpellInChain(spellId);
        if (!rank)
            rank = spellId;
        for (uint32 guard = 0; rank && guard < 32; ++guard)
        {
            ranks.push_back(rank);
            rank = sSpellMgr->GetNextSpellInChain(rank);
        }
        return ranks;
    }

    // "<talent>.<tab>.<row>.<col>": the client has no talent-id API, it finds the node with GetTalentInfo(tab, i)
    // (tab = TalentTab.tabpage + 1, tier/column 1-based there, 0-based here).
    std::string TalentLocation(uint32 talentId)
    {
        TalentEntry const* talent = sTalentStore.LookupEntry(talentId);
        TalentTabEntry const* tab = talent ? sTalentTabStore.LookupEntry(talent->TalentTab) : nullptr;
        if (!tab)
            return std::to_string(talentId) + ".0.0.0";
        return Acore::StringFormat("{}.{}.{}.{}", talentId, tab->tabpage + 1, talent->Row, talent->Col);
    }

    void SendSuperceded(Player* player, uint32 oldSpell, uint32 newSpell)
    {
        if (!player->IsInWorld())
            return;

        WorldPacket data(SMSG_SUPERCEDED_SPELL, 4 + 4);
        data << uint32(oldSpell);
        data << uint32(newSpell);
        player->SendDirectMessage(&data);
    }
}

namespace Feats
{
    Mgr* Mgr::instance()
    {
        static Mgr instance;
        return &instance;
    }

    // ------------------------------------------------------------------------------------------------ loading

    void Mgr::LoadConfig()
    {
        _enabled = sConfigMgr->GetOption<bool>("Feats.Enable", true);
        _resetWithTalents = sConfigMgr->GetOption<bool>("Feats.ResetWithTalents", true);
        _freeRespec = sConfigMgr->GetOption<bool>("Feats.FreeRespec", false);
        _useProgression = sConfigMgr->GetOption<bool>("Feats.UseProgression", false);
        _announce = sConfigMgr->GetOption<bool>("Feats.Announce", true);
        _botsEnabled = sConfigMgr->GetOption<bool>("Feats.Bots.Enable", true);
        _gateCheckInterval = std::max<uint32>(1000, sConfigMgr->GetOption<uint32>("Feats.GateCheckInterval", 5000));
    }

    void Mgr::LoadData()
    {
        _tiers.clear();
        _feats.clear();
        for (auto& list : _byClass)
            list.clear();
        _blockedBy.clear();
        _removedTalents.clear();
        _replacedRanks.clear();
        _featSpells.clear();
        _botTemplate.clear();
        _procs.clear();
        _floors.clear();

        // rows
        if (QueryResult result = WorldDatabase.Query(
            "SELECT `tier`, `required_level`, `required_progression`, `name` FROM `mod_feats_tier` ORDER BY `tier`"))
        {
            do
            {
                Field* f = result->Fetch();
                Tier tier;
                tier.Id = f[0].Get<uint8>();
                tier.Level = f[1].Get<uint8>();
                tier.Progression = f[2].Get<uint8>();
                tier.Name = f[3].Get<std::string>();
                if (!tier.Id || tier.Id > MaxTiers)
                {
                    LOG_ERROR("module.feats", "feats: mod_feats_tier row {} is outside 1-{}, skipped", tier.Id,
                        MaxTiers);
                    continue;
                }
                _tiers.push_back(std::move(tier));
            } while (result->NextRow());
        }

        // per-class unlock levels (e.g. Death Knights start at 55)
        if (QueryResult result = WorldDatabase.Query(
            "SELECT `tier`, `class`, `required_level` FROM `mod_feats_tier_class`"))
        {
            do
            {
                Field* f = result->Fetch();
                uint8 tierId = f[0].Get<uint8>();
                uint8 classId = f[1].Get<uint8>();
                auto itr = std::find_if(_tiers.begin(), _tiers.end(),
                    [tierId](Tier const& t) { return t.Id == tierId; });
                if (itr == _tiers.end() || !classId || classId >= MAX_CLASSES)
                {
                    LOG_ERROR("module.feats", "feats: mod_feats_tier_class ({}, {}) is invalid, skipped", tierId,
                        classId);
                    continue;
                }
                itr->ClassLevel[classId] = f[2].Get<uint8>();
            } while (result->NextRow());
        }

        if (_tiers.empty())
            LOG_WARN("module.feats", "feats: mod_feats_tier is empty or missing; no feat row can unlock");

        // feats
        if (QueryResult result = WorldDatabase.Query("SELECT `feat_id`, `class`, `tier`, `col`, `display_spell`, "
            "`name`, `description` FROM `mod_feats_feat`"))
        {
            do
            {
                Field* f = result->Fetch();
                Feat feat;
                feat.Id = f[0].Get<uint32>();
                feat.ClassId = f[1].Get<uint8>();
                feat.Tier = f[2].Get<uint8>();
                feat.Col = f[3].Get<uint8>();
                feat.DisplaySpell = f[4].Get<uint32>();
                feat.Name = f[5].Get<std::string>();
                feat.Description = f[6].Get<std::string>();

                if (!feat.ClassId || feat.ClassId >= MAX_CLASSES
                    || !((1 << (feat.ClassId - 1)) & CLASSMASK_ALL_PLAYABLE))
                {
                    LOG_ERROR("module.feats", "feats: feat {} has an invalid class {}, skipped", feat.Id, feat.ClassId);
                    continue;
                }
                if (!GetTier(feat.Tier))
                {
                    LOG_ERROR("module.feats", "feats: feat {} is in row {}, which mod_feats_tier does not define, "
                        "skipped",
                        feat.Id, feat.Tier);
                    continue;
                }
                if (feat.DisplaySpell && !sSpellMgr->GetSpellInfo(feat.DisplaySpell))
                {
                    LOG_ERROR("module.feats", "feats: feat {} display spell {} does not exist", feat.Id,
                        feat.DisplaySpell);
                    feat.DisplaySpell = 0;
                }
                _feats.emplace(feat.Id, std::move(feat));
            } while (result->NextRow());
        }

        // spells
        if (QueryResult result = WorldDatabase.Query("SELECT `feat_id`, `spell_id`, `role`, `replaces`, `talent_id`, "
            "`min_rank` FROM `mod_feats_spell` ORDER BY `feat_id`, `role`, `spell_id`"))
        {
            do
            {
                Field* f = result->Fetch();
                uint32 featId = f[0].Get<uint32>();
                auto itr = _feats.find(featId);
                if (itr == _feats.end())
                {
                    LOG_ERROR("module.feats", "feats: mod_feats_spell row for unknown feat {}, skipped", featId);
                    continue;
                }

                FeatSpell spell;
                spell.SpellId = f[1].Get<uint32>();
                spell.Role = f[2].Get<uint8>();
                spell.Replaces = f[3].Get<uint32>();
                spell.TalentId = f[4].Get<uint32>();
                spell.MinRank = f[5].Get<uint8>();

                if (!sSpellMgr->GetSpellInfo(spell.SpellId))
                {
                    LOG_ERROR("module.feats", "feats: feat {} spell {} does not exist (spell_dbc / client rows?), "
                        "skipped",
                        featId, spell.SpellId);
                    continue;
                }
                if (spell.Role > ROLE_BONUS || (spell.Role == ROLE_BONUS && !sTalentStore.LookupEntry(spell.TalentId)))
                {
                    LOG_ERROR("module.feats", "feats: feat {} spell {} has role {} / talent {}, skipped", featId,
                        spell.SpellId, spell.Role, spell.TalentId);
                    continue;
                }
                if (spell.Replaces && !sSpellMgr->GetSpellInfo(spell.Replaces))
                {
                    LOG_ERROR("module.feats", "feats: feat {} spell {} replaces unknown spell {}; no replacement",
                        featId, spell.SpellId, spell.Replaces);
                    spell.Replaces = 0;
                }

                for (uint32 rank : ChainRanks(spell.SpellId))
                    _featSpells.insert(rank);
                if (spell.Replaces)
                    for (uint32 rank : ChainRanks(spell.Replaces))
                        _replacedRanks[rank] = spell.SpellId;

                itr->second.Spells.push_back(spell);
            } while (result->NextRow());
        }

        // exclusions
        if (QueryResult result = WorldDatabase.Query(
            "SELECT `feat_id`, `talent_id`, `mode` FROM `mod_feats_exclusion`"))
        {
            do
            {
                Field* f = result->Fetch();
                uint32 featId = f[0].Get<uint32>();
                auto itr = _feats.find(featId);
                Exclusion exclusion{ f[1].Get<uint32>(), f[2].Get<uint8>() };
                TalentEntry const* talent = sTalentStore.LookupEntry(exclusion.TalentId);
                if (itr == _feats.end() || !talent || exclusion.Mode > EXCLUSION_REMOVED)
                {
                    LOG_ERROR("module.feats", "feats: mod_feats_exclusion ({}, {}, {}) is invalid, skipped", featId,
                        exclusion.TalentId, exclusion.Mode);
                    continue;
                }

                itr->second.Exclusions.push_back(exclusion);
                if (exclusion.Mode == EXCLUSION_REMOVED)
                    _removedTalents.insert(exclusion.TalentId);
                else
                    _blockedBy[exclusion.TalentId].push_back(featId);
            } while (result->NextRow());
        }

        // cast triggers
        if (QueryResult result = WorldDatabase.Query(
            "SELECT `aura_spell`, `trigger_spell`, `cast_spell`, `target`, `chance`, `bound` FROM `mod_feats_proc`"))
        {
            do
            {
                Field* f = result->Fetch();
                Proc proc;
                proc.Aura = f[0].Get<uint32>();
                proc.Cast = f[2].Get<uint32>();
                proc.Target = f[3].Get<uint8>();
                proc.Chance = f[4].Get<float>();
                proc.Bound = f[5].Get<bool>();
                uint32 trigger = f[1].Get<uint32>();
                if (!sSpellMgr->GetSpellInfo(proc.Aura) || !sSpellMgr->GetSpellInfo(trigger)
                    || !sSpellMgr->GetSpellInfo(proc.Cast))
                {
                    LOG_ERROR("module.feats", "feats: mod_feats_proc ({}, {}, {}) names a missing spell, skipped",
                        proc.Aura, trigger, proc.Cast);
                    continue;
                }
                proc.Trigger = sSpellMgr->GetFirstSpellInChain(trigger);
                _procs[proc.Trigger].push_back(proc);
            } while (result->NextRow());
        }

        // cooldown floors
        if (QueryResult result = WorldDatabase.Query(
            "SELECT `aura_spell`, `spell_id`, `min_ms` FROM `mod_feats_cooldown_floor`"))
        {
            do
            {
                Field* f = result->Fetch();
                uint32 spellId = f[1].Get<uint32>();
                if (!sSpellMgr->GetSpellInfo(spellId) || !sSpellMgr->GetSpellInfo(f[0].Get<uint32>()))
                {
                    LOG_ERROR("module.feats", "feats: mod_feats_cooldown_floor ({}, {}) names a missing spell, skipped",
                        f[0].Get<uint32>(), spellId);
                    continue;
                }
                _floors[sSpellMgr->GetFirstSpellInChain(spellId)].push_back({ f[0].Get<uint32>(), f[2].Get<uint32>() });
            } while (result->NextRow());
        }

        // bot preferences
        if (QueryResult result = WorldDatabase.Query("SELECT `class`, `spec_tab`, `tier`, `feat_id`, `priority` "
            "FROM `mod_feats_bot_template` ORDER BY `priority`"))
        {
            do
            {
                Field* f = result->Fetch();
                uint32 featId = f[3].Get<uint32>();
                Feat const* feat = GetFeat(featId);
                uint8 classId = f[0].Get<uint8>();
                uint8 tier = f[2].Get<uint8>();
                if (!feat || feat->ClassId != classId || feat->Tier != tier)
                {
                    LOG_ERROR("module.feats", "feats: mod_feats_bot_template feat {} does not match class {} row {}",
                        featId, classId, tier);
                    continue;
                }
                _botTemplate[{ classId, f[1].Get<uint8>() }][tier].push_back({ featId, f[4].Get<uint8>() });
            } while (result->NextRow());
        }

        for (auto& list : _classSpells)
            list.clear();
        for (auto const& [id, feat] : _feats)
        {
            _byClass[feat.ClassId].push_back(&feat);
            for (FeatSpell const& spell : feat.Spells)
                for (uint32 rank : ChainRanks(spell.SpellId))
                    if (std::find(_classSpells[feat.ClassId].begin(), _classSpells[feat.ClassId].end(), rank)
                        == _classSpells[feat.ClassId].end())
                        _classSpells[feat.ClassId].push_back(rank);
        }
        for (auto& list : _byClass)
            std::sort(list.begin(), list.end(), [](Feat const* a, Feat const* b)
            {
                return a->Tier != b->Tier ? a->Tier < b->Tier : (a->Col != b->Col ? a->Col < b->Col : a->Id < b->Id);
            });

        LOG_INFO("module.feats", "feats: {} rows, {} feats, {} feat spells, {} exclusions ({} talents removed)",
            _tiers.size(), _feats.size(), _featSpells.size(), _blockedBy.size(), _removedTalents.size());
    }

    // mod_feats_tuning scales a spell effect's BasePoints in memory (SpellMgr's ApplySpellFix pattern). The stock
    // value is remembered, so a reload with a changed or removed row is exact. Client tooltips keep the DBC value.
    void Mgr::ApplyTuning()
    {
        for (auto const& [key, original] : _tuningOriginal)
            if (SpellInfo const* info = sSpellMgr->GetSpellInfo(key.first))
                const_cast<SpellInfo*>(info)->Effects[key.second].BasePoints = original;
        _tuningOriginal.clear();

        QueryResult result = WorldDatabase.Query("SELECT `spell_id`, `effect_index`, `pct` FROM `mod_feats_tuning`");
        if (!result)
            return;

        uint32 count = 0;
        do
        {
            Field* f = result->Fetch();
            uint32 spellId = f[0].Get<uint32>();
            uint8 effect = f[1].Get<uint8>();
            float pct = f[2].Get<float>();
            SpellInfo const* info = sSpellMgr->GetSpellInfo(spellId);
            if (!info || effect >= MAX_SPELL_EFFECTS || !info->Effects[effect].IsEffect())
            {
                LOG_ERROR("module.feats", "feats: mod_feats_tuning ({}, {}) has no such spell effect, skipped",
                    spellId, effect);
                continue;
            }

            SpellInfo* mutableInfo = const_cast<SpellInfo*>(info);
            int32& basePoints = mutableInfo->Effects[effect].BasePoints;
            _tuningOriginal.emplace(std::make_pair(spellId, effect), basePoints);
            basePoints = int32(float(basePoints) * pct / 100.0f);
            ++count;
        } while (result->NextRow());

        LOG_INFO("module.feats", "feats: {} spell effects tuned", count);
    }

    Feat const* Mgr::GetFeat(uint32 featId) const
    {
        auto itr = _feats.find(featId);
        return itr != _feats.end() ? &itr->second : nullptr;
    }

    Tier const* Mgr::GetTier(uint8 tier) const
    {
        for (Tier const& t : _tiers)
            if (t.Id == tier)
                return &t;
        return nullptr;
    }

    std::vector<Feat const*> const& Mgr::GetClassFeats(uint8 classId) const
    {
        return classId < MAX_CLASSES ? _byClass[classId] : EmptyFeats;
    }

    PlayerData* Mgr::GetData(Player* player)
    {
        return player->CustomData.GetDefault<PlayerData>(DataKey);
    }

    bool Mgr::IsBot(Player* player)
    {
#ifdef FEATS_HAS_PLAYERBOTS
        return player && sPlayerbotsMgr.GetPlayerbotAI(player) != nullptr;
#else
        (void)player;
        return false;
#endif
    }

    // ------------------------------------------------------------------------------------------------ queries

    uint32 Mgr::GetLevelRank(uint32 spellId, uint8 level)
    {
        std::vector<uint32> ranks = ChainRanks(spellId);
        if (std::find(ranks.begin(), ranks.end(), spellId) == ranks.end())
            return spellId;

        uint32 best = 0;
        for (uint32 rank : ranks)
        {
            SpellInfo const* info = sSpellMgr->GetSpellInfo(rank);
            if (info && info->SpellLevel <= level)
                best = rank;
            if (rank == spellId)
                break; // never above the rank the data names
        }
        return best ? best : ranks.front();
    }

    uint8 Mgr::GetTierLevel(Tier const& tier, uint8 classId)
    {
        return classId < MAX_CLASSES && tier.ClassLevel[classId] ? tier.ClassLevel[classId] : tier.Level;
    }

    bool Mgr::IsTierActive(Player* player, Tier const& tier) const
    {
        if (player->GetLevel() < GetTierLevel(tier, player->getClass()))
            return false;

#ifdef FEATS_HAS_PROGRESSION
        if (_useProgression && tier.Progression && player->IsInWorld()
            && !sIndividualProgression->hasPassedProgression(player, ProgressionState(tier.Progression)))
            return false;
#endif
        return true;
    }

    uint32 Mgr::GetGateMask(Player* player) const
    {
        uint32 mask = 0;
        for (Tier const& tier : _tiers)
            if (IsTierActive(player, tier))
                mask |= 1u << tier.Id;
        return mask;
    }

    uint8 Mgr::GetTalentRank(Player* player, uint32 talentId) const
    {
        TalentEntry const* talent = sTalentStore.LookupEntry(talentId);
        if (!talent)
            return 0;

        for (int8 rank = MAX_TALENT_RANK - 1; rank >= 0; --rank)
            if (talent->RankID[rank] && player->HasTalent(talent->RankID[rank], player->GetActiveSpec()))
                return uint8(rank + 1);
        return 0;
    }

    uint32 Mgr::GetBlockingFeat(Player* player, uint32 talentId) const
    {
        auto itr = _blockedBy.find(talentId);
        if (itr == _blockedBy.end())
            return 0;

        PlayerData* data = player->CustomData.Get<PlayerData>(DataKey);
        if (!data || !data->Loaded)
            return 0;

        auto const& picks = data->Picks[player->GetActiveSpec() % MaxSpecs];
        for (uint32 featId : itr->second)
            if (Feat const* feat = GetFeat(featId))
            {
                auto pick = picks.find(feat->Tier);
                if (pick != picks.end() && pick->second == featId)
                    return featId;
            }
        return 0;
    }

    uint32 Mgr::GetBlockingTalent(Player* player, Feat const& feat) const
    {
        // Both modes: a character that learned a REMOVED talent before it was removed keeps it until a talent reset,
        // so it is treated as EXCLUSIVE until then.
        for (Exclusion const& exclusion : feat.Exclusions)
            if (GetTalentRank(player, exclusion.TalentId))
                return exclusion.TalentId;
        return 0;
    }

    bool Mgr::CanLearnTalent(Player* player, TalentEntry const* talent) const
    {
        if (!IsEnabled() || !talent)
            return true;

        if (_removedTalents.count(talent->TalentID))
            return false;

        return !GetBlockingFeat(player, talent->TalentID);
    }

    // ------------------------------------------------------------------------------------------------ player load

    void Mgr::OnLogin(Player* player)
    {
        if (!IsEnabled())
            return;

        LoadPlayer(player);
    }

    void Mgr::LoadPlayer(Player* player)
    {
        class LoadHolder : public FeatsDatabaseQueryHolder
        {
        public:
            enum Index : uint8 { LOAD_PICKS, LOAD_REPLACED, MAX_LOAD };

            explicit LoadHolder(uint32 guid)
            {
                SetSize(MAX_LOAD);
                FeatsDatabasePreparedStatement* stmt = FeatsDatabase.GetPreparedStatement(FEATS_SEL_PICKS);
                stmt->SetData(0, guid);
                SetPreparedQuery(LOAD_PICKS, stmt);
                stmt = FeatsDatabase.GetPreparedStatement(FEATS_SEL_REPLACED);
                stmt->SetData(0, guid);
                SetPreparedQuery(LOAD_REPLACED, stmt);
            }
        };

        PlayerData* data = GetData(player);
        data->Loaded = false;
        uint32 const loadId = ++data->LoadId;
        ObjectGuid const guid = player->GetGUID();

        auto holder = std::make_shared<LoadHolder>(guid.GetCounter());
        player->GetSession()->AddQueryHolderCallback(FeatsDatabase.DelayQueryHolder(holder)).AfterComplete(
            [this, guid, loadId](SQLQueryHolderBase const& result)
            {
                Player* player = ObjectAccessor::FindConnectedPlayer(guid);
                if (!player)
                    return;

                PlayerData* data = GetData(player);
                if (data->LoadId != loadId)
                    return;

                for (uint8 spec = 0; spec < MaxSpecs; ++spec)
                {
                    data->Picks[spec].clear();
                    data->Replaced[spec].clear();
                }

                if (PreparedQueryResult picks = result.GetPreparedResult(LoadHolder::LOAD_PICKS))
                {
                    do
                    {
                        Field* f = picks->Fetch();
                        uint8 spec = f[0].Get<uint8>();
                        uint8 tier = f[1].Get<uint8>();
                        uint32 featId = f[2].Get<uint32>();
                        Feat const* feat = GetFeat(featId);
                        // A feat removed from the data, moved to another row or of another class is ignored (and
                        // its row stays in the database, so restoring the data restores the pick).
                        if (spec >= MaxSpecs || !feat || feat->Tier != tier || feat->ClassId != player->getClass())
                        {
                            LOG_WARN("module.feats", "feats: {} has a stale pick (spec {}, row {}, feat {}), ignored",
                                player->GetName(), spec, tier, featId);
                            continue;
                        }
                        data->Picks[spec][tier] = featId;
                    } while (picks->NextRow());
                }

                if (PreparedQueryResult replaced = result.GetPreparedResult(LoadHolder::LOAD_REPLACED))
                {
                    do
                    {
                        Field* f = replaced->Fetch();
                        uint8 spec = f[0].Get<uint8>();
                        if (spec < MaxSpecs)
                            data->Replaced[spec].insert(f[1].Get<uint32>());
                    } while (replaced->NextRow());
                }

                data->Loaded = true;
                data->GateMask = GetGateMask(player);
                Refresh(player);

                if (data->HelloPending)
                {
                    data->HelloPending = false;
                    SendDefinitions(player);
                    SendState(player);
                }
            });
    }

    void Mgr::OnDelete(uint32 guidLow)
    {
        if (!_databaseReady)
            return;

        FeatsDatabaseTransaction trans = FeatsDatabase.BeginTransaction();
        for (FeatsDatabaseStatements index : { FEATS_DEL_PICKS_ALL, FEATS_DEL_REPLACED_ALL })
        {
            FeatsDatabasePreparedStatement* stmt = FeatsDatabase.GetPreparedStatement(index);
            stmt->SetData(0, guidLow);
            trans->Append(stmt);
        }
        FeatsDatabase.CommitTransaction(trans);
    }

    // ------------------------------------------------------------------------------------------------ hooks

    void Mgr::OnUpdate(Player* player, uint32 diff)
    {
        if (!IsEnabled())
            return;

        PlayerData* data = player->CustomData.Get<PlayerData>(DataKey);
        if (!data || !data->Loaded)
            return;

        // Level and stage changes that fire no hook (mod-timetravel's SetLevel, .level, bot brackets, a quest that
        // advances individual progression) are caught by comparing the active rows every few seconds.
        if (data->GateTimer <= diff)
        {
            data->GateTimer = _gateCheckInterval;
            uint32 mask = GetGateMask(player);
            if (mask != data->GateMask)
            {
                data->GateMask = mask;
                data->Dirty = true;
            }
        }
        else
            data->GateTimer -= diff;

        if (data->Dirty)
        {
            Refresh(player);
            SendState(player);
        }

        if (!data->Bound.empty())
        {
            if (data->BoundTimer <= diff)
            {
                data->BoundTimer = 500;
                UpdateBound(player, data);
            }
            else
                data->BoundTimer -= diff;
        }
    }

    void Mgr::OnLevelChanged(Player* player)
    {
        if (PlayerData* data = player->CustomData.Get<PlayerData>(DataKey))
            data->GateTimer = 0;
    }

    void Mgr::OnSpecChanged(Player* player)
    {
        PlayerData* data = player->CustomData.Get<PlayerData>(DataKey);
        if (!IsEnabled() || !data || !data->Loaded)
            return;

        Refresh(player);
        SendState(player);
    }

    void Mgr::OnLearnSpell(Player* player, uint32 spellId)
    {
        // A trainer (or a level-up) taught a spell that an active feat has replaced: take it away again.
        if (_replacedRanks.count(spellId))
            if (PlayerData* data = player->CustomData.Get<PlayerData>(DataKey))
                data->Dirty = true;
    }

    void Mgr::OnLearnTalent(Player* player)
    {
        // ROLE_BONUS spells depend on talent ranks.
        if (PlayerData* data = player->CustomData.Get<PlayerData>(DataKey))
            data->Dirty = true;
    }

    // Player::resetTalents calls this before it checks anything, so the checks that make it bail out (no talent
    // spent, not enough money) are repeated here: only a reset that will really happen clears the feats.
    // noCost == true (mod-timetravel, level-downs, the login flag, playerbots' re-randomising) never clears them.
    void Mgr::OnTalentsReset(Player* player, bool noCost)
    {
        if (!IsEnabled())
            return;

        PlayerData* data = player->CustomData.Get<PlayerData>(DataKey);
        if (!data || !data->Loaded)
            return;

        data->Dirty = true; // ROLE_BONUS spells lose their talents either way

        if (noCost || !_resetWithTalents)
            return;

        bool talentsSpent = false;
        for (auto const& [spellId, talent] : player->GetTalentMap())
            if (talent->State != PLAYERSPELL_REMOVED && (talent->specMask & player->GetActiveSpecMask()))
            {
                talentsSpent = true;
                break;
            }

        if (!talentsSpent)
            return;

        if (!sWorld->getBoolConfig(CONFIG_NO_RESET_TALENT_COST) && !player->HasEnoughMoney(player->resetTalentsCost()))
            return;

        if (data->Picks[player->GetActiveSpec() % MaxSpecs].empty())
            return;

        ResetSpec(player, player->GetActiveSpec());
        if (_announce)
            ChatHandler(player->GetSession()).SendSysMessage("Your feats have been reset together with your talents.");
    }

    void Mgr::OnSpellCast(Player* player, Spell* spell)
    {
        if (!IsEnabled())
            return;

        uint32 const spellId = spell->GetSpellInfo()->Id;
        uint32 const firstRank = sSpellMgr->GetFirstSpellInChain(spellId);

        auto floors = _floors.find(firstRank);
        if (floors != _floors.end())
        {
            for (CooldownFloor const& floor : floors->second)
            {
                if (!player->HasAura(floor.Aura))
                    continue;

                // The core applies the cooldown after this hook: raise it on the next world tick.
                uint32 const minMs = floor.MinMs;
                player->m_Events.AddEventAtOffset([player, spellId, minMs]()
                {
                    uint32 remaining = player->GetSpellCooldownDelay(spellId);
                    if (remaining && remaining < minMs)
                        player->ModifySpellCooldown(spellId, int32(minMs - remaining));
                }, 1ms);
            }
        }

        auto itr = _procs.find(firstRank);
        if (itr == _procs.end())
            return;

        for (Proc const& proc : itr->second)
        {
            if (!player->HasAura(proc.Aura) || (proc.Chance < 100.0f && !roll_chance_f(proc.Chance)))
                continue;

            Unit* target = player;
            if (proc.Target == 1)
                target = spell->m_targets.GetUnitTarget();
            if (!target)
                continue;

            player->CastSpell(target, proc.Cast, true);
            if (proc.Bound)
                GetData(player)->Bound[proc.Cast] = proc.Trigger;
        }
    }

    // A bound helper lives only as long as an aura of its trigger's chain (Inner Sanctum within Inner Fire, ...).
    void Mgr::UpdateBound(Player* player, PlayerData* data)
    {
        for (auto itr = data->Bound.begin(); itr != data->Bound.end();)
        {
            bool hasTrigger = false;
            for (uint32 rank = itr->second; rank && !hasTrigger; rank = sSpellMgr->GetNextSpellInChain(rank))
                hasTrigger = player->HasAura(rank);

            if (!player->HasAura(itr->first))
                itr = data->Bound.erase(itr);
            else if (!hasTrigger)
            {
                player->RemoveAurasDueToSpell(itr->first);
                itr = data->Bound.erase(itr);
            }
            else
                ++itr;
        }
    }

    // ------------------------------------------------------------------------------------------------ actions

    std::string Mgr::Pick(Player* player, uint32 featId, bool force)
    {
        if (!IsEnabled())
            return "disabled";

        PlayerData* data = GetData(player);
        if (!data->Loaded)
            return "loading";

        Feat const* feat = GetFeat(featId);
        if (!feat || feat->ClassId != player->getClass())
            return "unknown";

        Tier const* tier = GetTier(feat->Tier);
        if (!tier)
            return "unknown";

        if (!force && !IsTierActive(player, *tier))
            return "locked";

        if (uint32 talentId = GetBlockingTalent(player, *feat))
            return Acore::StringFormat("talent:{}", talentId);

        uint8 const spec = player->GetActiveSpec() % MaxSpecs;
        auto& picks = data->Picks[spec];
        auto itr = picks.find(feat->Tier);
        if (itr != picks.end())
        {
            if (itr->second == featId)
                return "";
            if (!force && !_freeRespec)
                return "taken";
        }

        picks[feat->Tier] = featId;

        FeatsDatabasePreparedStatement* stmt = FeatsDatabase.GetPreparedStatement(FEATS_REP_PICK);
        stmt->SetData(0, player->GetGUID().GetCounter());
        stmt->SetData(1, spec);
        stmt->SetData(2, feat->Tier);
        stmt->SetData(3, featId);
        FeatsDatabase.Execute(stmt);

        Refresh(player);
        SendState(player);
        return "";
    }

    std::string Mgr::Unpick(Player* player, uint8 tier, bool force)
    {
        if (!IsEnabled())
            return "disabled";

        PlayerData* data = GetData(player);
        if (!data->Loaded)
            return "loading";

        if (!force && !_freeRespec)
            return "noreset";

        uint8 const spec = player->GetActiveSpec() % MaxSpecs;
        if (!data->Picks[spec].erase(tier))
            return "empty";

        FeatsDatabasePreparedStatement* stmt = FeatsDatabase.GetPreparedStatement(FEATS_DEL_PICK);
        stmt->SetData(0, player->GetGUID().GetCounter());
        stmt->SetData(1, spec);
        stmt->SetData(2, tier);
        FeatsDatabase.Execute(stmt);

        Refresh(player);
        SendState(player);
        return "";
    }

    void Mgr::ResetSpec(Player* player, uint8 spec)
    {
        PlayerData* data = GetData(player);
        if (!data->Loaded || spec >= MaxSpecs)
            return;

        data->Picks[spec].clear();

        FeatsDatabasePreparedStatement* stmt = FeatsDatabase.GetPreparedStatement(FEATS_DEL_PICKS_SPEC);
        stmt->SetData(0, player->GetGUID().GetCounter());
        stmt->SetData(1, spec);
        FeatsDatabase.Execute(stmt);

        if (spec == player->GetActiveSpec())
            Refresh(player);
        SendState(player);
    }

    void Mgr::SaveReplaced(Player* player, uint8 spec, uint32 spellId, bool add) const
    {
        FeatsDatabasePreparedStatement* stmt = FeatsDatabase.GetPreparedStatement(add ? FEATS_INS_REPLACED
            : FEATS_DEL_REPLACED);
        stmt->SetData(0, player->GetGUID().GetCounter());
        stmt->SetData(1, spec);
        stmt->SetData(2, spellId);
        FeatsDatabase.Execute(stmt);
    }

    // Makes the active spec's known spells match its picks and gates. Stateless with respect to what it granted
    // before: every feat spell of the class is either wanted (learned) or not (unlearned unless a talent of the
    // character teaches the same spell). Base spells taken away by a "replaces" row are recorded, so exactly those
    // come back (and only once the character's level allows them).
    void Mgr::Refresh(Player* player)
    {
        PlayerData* data = GetData(player);
        data->Dirty = false;
        if (!IsEnabled() || !data->Loaded)
            return;

        if (IsBot(player) && _botsEnabled)
            ApplyBotPicks(player, data);

        uint8 const activeSpec = player->GetActiveSpec();
        uint8 const spec = activeSpec % MaxSpecs;
        uint8 const specMask = player->GetActiveSpecMask();
        auto const& picks = data->Picks[spec];
        std::vector<Feat const*> const& feats = GetClassFeats(player->getClass());

        // 1. what this spec should know
        std::set<uint32> wanted;
        std::map<uint32, uint32> replacing; // replaced rank -> wanted feat spell
        for (Feat const* feat : feats)
        {
            auto pick = picks.find(feat->Tier);
            Tier const* tier = GetTier(feat->Tier);
            if (pick == picks.end() || pick->second != feat->Id || !tier || !IsTierActive(player, *tier))
                continue;

            for (FeatSpell const& spell : feat->Spells)
            {
                if (spell.Role == ROLE_BONUS && GetTalentRank(player, spell.TalentId) < spell.MinRank)
                    continue;

                // A spell with trained ranks (a moved talent such as Desperate Prayer, Shadowfury, Typhoon) is granted
                // at the highest rank the character's level allows, as a trainer would.
                wanted.insert(GetLevelRank(spell.SpellId, player->GetLevel()));
                if (spell.Replaces)
                    for (uint32 rank : ChainRanks(spell.Replaces))
                        replacing[rank] = spell.SpellId;
            }
        }

        auto isTalentSpell = [player, activeSpec](uint32 spellId)
        {
            return player->HasTalent(spellId, activeSpec)
                || player->HasTalent(sSpellMgr->GetFirstSpellInChain(spellId), activeSpec);
        };

        // 2. give back base spells no wanted feat replaces any more (while the feat spell is still known, so the
        //    client can swap its action buttons back)
        std::vector<uint32> restored;
        for (uint32 spellId : data->Replaced[spec])
        {
            if (replacing.count(spellId))
                continue;

            SpellInfo const* info = sSpellMgr->GetSpellInfo(spellId);
            if (info && info->SpellLevel > player->GetLevel())
                continue; // e.g. travelled back below the spell's level: keep the record, restore it later

            if (info && !player->HasActiveSpell(spellId))
            {
                player->addSpell(spellId, specMask, true);
                if (player->IsInWorld())
                    player->SendLearnPacket(spellId, true);

                auto byItr = _replacedRanks.find(spellId);
                if (byItr != _replacedRanks.end() && player->HasActiveSpell(byItr->second))
                    SendSuperceded(player, byItr->second, spellId);
            }
            restored.push_back(spellId);
        }
        for (uint32 spellId : restored)
        {
            data->Replaced[spec].erase(spellId);
            SaveReplaced(player, spec, spellId, false);
        }

        // 3. unlearn feat spells (any rank) this spec should not know. Removing a rank can re-activate a lower one, so
        //    the pass runs until nothing changes (a chain has at most a handful of ranks).
        std::vector<uint32> const& classSpells = player->getClass() < MAX_CLASSES ? _classSpells[player->getClass()]
            : _classSpells[0];
        for (uint8 pass = 0; pass < 6; ++pass)
        {
            bool removed = false;
            for (uint32 spellId : classSpells)
            {
                if (wanted.count(spellId) || !player->HasActiveSpell(spellId) || isTalentSpell(spellId))
                    continue;

                player->removeSpell(spellId, specMask, false);
                removed = true;
            }
            if (!removed)
                break;
        }

        // 4. learn wanted spells, take replaced base spells away, re-apply passives a spec swap left off
        for (uint32 spellId : wanted)
        {
            SpellInfo const* info = sSpellMgr->GetSpellInfo(spellId);
            if (!info)
                continue;

            if (!player->HasActiveSpell(spellId))
            {
                player->addSpell(spellId, specMask, true);
                if (player->IsInWorld())
                    player->SendLearnPacket(spellId, true);
            }
            else if (info->IsPassive() && !player->HasAura(spellId) && player->IsInWorld()
                && player->IsNeedCastPassiveSpellAtLearn(info))
                player->CastSpell(player, spellId, true); // form passives only in their form (core shapeshift boosts)
        }

        for (auto const& [rank, featSpell] : replacing)
        {
            if (!player->HasActiveSpell(rank) || isTalentSpell(rank))
                continue;

            player->removeSpell(rank, specMask, false, false);
            SendSuperceded(player, rank, featSpell);
            if (data->Replaced[spec].insert(rank).second)
                SaveReplaced(player, spec, rank, true);
        }
    }

    // ------------------------------------------------------------------------------------------------ bots

    uint8 Mgr::GetMainTalentTab(Player* player) const
    {
        std::array<uint32, 3> points{};
        for (auto const& [spellId, talent] : player->GetTalentMap())
        {
            if (talent->State == PLAYERSPELL_REMOVED || !(talent->specMask & player->GetActiveSpecMask()))
                continue;

            TalentEntry const* entry = sTalentStore.LookupEntry(talent->talentID);
            TalentTabEntry const* tab = entry ? sTalentTabStore.LookupEntry(entry->TalentTab) : nullptr;
            if (!tab || tab->tabpage >= points.size())
                continue;

            for (uint8 rank = 0; rank < MAX_TALENT_RANK; ++rank)
                if (entry->RankID[rank] == spellId)
                    points[tab->tabpage] += rank + 1;
        }
        return uint8(std::max_element(points.begin(), points.end()) - points.begin());
    }

    // Bots fill every active, empty row from mod_feats_bot_template (class, main talent tab), lowest priority first,
    // skipping feats blocked by a known talent. The picks are saved like a player's.
    void Mgr::ApplyBotPicks(Player* player, PlayerData* data)
    {
        auto itr = _botTemplate.find({ player->getClass(), GetMainTalentTab(player) });
        if (itr == _botTemplate.end())
            return;

        uint8 const spec = player->GetActiveSpec() % MaxSpecs;
        for (auto const& [tierId, choices] : itr->second)
        {
            Tier const* tier = GetTier(tierId);
            if (!tier || data->Picks[spec].count(tierId) || !IsTierActive(player, *tier))
                continue;

            for (BotChoice const& choice : choices)
            {
                Feat const* feat = GetFeat(choice.FeatId);
                if (!feat || GetBlockingTalent(player, *feat))
                    continue;

                data->Picks[spec][tierId] = feat->Id;
                FeatsDatabasePreparedStatement* stmt = FeatsDatabase.GetPreparedStatement(FEATS_REP_PICK);
                stmt->SetData(0, player->GetGUID().GetCounter());
                stmt->SetData(1, spec);
                stmt->SetData(2, tierId);
                stmt->SetData(3, feat->Id);
                FeatsDatabase.Execute(stmt);
                break;
            }
        }
    }

    // ------------------------------------------------------------------------------------------------ protocol
    //
    // client -> server: HELLO | PICK <feat> | UNPICK <tier>
    // server -> client:
    //   DEFS <count>                                       start of the definitions for the player's class
    //   DEF <feat> <tier> <col> <spell> <excl,...|-> <name> [<description>]
    //       excl = <talent>.<tab>.<row>.<col>[.B]   (.B: option B, the talent exists only as this feat)
    //   TIERS <tier>:<level>:<active>:<name>,...           every row, in order
    //   STATE <activeSpec> <numSpecs> <freeRespec> <resetWithTalents> <tier>:<feat>,...|-
    //   BLOCK <talent>.<tab>.<row>.<col>:<feat>,...|-      talents the player cannot learn (feat 0 = option B)
    //   OK <feat> | ERR <code>

    bool Mgr::HandleAddonWhisper(Player* player, std::string const& msg)
    {
        std::string_view view(msg);
        std::size_t const prefixLen = std::char_traits<char>::length(AddonPrefix);
        if (view.size() <= prefixLen || view.substr(0, prefixLen) != AddonPrefix || view[prefixLen] != '\t')
            return false;

        if (!IsEnabled())
            return true;

        std::vector<std::string_view> args = Acore::Tokenize(view.substr(prefixLen + 1), ' ', false);
        if (args.empty())
            return true;

        PlayerData* data = GetData(player);
        if (args[0] == "HELLO")
        {
            if (!data->Loaded)
            {
                data->HelloPending = true;
                return true;
            }
            SendDefinitions(player);
            SendState(player);
        }
        else if (args[0] == "PICK" && args.size() > 1)
        {
            Optional<uint32> featId = Acore::StringTo<uint32>(args[1]);
            std::string error = featId ? Pick(player, *featId, false) : "unknown";
            SendAddon(player, error.empty() ? Acore::StringFormat("OK {}", *featId) : "ERR " + error);
        }
        else if (args[0] == "UNPICK" && args.size() > 1)
        {
            Optional<uint8> tier = Acore::StringTo<uint8>(args[1]);
            std::string error = tier ? Unpick(player, *tier, false) : "empty";
            SendAddon(player, error.empty() ? "OK 0" : "ERR " + error);
        }
        return true;
    }

    void Mgr::SendDefinitions(Player* player)
    {
        std::vector<Feat const*> const& feats = GetClassFeats(player->getClass());
        SendAddon(player, Acore::StringFormat("DEFS {}", feats.size()));
        for (Feat const* feat : feats)
        {
            uint32 display = feat->DisplaySpell;
            for (FeatSpell const& spell : feat->Spells)
                if (!display && spell.Role == ROLE_LEARN)
                    display = spell.SpellId;

            std::string exclusions;
            for (Exclusion const& exclusion : feat->Exclusions)
                exclusions += (exclusions.empty() ? "" : ",") + TalentLocation(exclusion.TalentId)
                    + (exclusion.Mode == EXCLUSION_REMOVED ? ".B" : "");

            std::string line = Acore::StringFormat("DEF {} {} {} {} {} {}", feat->Id, feat->Tier, feat->Col, display,
                exclusions.empty() ? "-" : exclusions, Escape(feat->Name));
            if (!feat->Description.empty())
                line += " " + Escape(feat->Description);
            if (line.size() > MaxPayload)
                line.resize(MaxPayload);
            SendAddon(player, line);
        }
    }

    void Mgr::SendState(Player* player)
    {
        PlayerData* data = player->CustomData.Get<PlayerData>(DataKey);
        if (!IsEnabled() || !data || !data->Loaded)
            return;

        auto flush = [&](std::string const& head, std::vector<std::string> const& items)
        {
            std::string line = head;
            bool any = false;
            for (std::string const& item : items)
            {
                if (line.size() + item.size() + 1 > MaxPayload)
                {
                    SendAddon(player, line);
                    line = head;
                    any = false;
                }
                line += (any ? "," : "") + item;
                any = true;
            }
            if (!any)
                line += "-";
            SendAddon(player, line);
        };

        std::vector<std::string> tiers;
        for (Tier const& tier : _tiers)
            tiers.push_back(Acore::StringFormat("{}:{}:{}:{}", tier.Id, GetTierLevel(tier, player->getClass()),
                IsTierActive(player, tier) ? 1 : 0, Escape(tier.Name)));
        flush("TIERS ", tiers);

        uint8 const spec = player->GetActiveSpec() % MaxSpecs;
        std::vector<std::string> picks;
        for (auto const& [tier, featId] : data->Picks[spec])
            picks.push_back(Acore::StringFormat("{}:{}", tier, featId));
        flush(Acore::StringFormat("STATE {} {} {} {} ", spec, player->GetSpecsCount(), _freeRespec ? 1 : 0,
            _resetWithTalents ? 1 : 0), picks);

        std::vector<std::string> blocks;
        for (uint32 talentId : _removedTalents)
            blocks.push_back(Acore::StringFormat("{}:0", TalentLocation(talentId)));
        for (auto const& [talentId, featIds] : _blockedBy)
            if (uint32 featId = GetBlockingFeat(player, talentId))
                blocks.push_back(Acore::StringFormat("{}:{}", TalentLocation(talentId), featId));
        flush("BLOCK ", blocks);

        for (auto const& listener : _stateListeners)
            listener(player);
    }

    void Mgr::SendAddon(Player* player, std::string_view payload) const
    {
        if (IsBot(player))
            return;

        WorldPacket data;
        std::string text = Acore::StringFormat("{}\t{}", AddonPrefix, payload);
        ChatHandler::BuildChatPacket(data, CHAT_MSG_WHISPER, LANG_ADDON, player, player, text);
        player->SendDirectMessage(&data);
    }
}
