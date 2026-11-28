/*
 * mod-feats: script hooks and GM commands. All behaviour lives in FeatMgr.cpp.
 */

#include "Chat.h"
#include "CommandScript.h"
#include "Config.h"
#include "DatabaseScript.h"
#include "FeatMgr.h"
#include "FeatsDatabase.h"
#include "Log.h"
#include "Player.h"
#include "PlayerScript.h"
#include "ScriptMgr.h"
#include "SpellInfo.h"
#include "SpellMgr.h"
#include "StringFormat.h"
#include "WorldScript.h"

using namespace Acore::ChatCommands;

namespace
{
    // Opens the module's own pool of connections to the characters database and prepares its statements. The tables
    // come from data/sql/db-characters, applied by the core updater. Any failure leaves the module disabled.
    class FeatsDatabaseScript : public DatabaseScript
    {
    public:
        FeatsDatabaseScript() : DatabaseScript("FeatsDatabaseScript") { }

        bool OnModuleDatabasesLoading() override
        {
            sFeatMgr->SetDatabaseReady(false);

            // Read directly: OnAfterConfigLoad (LoadConfig) only runs after the databases are loaded.
            if (!sConfigMgr->GetOption<bool>("Feats.Enable", true))
            {
                LOG_INFO("module.feats", "feats: disabled in its config, its database pool is not opened");
                return true;
            }

            std::string dbString = sConfigMgr->GetOption<std::string>("Feats.DatabaseInfo", "");
            if (dbString.empty())
                dbString = sConfigMgr->GetOption<std::string>("CharacterDatabaseInfo", "");

            if (dbString.empty())
                return Disable("neither Feats.DatabaseInfo nor CharacterDatabaseInfo is set");

            // One async connection runs every query and write in issue order; the sync connection stays idle.
            FeatsDatabase.SetConnectionInfo(dbString, 1, 1);

            if (uint32 error = FeatsDatabase.Open())
                return Disable(Acore::StringFormat("its database could not be opened (error {})", error));

            if (!FeatsDatabase.PrepareStatements())
                return Disable("its prepared statements could not be prepared");

            sFeatMgr->SetDatabaseReady(true);
            LOG_INFO("module.feats", "feats: database pool for `{}` ready",
                FeatsDatabase.GetConnectionInfo()->database);
            return true;
        }

        void OnModuleDatabasesKeepAlive() override
        {
            if (sFeatMgr->IsDatabaseReady())
                FeatsDatabase.KeepAlive();
        }

        void OnModuleDatabasesClosing() override
        {
            sFeatMgr->SetDatabaseReady(false);
            FeatsDatabase.Close();
        }

        void OnDatabaseWarnAboutSyncQueries(bool apply) override
        {
            FeatsDatabase.WarnAboutSyncQueries(apply);
        }

    private:
        static bool Disable(std::string const& why)
        {
            LOG_ERROR("module.feats", "feats: mod-feats is disabled: {}", why);
            FeatsDatabase.Close();
            sFeatMgr->SetDatabaseReady(false);
            return true;
        }
    };

    class FeatsWorldScript : public WorldScript
    {
    public:
        FeatsWorldScript() : WorldScript("FeatsWorldScript",
            { WORLDHOOK_ON_AFTER_CONFIG_LOAD, WORLDHOOK_ON_STARTUP }) { }

        void OnAfterConfigLoad(bool /*reload*/) override
        {
            sFeatMgr->LoadConfig();
        }

        void OnStartup() override
        {
            sFeatMgr->LoadData();
            sFeatMgr->ApplyTuning();
        }
    };

    class FeatsPlayerScript : public PlayerScript
    {
    public:
        FeatsPlayerScript() : PlayerScript("FeatsPlayerScript", {
            PLAYERHOOK_ON_LOGIN,
            PLAYERHOOK_ON_DELETE,
            PLAYERHOOK_ON_UPDATE,
            PLAYERHOOK_ON_LEVEL_CHANGED,
            PLAYERHOOK_ON_AFTER_SPEC_SLOT_CHANGED,
            PLAYERHOOK_ON_LEARN_SPELL,
            PLAYERHOOK_ON_SPELL_CAST,
            PLAYERHOOK_ON_PLAYER_LEARN_TALENTS,
            PLAYERHOOK_ON_TALENTS_RESET,
            PLAYERHOOK_CAN_LEARN_TALENT,
            PLAYERHOOK_CAN_PLAYER_USE_PRIVATE_CHAT }) { }

