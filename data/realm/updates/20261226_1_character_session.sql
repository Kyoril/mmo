-- Rises with every use of a character. What is written for playing carries the number, and an older one changes nothing.
ALTER TABLE `characters` ADD COLUMN `session_number` BIGINT UNSIGNED NOT NULL DEFAULT 0;
