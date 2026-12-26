-- What a hub that starts again needs to take over the running realm, because no worker and no world node can report it.

-- One row. Numbers are never given out twice, so that nothing of an earlier hub is taken for something new.
CREATE TABLE IF NOT EXISTS `hub_state` (
  `id` tinyint unsigned NOT NULL,
  `starts` bigint unsigned NOT NULL,
  `next_worker` bigint unsigned NOT NULL,
  `next_node` bigint unsigned NOT NULL,
  `shutdown_at` bigint unsigned NOT NULL DEFAULT 0,
  `time_offset` bigint unsigned NOT NULL DEFAULT 0,
  `is_time_changed` tinyint unsigned NOT NULL DEFAULT 0,
  PRIMARY KEY (`id`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;

-- The workers and world nodes that are logged in.
CREATE TABLE IF NOT EXISTS `hub_member` (
  `kind` tinyint unsigned NOT NULL,
  `number` bigint unsigned NOT NULL,
  `name` varchar(64) NOT NULL,
  PRIMARY KEY (`kind`, `number`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;

CREATE TABLE IF NOT EXISTS `subsystem_switch` (
  `subsystem` tinyint unsigned NOT NULL,
  `is_enabled` tinyint unsigned NOT NULL,
  PRIMARY KEY (`subsystem`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;

-- Owners are characters (0) and groups (1).
CREATE TABLE IF NOT EXISTS `dungeon_binding` (
  `owner_kind` tinyint unsigned NOT NULL,
  `owner` bigint unsigned NOT NULL,
  `map` int unsigned NOT NULL,
  `instance` char(36) NOT NULL,
  PRIMARY KEY (`owner_kind`, `owner`, `map`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;

-- Where a character went into its last dungeon.
CREATE TABLE IF NOT EXISTS `dungeon_entrance` (
  `character_id` bigint unsigned NOT NULL,
  `map` int unsigned NOT NULL,
  `x` float NOT NULL,
  `y` float NOT NULL,
  `z` float NOT NULL,
  `facing` float NOT NULL,
  `instance` char(36) NOT NULL,
  PRIMARY KEY (`character_id`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;

-- The world node that has the character, 0 if none.
ALTER TABLE `characters` ADD COLUMN `session_node` bigint unsigned NOT NULL DEFAULT 0;

-- The session number somebody got the character with last. The number itself also rises when something left is written.
ALTER TABLE `characters` ADD COLUMN `session_played` bigint unsigned NOT NULL DEFAULT 0;
