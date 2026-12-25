-- Adds the account points column used by !tradeoff to an existing OTX database.
-- The clean-install schema already includes this column.
-- Back up the database and stop the server before running this script.
SET @db = DATABASE();
SET @sql = IF((SELECT COUNT(*) FROM INFORMATION_SCHEMA.COLUMNS
	WHERE TABLE_SCHEMA = @db AND TABLE_NAME = 'accounts' AND COLUMN_NAME = 'premium_points') = 0,
	'ALTER TABLE `accounts` ADD COLUMN `premium_points` INT NOT NULL DEFAULT 0',
	'SELECT 1');
PREPARE stmt FROM @sql; EXECUTE stmt; DEALLOCATE PREPARE stmt;