        void OnPlayerLogin(Player* player) override
        {
            sFeatMgr->OnLogin(player);
        }

        void OnPlayerDelete(ObjectGuid guid, uint32 /*accountId*/) override
        {
            sFeatMgr->OnDelete(guid.GetCounter());
        }

        void OnPlayerUpdate(Player* player, uint32 diff) override
        {
            sFeatMgr->OnUpdate(player, diff);
        }

        void OnPlayerLevelChanged(Player* player, uint8 /*oldLevel*/) override
        {
            sFeatMgr->OnLevelChanged(player);
        }

        void OnPlayerAfterSpecSlotChanged(Player* player, uint8 /*newSlot*/) override
        {
            sFeatMgr->OnSpecChanged(player);
        }

        void OnPlayerLearnSpell(Player* player, uint32 spellId) override
        {
            sFeatMgr->OnLearnSpell(player, spellId);
        }

        void OnPlayerSpellCast(Player* player, Spell* spell, bool /*skipCheck*/) override
        {
            sFeatMgr->OnSpellCast(player, spell);
        }

        void OnPlayerLearnTalents(Player* player, uint32 /*talentId*/, uint32 /*talentRank*/,
            uint32 /*spellId*/) override
        {
            sFeatMgr->OnLearnTalent(player);
        }

        void OnPlayerTalentsReset(Player* player, bool noCost) override
        {
            sFeatMgr->OnTalentsReset(player, noCost);
        }

        // Option A (EXCLUSIVE) and B (REMOVED). Player::LearnTalent asks this first, so it covers the talent frame,
        // preview talents, playerbots and mod-timetravel's talent restore.
        bool OnPlayerCanLearnTalent(Player* player, TalentEntry const* talent, uint32 /*rank*/) override
        {
            return sFeatMgr->CanLearnTalent(player, talent);
        }

        // FeatsUI whispers "FEAT\t<command>" to the player itself; swallow it here.
        bool OnPlayerCanUseChat(Player* player, uint32 type, uint32 language, std::string& msg,
            Player* receiver) override
        {
            if (type != CHAT_MSG_WHISPER || language != LANG_ADDON || receiver != player)
                return true;

            return !sFeatMgr->HandleAddonWhisper(player, msg);
        }
    };

    class FeatsCommandScript : public CommandScript
    {
    public:
        FeatsCommandScript() : CommandScript("FeatsCommandScript") { }

        ChatCommandTable GetCommands() const override
        {
            static ChatCommandTable featTable =
            {
                { "list",    HandleList,    SEC_GAMEMASTER,    Console::No },
                { "learn",   HandleLearn,   SEC_GAMEMASTER,    Console::No },
                { "unlearn", HandleUnlearn, SEC_GAMEMASTER,    Console::No },
                { "reset",   HandleReset,   SEC_GAMEMASTER,    Console::No },
                { "reload",  HandleReload,  SEC_ADMINISTRATOR, Console::Yes },
            };

            static ChatCommandTable commandTable =
            {
                { "feat", featTable },
            };

            return commandTable;
        }

        static Player* Target(ChatHandler* handler)
        {
            if (!sFeatMgr->IsEnabled())
            {
                handler->SendErrorMessage("Feats are disabled (see Feats.Enable and the worldserver log).", false);
                return nullptr;
            }

            Player* target = handler->getSelectedPlayerOrSelf();
            if (!target)
                handler->SendErrorMessage("No player selected.", false);
            return target;
        }

        static std::string FeatName(uint32 featId)
        {
            Feats::Feat const* feat = sFeatMgr->GetFeat(featId);
            return feat ? Acore::StringFormat("{} {}", featId, feat->Name)
                : Acore::StringFormat("{} (unknown)", featId);
        }

