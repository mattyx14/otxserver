-- MyAAC compatibility additions for an existing OTX schema.
-- These columns are already included in schemas/mysql.sql for new databases.
-- For an existing database, run this before installing MyAAC's own schema.sql.
-- The OTX tables and authentication columns remain unchanged.
-- Requires MariaDB 10.3+ or MySQL 8.0+.
-- MySQL does not support ADD COLUMN IF NOT EXISTS, so each addition is guarded
-- through INFORMATION_SCHEMA and can safely be run more than once.

SET @db = DATABASE();

SET @sql = IF((SELECT COUNT(*) FROM INFORMATION_SCHEMA.COLUMNS
	WHERE TABLE_SCHEMA = @db AND TABLE_NAME = 'accounts' AND COLUMN_NAME = 'coins') = 0,
	'ALTER TABLE `accounts` ADD COLUMN `coins` INT UNSIGNED NOT NULL DEFAULT 0 AFTER `email`',
	'SELECT 1');
PREPARE stmt FROM @sql; EXECUTE stmt; DEALLOCATE PREPARE stmt;

SET @sql = IF((SELECT COUNT(*) FROM INFORMATION_SCHEMA.COLUMNS
	WHERE TABLE_SCHEMA = @db AND TABLE_NAME = 'players' AND COLUMN_NAME = 'castDescription') = 0,
	'ALTER TABLE `players` ADD COLUMN `castDescription` VARCHAR(255) NOT NULL DEFAULT '''' AFTER `description`',
	'SELECT 1');
PREPARE stmt FROM @sql; EXECUTE stmt; DEALLOCATE PREPARE stmt;

SET @sql = IF((SELECT COUNT(*) FROM INFORMATION_SCHEMA.COLUMNS
	WHERE TABLE_SCHEMA = @db AND TABLE_NAME = 'accounts' AND COLUMN_NAME = 'coins_transferable') = 0,
	'ALTER TABLE `accounts` ADD COLUMN `coins_transferable` INT UNSIGNED NOT NULL DEFAULT 0 AFTER `coins`',
	'SELECT 1');
PREPARE stmt FROM @sql; EXECUTE stmt; DEALLOCATE PREPARE stmt;

SET @sql = IF((SELECT COUNT(*) FROM INFORMATION_SCHEMA.COLUMNS
	WHERE TABLE_SCHEMA = @db AND TABLE_NAME = 'players' AND COLUMN_NAME = 'world_id') = 0,
	'ALTER TABLE `players` ADD COLUMN `world_id` TINYINT UNSIGNED NOT NULL DEFAULT 0 AFTER `id`',
	'SELECT 1');
PREPARE stmt FROM @sql; EXECUTE stmt; DEALLOCATE PREPARE stmt;

SET @sql = IF((SELECT COUNT(*) FROM INFORMATION_SCHEMA.COLUMNS
	WHERE TABLE_SCHEMA = @db AND TABLE_NAME = 'players' AND COLUMN_NAME = 'onlinetime') = 0,
	'ALTER TABLE `players` ADD COLUMN `onlinetime` INT UNSIGNED NOT NULL DEFAULT 0 AFTER `online`',
	'SELECT 1');
PREPARE stmt FROM @sql; EXECUTE stmt; DEALLOCATE PREPARE stmt;

SET @sql = IF((SELECT COUNT(*) FROM INFORMATION_SCHEMA.COLUMNS
	WHERE TABLE_SCHEMA = @db AND TABLE_NAME = 'players' AND COLUMN_NAME = 'deletion') = 0,
	'ALTER TABLE `players` ADD COLUMN `deletion` BIGINT UNSIGNED NOT NULL DEFAULT 0 AFTER `deleted`',
	'SELECT 1');
PREPARE stmt FROM @sql; EXECUTE stmt; DEALLOCATE PREPARE stmt;
