/*
 * mod-feats: the module's own pool of connections to the characters database (see core ModuleDatabasePool).
 *
 * The tables live in the characters database and are created by the core updater from the module's
 * data/sql/db-characters; this pool only opens connections and prepares the module's statements, so the module never
 * builds SQL from strings and never touches the core's CharacterDatabase statement enum.
 */

#ifndef MOD_FEATS_DATABASE_H
#define MOD_FEATS_DATABASE_H

#include "DatabaseEnvFwd.h"
#include "ModuleDatabasePool.h"
#include "MySQLConnection.h"
#include "PreparedStatement.h"
#include "QueryHolder.h"
#include "Transaction.h"
#include <memory>

// Every statement is served by a PRIMARY KEY: mod_feats_character (guid, spec, tier) and
// mod_feats_character_replaced (guid, spec, spell_id); all of them lead with guid.
enum FeatsDatabaseStatements : uint32
{
    FEATS_SEL_PICKS,            // guid
    FEATS_REP_PICK,             // guid, spec, tier, feat_id
    FEATS_DEL_PICK,             // guid, spec, tier
    FEATS_DEL_PICKS_SPEC,       // guid, spec
    FEATS_DEL_PICKS_ALL,        // guid
    FEATS_SEL_REPLACED,         // guid
    FEATS_INS_REPLACED,         // guid, spec, spell_id
    FEATS_DEL_REPLACED,         // guid, spec, spell_id
    FEATS_DEL_REPLACED_ALL,     // guid

    MAX_FEATS_STATEMENTS
};

class FeatsDatabaseConnection : public MySQLConnection
{
public:
    typedef FeatsDatabaseStatements Statements;

    FeatsDatabaseConnection(MySQLConnectionInfo& connInfo);
    FeatsDatabaseConnection(ProducerConsumerQueue<SQLOperation*>* queue, MySQLConnectionInfo& connInfo);
    ~FeatsDatabaseConnection() override;

    void DoPrepareStatements() override;
};

using FeatsDatabasePreparedStatement = PreparedStatement<FeatsDatabaseConnection>;
using FeatsDatabaseTransaction = std::shared_ptr<Transaction<FeatsDatabaseConnection>>;
using FeatsDatabaseQueryHolder = SQLQueryHolder<FeatsDatabaseConnection>;

class FeatsDatabasePool : public ModuleDatabasePool
{
public:
    FeatsDatabasePreparedStatement* GetPreparedStatement(FeatsDatabaseStatements index)
    {
        return new FeatsDatabasePreparedStatement(index, GetPreparedStatementParamCount(index));
    }

    FeatsDatabaseTransaction BeginTransaction()
    {
        return std::make_shared<Transaction<FeatsDatabaseConnection>>();
    }

protected:
    MySQLConnection* CreateConnection(MySQLConnectionInfo& connInfo) override
    {
        return new FeatsDatabaseConnection(connInfo);
    }

    MySQLConnection* CreateAsyncConnection(ProducerConsumerQueue<SQLOperation*>* queue,
        MySQLConnectionInfo& connInfo) override
    {
        return new FeatsDatabaseConnection(queue, connInfo);
    }
};

extern FeatsDatabasePool FeatsDatabase;

#endif
