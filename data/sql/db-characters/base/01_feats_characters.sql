-- mod-feats: feat picks per character and talent spec, and the base spells a picked feat took away. Safe to re-run.
CREATE TABLE IF NOT EXISTS `mod_feats_character` (
  `guid` INT UNSIGNED NOT NULL COMMENT 'characters.guid',
  `spec` TINYINT UNSIGNED NOT NULL COMMENT 'talent spec (0 primary, 1 secondary)',
  `tier` TINYINT UNSIGNED NOT NULL COMMENT 'world mod_feats_tier.tier',
  `feat_id` INT UNSIGNED NOT NULL COMMENT 'world mod_feats_feat.feat_id',
  PRIMARY KEY (`guid`, `spec`, `tier`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COMMENT='mod-feats: picked feats (one per row and spec)';

CREATE TABLE IF NOT EXISTS `mod_feats_character_replaced` (
  `guid` INT UNSIGNED NOT NULL COMMENT 'characters.guid',
  `spec` TINYINT UNSIGNED NOT NULL COMMENT 'talent spec (0 primary, 1 secondary)',
  `spell_id` INT UNSIGNED NOT NULL COMMENT 'base spell rank removed while a feat replaces it',
  PRIMARY KEY (`guid`, `spec`, `spell_id`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COMMENT='mod-feats: base spells to give back when the feat goes';
