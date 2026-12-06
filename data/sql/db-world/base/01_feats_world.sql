-- mod-feats: feat definitions (the class data is generated into 02_feats_data.sql by tools/make_feats.py).
-- Safe to re-run. Rows (tiers) and their unlock levels are data; edit them here or with an update file.
-- Generated data only (02_feats_data.sql refills every table), so the tables are recreated each time this file is
-- applied:
-- CREATE TABLE IF NOT EXISTS alone kept an older schema on a live DB (missing columns, e.g. mod_feats_proc.chance).
DROP TABLE IF EXISTS `mod_feats_tier`, `mod_feats_tier_class`, `mod_feats_feat`, `mod_feats_spell`,
  `mod_feats_exclusion`, `mod_feats_proc`, `mod_feats_cooldown_floor`, `mod_feats_tuning`, `mod_feats_bot_template`;

CREATE TABLE IF NOT EXISTS `mod_feats_tier` (
  `tier` TINYINT UNSIGNED NOT NULL COMMENT 'row number, 1-based',
  `required_level` TINYINT UNSIGNED NOT NULL COMMENT 'character level that unlocks the row',
  `required_progression` TINYINT UNSIGNED NOT NULL DEFAULT 0 COMMENT 'individual-progression state (0 none)',
  `name` VARCHAR(50) NOT NULL DEFAULT '' COMMENT 'row label in FeatsUI',
  PRIMARY KEY (`tier`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COMMENT='mod-feats: feat rows and their unlock gate';

CREATE TABLE IF NOT EXISTS `mod_feats_tier_class` (
  `tier` TINYINT UNSIGNED NOT NULL COMMENT 'mod_feats_tier.tier',
  `class` TINYINT UNSIGNED NOT NULL COMMENT 'ChrClasses id',
  `required_level` TINYINT UNSIGNED NOT NULL COMMENT 'replaces mod_feats_tier.required_level for this class',
  PRIMARY KEY (`tier`, `class`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COMMENT='mod-feats: per-class row unlock levels';

CREATE TABLE IF NOT EXISTS `mod_feats_feat` (
  `feat_id` INT UNSIGNED NOT NULL COMMENT 'our id; convention: the feat''s main spell id',
  `class` TINYINT UNSIGNED NOT NULL COMMENT 'ChrClasses id',
  `tier` TINYINT UNSIGNED NOT NULL COMMENT 'mod_feats_tier.tier',
  `col` TINYINT UNSIGNED NOT NULL COMMENT 'position in the row, 0-based',
  `display_spell` INT UNSIGNED NOT NULL DEFAULT 0 COMMENT 'icon and tooltip spell in FeatsUI (0 = first learned spell)',
  `name` VARCHAR(100) NOT NULL,
  `description` VARCHAR(200) NOT NULL DEFAULT '' COMMENT 'optional FeatsUI text instead of the spell tooltip',
  `comment` VARCHAR(255) NOT NULL DEFAULT '',
  PRIMARY KEY (`feat_id`),
  KEY `idx_class_tier` (`class`, `tier`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COMMENT='mod-feats: the feats';

CREATE TABLE IF NOT EXISTS `mod_feats_spell` (
  `feat_id` INT UNSIGNED NOT NULL COMMENT 'mod_feats_feat.feat_id',
  `spell_id` INT UNSIGNED NOT NULL COMMENT 'spell learned while the feat is active',
  `role` TINYINT UNSIGNED NOT NULL DEFAULT 0 COMMENT '0 learn, 1 bonus (only while talent_id is known at >= min_rank)',
  `replaces` INT UNSIGNED NOT NULL DEFAULT 0 COMMENT 'base spell (all ranks) swapped out while spell_id is known',
  `talent_id` INT UNSIGNED NOT NULL DEFAULT 0 COMMENT 'Talent.dbc id (role 1)',
  `min_rank` TINYINT UNSIGNED NOT NULL DEFAULT 0 COMMENT '1-based talent rank (role 1)',
  `comment` VARCHAR(255) NOT NULL DEFAULT '',
  PRIMARY KEY (`feat_id`, `spell_id`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COMMENT='mod-feats: spells a feat teaches';

CREATE TABLE IF NOT EXISTS `mod_feats_exclusion` (
  `feat_id` INT UNSIGNED NOT NULL COMMENT 'mod_feats_feat.feat_id',
  `talent_id` INT UNSIGNED NOT NULL COMMENT 'Talent.dbc id',
  `mode` TINYINT UNSIGNED NOT NULL DEFAULT 0 COMMENT '1: the talent moved into the feat and is removed from its tree (the only mode)',
  `comment` VARCHAR(255) NOT NULL DEFAULT '',
  PRIMARY KEY (`feat_id`, `talent_id`),
  KEY `idx_talent` (`talent_id`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COMMENT='mod-feats: feat <-> talent exclusions';

CREATE TABLE IF NOT EXISTS `mod_feats_proc` (
  `aura_spell` INT UNSIGNED NOT NULL COMMENT 'feat aura the caster must have',
  `trigger_spell` INT UNSIGNED NOT NULL COMMENT 'any rank of this spell, when cast, fires the proc',
  `cast_spell` INT UNSIGNED NOT NULL COMMENT 'spell cast (triggered)',
  `target` TINYINT UNSIGNED NOT NULL DEFAULT 0 COMMENT '0 self, 1 the trigger spell''s unit target',
  `chance` FLOAT NOT NULL DEFAULT 100 COMMENT 'percent',
  `bound` TINYINT UNSIGNED NOT NULL DEFAULT 0 COMMENT '1: cast_spell ends with the trigger chain aura',
  `comment` VARCHAR(255) NOT NULL DEFAULT '',
  PRIMARY KEY (`aura_spell`, `trigger_spell`, `cast_spell`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COMMENT='mod-feats: casts that trigger a feat effect';

CREATE TABLE IF NOT EXISTS `mod_feats_cooldown_floor` (
  `aura_spell` INT UNSIGNED NOT NULL COMMENT 'feat aura the caster must have',
  `spell_id` INT UNSIGNED NOT NULL COMMENT 'any rank of this spell',
  `min_ms` INT UNSIGNED NOT NULL COMMENT 'the cooldown never ends sooner than this after a cast',
  `comment` VARCHAR(255) NOT NULL DEFAULT '',
  PRIMARY KEY (`aura_spell`, `spell_id`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COMMENT='mod-feats: cooldown floors (D4 / 6.0)';

CREATE TABLE IF NOT EXISTS `mod_feats_tuning` (
  `spell_id` INT UNSIGNED NOT NULL,
  `effect_index` TINYINT UNSIGNED NOT NULL,
  `pct` FLOAT NOT NULL DEFAULT 100 COMMENT 'BasePoints scale in percent, applied in memory at startup and .feat reload',
  `comment` VARCHAR(255) NOT NULL DEFAULT '',
  PRIMARY KEY (`spell_id`, `effect_index`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COMMENT='mod-feats: runtime value tuning';

CREATE TABLE IF NOT EXISTS `mod_feats_bot_template` (
  `class` TINYINT UNSIGNED NOT NULL COMMENT 'ChrClasses id',
  `spec_tab` TINYINT UNSIGNED NOT NULL COMMENT 'main talent tree, 0-2 (TalentTab.tabpage)',
  `tier` TINYINT UNSIGNED NOT NULL COMMENT 'mod_feats_tier.tier',
  `feat_id` INT UNSIGNED NOT NULL COMMENT 'mod_feats_feat.feat_id',
  `priority` TINYINT UNSIGNED NOT NULL DEFAULT 0 COMMENT 'lowest first; a feat blocked by a known talent is skipped',
  PRIMARY KEY (`class`, `spec_tab`, `tier`, `feat_id`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COMMENT='mod-feats: playerbot feat preferences';

-- Rows: D15 (40 / 60 / 80; was 30 / 65 / 75), gated by level only. Death Knights start at 55, so they have row 1 at once
-- without an override; mod_feats_tier_class is there for any class that should unlock a row at another level.
DELETE FROM `mod_feats_tier`;
INSERT INTO `mod_feats_tier` (`tier`, `required_level`, `required_progression`, `name`) VALUES
(1, 40, 0, 'Classic'),
(2, 60, 0, 'Burning Crusade'),
(3, 80, 0, 'Wrath of the Lich King');
