-- The character list of an account and the check whether a name is taken read the whole table without
-- these. Both are requests a client can send at any time.
ALTER TABLE `characters`
	ADD INDEX `idx_characters_account_id` (`account_id`),
	ADD INDEX `idx_characters_deleted_name` (`deleted_name`);
