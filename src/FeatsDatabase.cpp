/*
 * mod-feats: prepared statements of the module's characters-database pool.
 */

#include "FeatsDatabase.h"
#include "MySQLPreparedStatement.h"

FeatsDatabasePool FeatsDatabase;

void FeatsDatabaseConnection::DoPrepareStatements()
{
    if (!m_reconnecting)
        m_stmts.resize(MAX_FEATS_STATEMENTS);

    // CONNECTION_ASYNC: the pool runs one async connection and every call is a query holder, an Execute or a
    // transaction, so the statements are not prepared on the (mandatory, otherwise idle) synchronous connection.
    PrepareStatement(FEATS_SEL_PICKS,
        "SELECT `spec`, `tier`, `feat_id` FROM `mod_feats_character` WHERE `guid` = ?", CONNECTION_ASYNC);
    PrepareStatement(FEATS_REP_PICK,
        "REPLACE INTO `mod_feats_character` (`guid`, `spec`, `tier`, `feat_id`) VALUES (?, ?, ?, ?)",
        CONNECTION_ASYNC);
    PrepareStatement(FEATS_DEL_PICK,
        "DELETE FROM `mod_feats_character` WHERE `guid` = ? AND `spec` = ? AND `tier` = ?", CONNECTION_ASYNC);
    PrepareStatement(FEATS_DEL_PICKS_SPEC,
        "DELETE FROM `mod_feats_character` WHERE `guid` = ? AND `spec` = ?", CONNECTION_ASYNC);
    PrepareStatement(FEATS_DEL_PICKS_ALL,
        "DELETE FROM `mod_feats_character` WHERE `guid` = ?", CONNECTION_ASYNC);
    PrepareStatement(FEATS_SEL_REPLACED,
        "SELECT `spec`, `spell_id` FROM `mod_feats_character_replaced` WHERE `guid` = ?", CONNECTION_ASYNC);
    PrepareStatement(FEATS_INS_REPLACED,
        "INSERT IGNORE INTO `mod_feats_character_replaced` (`guid`, `spec`, `spell_id`) VALUES (?, ?, ?)",
        CONNECTION_ASYNC);
    PrepareStatement(FEATS_DEL_REPLACED,
        "DELETE FROM `mod_feats_character_replaced` WHERE `guid` = ? AND `spec` = ? AND `spell_id` = ?",
        CONNECTION_ASYNC);
    PrepareStatement(FEATS_DEL_REPLACED_ALL,
        "DELETE FROM `mod_feats_character_replaced` WHERE `guid` = ?", CONNECTION_ASYNC);
}

FeatsDatabaseConnection::FeatsDatabaseConnection(MySQLConnectionInfo& connInfo) : MySQLConnection(connInfo)
{
}

FeatsDatabaseConnection::FeatsDatabaseConnection(ProducerConsumerQueue<SQLOperation*>* queue,
    MySQLConnectionInfo& connInfo) : MySQLConnection(queue, connInfo)
{
}

FeatsDatabaseConnection::~FeatsDatabaseConnection()
{
}
