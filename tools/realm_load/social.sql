-- Groups, guilds and friends for the characters of tools/realm_load/run.ps1 -PlayedWorkers, which puts in the names and numbers.
--
-- Client n (from 0) has the character {template} + n. The groups are those realm_load plays: neighbours, who are on different workers.

SET SESSION cte_max_recursion_depth = 10000000;

CREATE TEMPORARY TABLE `{realm}`.`numbers` (`n` INT UNSIGNED PRIMARY KEY)
WITH RECURSIVE numbers AS (SELECT 0 AS n UNION ALL SELECT n + 1 FROM numbers WHERE n + 1 < {clients})
SELECT n FROM numbers;

-- Groups of {groupSize}. The realm goes on after the highest number.
INSERT INTO `{realm}`.`group` (`id`, `leader`, `loot_method`)
SELECT n DIV {groupSize} + 1, {template} + n, 3 FROM `{realm}`.`numbers` WHERE n < {grouped} AND n MOD {groupSize} = 0;

INSERT INTO `{realm}`.`group_members` (`group`, `guid`)
SELECT n DIV {groupSize} + 1, {template} + n FROM `{realm}`.`numbers` WHERE n < {grouped};

-- Guilds of {guildSize}. Every other block of players has one, so that players with and without a group are in guilds.
INSERT INTO `{realm}`.`guilds` (`id`, `name`, `leader`)
SELECT n DIV {guildSize} + 1, CONCAT('Load Guild ', n DIV {guildSize} + 1), {template} + n FROM `{realm}`.`numbers`
WHERE n MOD {guildSize} = 0 AND n DIV {guildSize} * {guildPercent} MOD 100 < {guildPercent};

-- The ranks of GetDefaultGuildRanks.
INSERT INTO `{realm}`.`guild_ranks` (`guild_id`, `id`, `name`, `permissions`)
SELECT g.`id`, r.`id`, r.`name`, r.`permissions` FROM `{realm}`.`guilds` g
CROSS JOIN (SELECT 0 AS `id`, 'Guild Master' AS `name`, {allPermissions} AS `permissions` UNION ALL SELECT 1, 'Officer', {allPermissions}
	UNION ALL SELECT 2, 'Veteran', 3 UNION ALL SELECT 3, 'Member', 3 UNION ALL SELECT 4, 'Initiate', 3) r;

INSERT INTO `{realm}`.`guild_members` (`guild_id`, `guid`, `rank`)
SELECT g.`id`, {template} + n, IF(n MOD {guildSize} = 0, 0, 3) FROM `{realm}`.`numbers` JOIN `{realm}`.`guilds` g ON g.`id` = n DIV {guildSize} + 1;

-- Friends are mutual and spread over the whole realm: each step gives one friend before and one behind the player.
INSERT IGNORE INTO `{realm}`.`friend_list` (`character_id`, `friend_id`)
SELECT {template} + n, {template} + (n + {clients} + s.`step` * d.`direction`) MOD {clients}
FROM `{realm}`.`numbers`
CROSS JOIN (SELECT 1 AS `number`, 7 AS `step` UNION ALL SELECT 2, 41 UNION ALL SELECT 3, 113 UNION ALL SELECT 4, 271 UNION ALL SELECT 5, 449) s
CROSS JOIN (SELECT 1 AS `direction` UNION ALL SELECT -1) d
WHERE s.`number` <= {friends} DIV 2 AND s.`step` < {clients};

DROP TEMPORARY TABLE `{realm}`.`numbers`;
