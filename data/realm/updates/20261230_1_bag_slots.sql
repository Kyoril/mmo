-- Additional bag slots of characters, and realm bags, which belong to all characters of an account.

-- What is in the additional bag slots (87 to 90) and in the bags there. Not in `character_items`, because a server build that does not know
-- these slots deletes and rewrites all rows of a character there.
CREATE TABLE IF NOT EXISTS `character_extra_bag_items` (
  `owner` bigint unsigned NOT NULL COMMENT 'GUID of the character who owns this item.',
  `entry` int unsigned NOT NULL COMMENT 'Entry of the item template.',
  `slot` smallint unsigned NOT NULL COMMENT 'Slot of this item.',
  `creator` bigint unsigned DEFAULT NULL COMMENT 'GUID of the creator of this item (NULL if unknown)',
  `count` smallint unsigned NOT NULL DEFAULT '1' COMMENT 'Number of items',
  `durability` smallint unsigned NOT NULL DEFAULT '0' COMMENT 'Item''s durability (if this item has any durability).',
  `flags` int unsigned NOT NULL DEFAULT '0',
  PRIMARY KEY (`owner`,`slot`),
  KEY `owner_field` (`owner`),
  KEY `creator_field` (`creator`),
  CONSTRAINT `character_extra_bag_items_ibfk_1` FOREIGN KEY (`owner`) REFERENCES `characters` (`id`) ON DELETE CASCADE ON UPDATE CASCADE,
  CONSTRAINT `character_extra_bag_items_ibfk_2` FOREIGN KEY (`creator`) REFERENCES `characters` (`id`) ON DELETE SET NULL ON UPDATE CASCADE
) ENGINE=InnoDB DEFAULT CHARSET=latin1 COLLATE=latin1_german1_ci;

-- The realm bags of an account. Only the character that holds them may write them.
CREATE TABLE IF NOT EXISTS `account_bags` (
  `account_id` bigint unsigned NOT NULL,
  `slots` tinyint unsigned NOT NULL DEFAULT '0' COMMENT 'Unlocked realm bag slots.',
  `holder` bigint unsigned NOT NULL DEFAULT '0' COMMENT 'GUID of the character that has the realm bags, 0 if none.',
  PRIMARY KEY (`account_id`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;

-- What is in the realm bag slots (91 to 94) and in the bags there.
CREATE TABLE IF NOT EXISTS `account_bag_items` (
  `account_id` bigint unsigned NOT NULL COMMENT 'Account whose characters own this item.',
  `entry` int unsigned NOT NULL COMMENT 'Entry of the item template.',
  `slot` smallint unsigned NOT NULL COMMENT 'Slot of this item.',
  `creator` bigint unsigned DEFAULT NULL COMMENT 'GUID of the creator of this item (NULL if unknown)',
  `count` smallint unsigned NOT NULL DEFAULT '1' COMMENT 'Number of items',
  `durability` smallint unsigned NOT NULL DEFAULT '0' COMMENT 'Item''s durability (if this item has any durability).',
  `flags` int unsigned NOT NULL DEFAULT '0',
  PRIMARY KEY (`account_id`,`slot`),
  KEY `creator_field` (`creator`),
  CONSTRAINT `account_bag_items_ibfk_1` FOREIGN KEY (`creator`) REFERENCES `characters` (`id`) ON DELETE SET NULL ON UPDATE CASCADE
) ENGINE=InnoDB DEFAULT CHARSET=latin1 COLLATE=latin1_german1_ci;

-- Last, because it is the only statement that cannot run twice if the server stops in between.
ALTER TABLE `characters` ADD COLUMN `extra_bag_slots` tinyint unsigned NOT NULL DEFAULT 0;
