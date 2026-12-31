/*
SQLyog Community v13.1.7 (64 bit)
MySQL - 8.0.22 : Database - mmo_realm
*********************************************************************
*/

/*!40101 SET NAMES utf8 */;

/*!40101 SET SQL_MODE=''*/;

/*!40014 SET @OLD_UNIQUE_CHECKS=@@UNIQUE_CHECKS, UNIQUE_CHECKS=0 */;
/*!40014 SET @OLD_FOREIGN_KEY_CHECKS=@@FOREIGN_KEY_CHECKS, FOREIGN_KEY_CHECKS=0 */;
/*!40101 SET @OLD_SQL_MODE=@@SQL_MODE, SQL_MODE='NO_AUTO_VALUE_ON_ZERO' */;
/*!40111 SET @OLD_SQL_NOTES=@@SQL_NOTES, SQL_NOTES=0 */;
/*Table structure for table `characters` */

DROP TABLE IF EXISTS `characters`;

CREATE TABLE `characters` (
  `id` bigint unsigned NOT NULL AUTO_INCREMENT,
  `account_id` bigint unsigned DEFAULT NULL,
  `flags` int unsigned DEFAULT '0',
  `name` varchar(16) CHARACTER SET latin1 COLLATE latin1_german1_ci NOT NULL,
  `gender` tinyint unsigned NOT NULL DEFAULT '0',
  `race` int DEFAULT NULL,
  `class` int DEFAULT NULL,
  `level` tinyint unsigned NOT NULL DEFAULT '1',
  `map` int unsigned NOT NULL,
  `zone` int DEFAULT NULL,
  `x` float NOT NULL,
  `y` float NOT NULL,
  `z` float NOT NULL,
  `o` float NOT NULL DEFAULT '0',
  `hp` int NOT NULL DEFAULT '20',
  `deleted_at` datetime DEFAULT NULL,
  `deleted_account` bigint unsigned DEFAULT NULL,
  `instance` varchar(64) COLLATE latin1_german1_ci DEFAULT NULL,
  `xp` int unsigned DEFAULT '0',
  `mana` int unsigned DEFAULT '0',
  `rage` smallint unsigned DEFAULT '0',
  `energy` smallint unsigned DEFAULT '100',
  `session_number` bigint unsigned NOT NULL DEFAULT '0',
  `session_node` bigint unsigned NOT NULL DEFAULT '0',
  `session_played` bigint unsigned NOT NULL DEFAULT '0',
  `extra_bag_slots` tinyint unsigned NOT NULL DEFAULT '0',
  PRIMARY KEY (`id`),
  UNIQUE KEY `UNIQUE_NAME` (`name`)
) ENGINE=InnoDB DEFAULT CHARSET=latin1 COLLATE=latin1_german1_ci;

DROP TABLE IF EXISTS `character_chat`;

