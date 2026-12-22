-- Tutorial progress per account: whether hints are shown and which lessons are completed. An account
-- without a row has the tutorial on and nothing completed.
CREATE TABLE IF NOT EXISTS `account_tutorial` (
	`account_id` BIGINT UNSIGNED NOT NULL,
	`enabled` TINYINT(1) NOT NULL DEFAULT 1,
	PRIMARY KEY (`account_id`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;

CREATE TABLE IF NOT EXISTS `account_tutorial_lessons` (
	`account_id` BIGINT UNSIGNED NOT NULL,
	`lesson_id` SMALLINT UNSIGNED NOT NULL,
	PRIMARY KEY (`account_id`, `lesson_id`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;

-- Accounts that already have a character of level 5 or higher know the game. They can switch the
-- tutorial on in the options.
INSERT IGNORE INTO `account_tutorial` (`account_id`, `enabled`)
SELECT DISTINCT `account_id`, 0 FROM `characters` WHERE `account_id` IS NOT NULL AND `level` >= 5;