        // .feat list: rows, gates, the class's feats and the picks of both specs.
        static bool HandleList(ChatHandler* handler)
        {
            Player* target = Target(handler);
            if (!target)
                return false;

            Feats::PlayerData* data = Feats::Mgr::GetData(target);
            handler->PSendSysMessage("{}: active spec {}{}", target->GetName(), target->GetActiveSpec() + 1,
                data->Loaded ? "" : " (still loading)");

            for (Feats::Tier const& tier : sFeatMgr->GetTiers())
            {
                handler->PSendSysMessage("Row {} ({}, level {}, stage {}): {}", tier.Id, tier.Name,
                    Feats::Mgr::GetTierLevel(tier, target->getClass()),
                    tier.Progression, sFeatMgr->IsTierActive(target, tier) ? "active" : "locked");

                for (uint8 spec = 0; spec < Feats::MaxSpecs; ++spec)
                {
                    auto itr = data->Picks[spec].find(tier.Id);
                    if (itr != data->Picks[spec].end())
                        handler->PSendSysMessage("  spec {} pick: {}", spec + 1, FeatName(itr->second));
                }

                for (Feats::Feat const* feat : sFeatMgr->GetClassFeats(target->getClass()))
                    if (feat->Tier == tier.Id)
                    {
                        uint32 talent = sFeatMgr->GetBlockingTalent(target, *feat);
                        handler->PSendSysMessage("    [{}] {}{}", feat->Col, FeatName(feat->Id),
                            talent ? Acore::StringFormat(" (blocked by talent {})", talent) : "");
                    }
            }
            return true;
        }

        // .feat learn <feat>: picks it into its row of the active spec, ignoring the level gate and an existing pick.
        static bool HandleLearn(ChatHandler* handler, uint32 featId)
        {
            Player* target = Target(handler);
            if (!target)
                return false;

            std::string error = sFeatMgr->Pick(target, featId, true);
            if (!error.empty())
            {
                handler->SendErrorMessage(Acore::StringFormat("Cannot pick feat {}: {}", featId, error), false);
                return false;
            }

            handler->PSendSysMessage("{} picked feat {}.", target->GetName(), FeatName(featId));
            return true;
        }

        // .feat unlearn <row>: empties one row of the active spec.
        static bool HandleUnlearn(ChatHandler* handler, uint8 tier)
        {
            Player* target = Target(handler);
            if (!target)
                return false;

            std::string error = sFeatMgr->Unpick(target, tier, true);
            if (!error.empty())
            {
                handler->SendErrorMessage(Acore::StringFormat("Cannot empty row {}: {}", tier, error), false);
                return false;
            }

            handler->PSendSysMessage("Row {} of {} is empty.", tier, target->GetName());
            return true;
        }

        // .feat reset [spec 1|2]: empties every row of the active (or the given) spec, free of charge.
        static bool HandleReset(ChatHandler* handler, Optional<uint8> spec)
        {
            Player* target = Target(handler);
            if (!target)
                return false;

            uint8 index = spec && *spec >= 1 ? uint8(*spec - 1) : target->GetActiveSpec();
            if (index >= Feats::MaxSpecs)
            {
                handler->SendErrorMessage("Spec must be 1 or 2.", false);
                return false;
            }

            sFeatMgr->ResetSpec(target, index);
            handler->PSendSysMessage("Feats of spec {} of {} reset.", index + 1, target->GetName());
            return true;
        }

        static bool HandleReload(ChatHandler* handler)
        {
            sFeatMgr->LoadConfig();
            sFeatMgr->LoadData();
            sFeatMgr->ApplyTuning();
            handler->PSendSysMessage("Feats: {} rows, {} feats loaded. Online players refresh on their next change.",
                sFeatMgr->GetTiers().size(), sFeatMgr->GetFeatCount());
            return true;
        }
    };
}

void AddSC_mod_feats()
{
    new FeatsDatabaseScript();
    new FeatsWorldScript();
    new FeatsPlayerScript();
    new FeatsCommandScript();
}
