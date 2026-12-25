-- The last entry of the login server's list of deleted accounts that this realm has finished (one row, or none).
CREATE TABLE IF NOT EXISTS `account_deletion_progress` (
  `id` tinyint unsigned NOT NULL,
  `deletion_id` bigint unsigned NOT NULL,
  `token` bigint unsigned NOT NULL,
  PRIMARY KEY (`id`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;
