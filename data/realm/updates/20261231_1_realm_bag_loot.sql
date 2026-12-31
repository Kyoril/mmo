-- Whether looted items go into the realm bags of the account first. Off until a player switches it on.

-- MySQL has no ADD COLUMN IF NOT EXISTS (only MariaDB has), so the statement is chosen here, and the file can run again. DO 0 does nothing.
SET @realm_bag_loot_sql = IF(
  EXISTS (SELECT 1 FROM `information_schema`.`COLUMNS` WHERE `TABLE_SCHEMA` = DATABASE() AND `TABLE_NAME` = 'account_bags' AND `COLUMN_NAME` = 'loot_to_realm_bags'),
  'DO 0',
  'ALTER TABLE `account_bags` ADD COLUMN `loot_to_realm_bags` tinyint unsigned NOT NULL DEFAULT 0');
PREPARE realm_bag_loot_stmt FROM @realm_bag_loot_sql;
EXECUTE realm_bag_loot_stmt;
DEALLOCATE PREPARE realm_bag_loot_stmt;
