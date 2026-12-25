-- The worker processes that may log in at the hub of a distributed realm. Empty in a realm that is one process.
CREATE TABLE IF NOT EXISTS `worker` (
	`id` BIGINT UNSIGNED NOT NULL AUTO_INCREMENT,
	`name` VARCHAR(64) COLLATE latin1_german1_ci NOT NULL,
	`s` LONGTEXT COLLATE latin1_german1_ci NOT NULL,
	`v` LONGTEXT COLLATE latin1_german1_ci NOT NULL,
	PRIMARY KEY (`id`),
	UNIQUE KEY `name` (`name`)
) ENGINE=InnoDB DEFAULT CHARSET=latin1 COLLATE=latin1_german1_ci;