CREATE TABLE `character_chat` (
  `id` bigint unsigned NOT NULL AUTO_INCREMENT,
  `character` bigint unsigned NOT NULL,
  `type` smallint NOT NULL,
  `message` varchar(255) NOT NULL,
  `timestamp` datetime NOT NULL DEFAULT CURRENT_TIMESTAMP,
  `to_character` bigint unsigned DEFAULT NULL COMMENT 'Only used for whisper messages, NULL otherwise.',
  PRIMARY KEY (`id`),
  KEY `fk_character_id_idx` (`character`),
  CONSTRAINT `fk_character_id` FOREIGN KEY (`character`) REFERENCES `characters` (`id`) ON DELETE CASCADE
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_0900_ai_ci;

DROP TABLE IF EXISTS `character_spells`;

CREATE TABLE `character_spells` (
  `character` bigint unsigned NOT NULL,
  `spell` int NOT NULL,
  UNIQUE KEY `idx_char_spell` (`character`,`spell`),
  KEY `idx_char` (`character`),
  CONSTRAINT `fk_spell_character_id` FOREIGN KEY (`character`) REFERENCES `characters` (`id`) ON DELETE CASCADE
) ENGINE=InnoDB DEFAULT CHARSET=latin1 COLLATE=latin1_german1_ci;

/*Table structure for table `character_pets` */

DROP TABLE IF EXISTS `character_pets`;

CREATE TABLE `character_pets` (
  `id` bigint unsigned NOT NULL AUTO_INCREMENT,
  `character_id` bigint unsigned NOT NULL,
  `class_id` int unsigned NOT NULL,
  `pet_entry` int unsigned NOT NULL,
  `unit_entry` int unsigned NOT NULL DEFAULT '0',
  `name` varchar(32) NOT NULL,
  `level` int unsigned NOT NULL DEFAULT '1',
  `xp` int unsigned NOT NULL DEFAULT '0',
  `health` int unsigned NOT NULL DEFAULT '0',
  `power` int unsigned NOT NULL DEFAULT '0',
  `is_dead` tinyint(1) NOT NULL DEFAULT '0',
  `was_summoned` tinyint(1) NOT NULL DEFAULT '0',
  `created_at` timestamp NOT NULL DEFAULT CURRENT_TIMESTAMP,
  PRIMARY KEY (`id`),
  KEY `character_id` (`character_id`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;

/*Table structure for table `character_pet_spells` */

DROP TABLE IF EXISTS `character_pet_spells`;

CREATE TABLE `character_pet_spells` (
  `pet_id` bigint unsigned NOT NULL,
  `spell_id` int unsigned NOT NULL,
  PRIMARY KEY (`pet_id`,`spell_id`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;

/*Table structure for tables `account_tutorial` and `account_tutorial_lessons` */

DROP TABLE IF EXISTS `account_tutorial`;

CREATE TABLE `account_tutorial` (
  `account_id` bigint unsigned NOT NULL,
  `enabled` tinyint(1) NOT NULL DEFAULT '1',
  PRIMARY KEY (`account_id`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;

DROP TABLE IF EXISTS `account_tutorial_lessons`;

CREATE TABLE `account_tutorial_lessons` (
  `account_id` bigint unsigned NOT NULL,
  `lesson_id` smallint unsigned NOT NULL,
  PRIMARY KEY (`account_id`,`lesson_id`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;

/*Table structure for tables `character_extra_bag_items`, `account_bags` and `account_bag_items` */

DROP TABLE IF EXISTS `character_extra_bag_items`;

CREATE TABLE `character_extra_bag_items` (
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

DROP TABLE IF EXISTS `account_bags`;

CREATE TABLE `account_bags` (
  `account_id` bigint unsigned NOT NULL,
  `slots` tinyint unsigned NOT NULL DEFAULT '0' COMMENT 'Unlocked realm bag slots.',
  `holder` bigint unsigned NOT NULL DEFAULT '0' COMMENT 'GUID of the character that has the realm bags, 0 if none.',
  `loot_to_realm_bags` tinyint unsigned NOT NULL DEFAULT '0' COMMENT 'Whether looted items go into the realm bags first.',
  PRIMARY KEY (`account_id`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;

DROP TABLE IF EXISTS `account_bag_items`;

CREATE TABLE `account_bag_items` (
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

/*Table structure for table `world` */

DROP TABLE IF EXISTS `world`;

CREATE TABLE `world` (
  `id` bigint unsigned NOT NULL AUTO_INCREMENT,
  `name` varchar(64) COLLATE latin1_german1_ci NOT NULL,
  `s` longtext COLLATE latin1_german1_ci NOT NULL,
  `v` longtext COLLATE latin1_german1_ci NOT NULL,
  `k` longtext COLLATE latin1_german1_ci,
  `last_login` datetime DEFAULT NULL,
  `last_ip` varchar(39) COLLATE latin1_german1_ci DEFAULT NULL,
  `last_build` varchar(32) COLLATE latin1_german1_ci DEFAULT NULL,
  PRIMARY KEY (`id`)
) ENGINE=InnoDB DEFAULT CHARSET=latin1 COLLATE=latin1_german1_ci;

/*Table structure for table `worker` */

DROP TABLE IF EXISTS `worker`;

CREATE TABLE `worker` (
  `id` bigint unsigned NOT NULL AUTO_INCREMENT,
  `name` varchar(64) COLLATE latin1_german1_ci NOT NULL,
  `s` longtext COLLATE latin1_german1_ci NOT NULL,
  `v` longtext COLLATE latin1_german1_ci NOT NULL,
  PRIMARY KEY (`id`),
  UNIQUE KEY `name` (`name`)
) ENGINE=InnoDB DEFAULT CHARSET=latin1 COLLATE=latin1_german1_ci;

/*Table structure for table `account_deletion_progress` */

DROP TABLE IF EXISTS `account_deletion_progress`;

CREATE TABLE `account_deletion_progress` (
  `id` tinyint unsigned NOT NULL,
  `deletion_id` bigint unsigned NOT NULL,
  `token` bigint unsigned NOT NULL,
  PRIMARY KEY (`id`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;

DROP TABLE IF EXISTS `mail_drafts`;

CREATE TABLE `mail_drafts` (
  `sender` bigint unsigned NOT NULL,
  `draft` bigint unsigned NOT NULL,
  `created_at` bigint unsigned NOT NULL,
  PRIMARY KEY (`sender`, `draft`),
  KEY `idx_mail_drafts_created_at` (`created_at`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;

DROP TABLE IF EXISTS `hub_state`;

CREATE TABLE `hub_state` (
  `id` tinyint unsigned NOT NULL,
  `starts` bigint unsigned NOT NULL,
  `next_worker` bigint unsigned NOT NULL,
  `next_node` bigint unsigned NOT NULL,
  `shutdown_at` bigint unsigned NOT NULL DEFAULT 0,
  `time_offset` bigint unsigned NOT NULL DEFAULT 0,
  `is_time_changed` tinyint unsigned NOT NULL DEFAULT 0,
  PRIMARY KEY (`id`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;

DROP TABLE IF EXISTS `hub_member`;

CREATE TABLE `hub_member` (
  `kind` tinyint unsigned NOT NULL,
  `number` bigint unsigned NOT NULL,
  `name` varchar(64) NOT NULL,
  PRIMARY KEY (`kind`, `number`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;

DROP TABLE IF EXISTS `subsystem_switch`;

CREATE TABLE `subsystem_switch` (
  `subsystem` tinyint unsigned NOT NULL,
  `is_enabled` tinyint unsigned NOT NULL,
  PRIMARY KEY (`subsystem`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;

DROP TABLE IF EXISTS `dungeon_binding`;

CREATE TABLE `dungeon_binding` (
  `owner_kind` tinyint unsigned NOT NULL,
  `owner` bigint unsigned NOT NULL,
  `map` int unsigned NOT NULL,
  `instance` char(36) NOT NULL,
  PRIMARY KEY (`owner_kind`, `owner`, `map`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;

DROP TABLE IF EXISTS `dungeon_entrance`;

CREATE TABLE `dungeon_entrance` (
  `character_id` bigint unsigned NOT NULL,
  `map` int unsigned NOT NULL,
  `x` float NOT NULL,
  `y` float NOT NULL,
  `z` float NOT NULL,
  `facing` float NOT NULL,
  `instance` char(36) NOT NULL,
  PRIMARY KEY (`character_id`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;

DROP TABLE IF EXISTS `history`;

CREATE TABLE `history` (
  `id` varchar(32) COLLATE latin1_german1_ci NOT NULL,
  PRIMARY KEY (`id`)
) ENGINE=InnoDB DEFAULT CHARSET=latin1 COLLATE=latin1_german1_ci;

/* Updates whose changes are already part of this schema */

INSERT INTO `history` (`id`) VALUES ('20261101_1_character_pets');
INSERT INTO `history` (`id`) VALUES ('20261209_1_reset_warrior_talents');
INSERT INTO `history` (`id`) VALUES ('20261222_1_account_tutorial');
INSERT INTO `history` (`id`) VALUES ('20261225_1_worker');
INSERT INTO `history` (`id`) VALUES ('20261225_2_account_deletion');
INSERT INTO `history` (`id`) VALUES ('20261226_1_character_session');
INSERT INTO `history` (`id`) VALUES ('20261227_1_mail_drafts');
INSERT INTO `history` (`id`) VALUES ('20261228_1_hub_returns');
INSERT INTO `history` (`id`) VALUES ('20261230_1_bag_slots');
INSERT INTO `history` (`id`) VALUES ('20261231_1_realm_bag_loot');

/*!40101 SET SQL_MODE=@OLD_SQL_MODE */;
/*!40014 SET FOREIGN_KEY_CHECKS=@OLD_FOREIGN_KEY_CHECKS */;
/*!40014 SET UNIQUE_CHECKS=@OLD_UNIQUE_CHECKS */;
/*!40111 SET SQL_NOTES=@OLD_SQL_NOTES */;
