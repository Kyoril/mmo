-- Accounts that were deleted for good, in the order of their deletion. Every realm works through this list and deletes the
-- characters of these accounts, also a realm that was offline. `token` is random per entry: a realm notices by it that the
-- list is not the one it worked through, as after restoring an older database.
CREATE TABLE IF NOT EXISTS `account_deletion` (
	`id` BIGINT UNSIGNED NOT NULL AUTO_INCREMENT,
	`account_id` BIGINT UNSIGNED NOT NULL,
	`token` BIGINT UNSIGNED NOT NULL,
	`deleted_at` DATETIME NOT NULL DEFAULT CURRENT_TIMESTAMP,
	PRIMARY KEY (`id`)
) ENGINE=InnoDB DEFAULT CHARSET=latin1 COLLATE=latin1_german1_ci;

-- Its one row is locked while an account is deleted, so that entries become visible in the order of their ids.
CREATE TABLE IF NOT EXISTS `account_deletion_lock` (
	`id` TINYINT UNSIGNED NOT NULL,
	`deletions` BIGINT UNSIGNED NOT NULL DEFAULT 0,
	PRIMARY KEY (`id`)
) ENGINE=InnoDB DEFAULT CHARSET=latin1 COLLATE=latin1_german1_ci;

INSERT IGNORE INTO `account_deletion_lock` (`id`) VALUES (1);
