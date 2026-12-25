-- MySQL schema for The OTX Server (clean install)
-- Complete clean-install baseline. Historical upgrade migrations are not
-- required for this schema, so new databases start at version 0.
-- This file drops existing OTX tables and must only be imported into a new database.
-- The MyAAC compatibility columns are included in accounts and players below.
-- Existing databases can use myaac_otx_compatibility.sql instead of this file.

-- CLEANUP
DROP TRIGGER IF EXISTS `oncreate_players`;
DROP TRIGGER IF EXISTS `oncreate_guilds`;
DROP TRIGGER IF EXISTS `ondelete_players`;
DROP TRIGGER IF EXISTS `ondelete_guilds`;
DROP TRIGGER IF EXISTS `ondelete_accounts`;

DROP TABLE IF EXISTS `bank_logs`;
DROP TABLE IF EXISTS `bans`;
DROP TABLE IF EXISTS `environment_killers`;
DROP TABLE IF EXISTS `global_storage`;
DROP TABLE IF EXISTS `guild_invites`;
DROP TABLE IF EXISTS `guild_kills`;
DROP TABLE IF EXISTS `guild_ranks`;
DROP TABLE IF EXISTS `guild_wars`;
DROP TABLE IF EXISTS `guilds`;
DROP TABLE IF EXISTS `house_sale_offers`;
DROP TABLE IF EXISTS `house_purchase_reservations`;
DROP TABLE IF EXISTS `house_auctions`;
DROP TABLE IF EXISTS `house_lists`;
DROP TABLE IF EXISTS `houses`;
DROP TABLE IF EXISTS `login_history`;
DROP TABLE IF EXISTS `market_history`;
DROP TABLE IF EXISTS `market_offers`;
DROP TABLE IF EXISTS `monster_boost`;
DROP TABLE IF EXISTS `player_autoloot`;
DROP TABLE IF EXISTS `player_deaths`;
DROP TABLE IF EXISTS `player_depotitems`;
DROP TABLE IF EXISTS `player_items`;
DROP TABLE IF EXISTS `player_killers`;
DROP TABLE IF EXISTS `player_namelocks`;
DROP TABLE IF EXISTS `player_skills`;
DROP TABLE IF EXISTS `player_spells`;
DROP TABLE IF EXISTS `player_statements`;
DROP TABLE IF EXISTS `player_storage`;
DROP TABLE IF EXISTS `player_viplist`;
DROP TABLE IF EXISTS `player_xlog_sessions`;
DROP TABLE IF EXISTS `players`;
DROP TABLE IF EXISTS `server_config`;
DROP TABLE IF EXISTS `server_motd`;
DROP TABLE IF EXISTS `server_record`;
DROP TABLE IF EXISTS `server_reports`;
DROP TABLE IF EXISTS `tile_items`;
DROP TABLE IF EXISTS `tiles`;
DROP TABLE IF EXISTS `trade_off_container_items`;
DROP TABLE IF EXISTS `trade_off_offers`;
DROP TABLE IF EXISTS `accounts`;

-- We remove binary tables that are no longer in use
DROP TABLE IF EXISTS `house_data`;
DROP TABLE IF EXISTS `tile_store`;

-- ACCOUNTS
CREATE TABLE `accounts` (
	`id` INT NOT NULL AUTO_INCREMENT,
	`name` VARCHAR(32) NOT NULL DEFAULT '',
	`password` VARCHAR(255) NOT NULL,
	`salt` VARCHAR(40) NOT NULL DEFAULT '',
	`premdays` INT NOT NULL DEFAULT 0,
	`lastday` INT UNSIGNED NOT NULL DEFAULT 0,
	`email` VARCHAR(255) NOT NULL DEFAULT '',
	`coins` INT UNSIGNED NOT NULL DEFAULT 0,
	`coins_transferable` INT UNSIGNED NOT NULL DEFAULT 0,
	`premium_points` INT NOT NULL DEFAULT 0,
	`key` VARCHAR(32) NOT NULL DEFAULT '0',
	`blocked` TINYINT(1) NOT NULL DEFAULT 0,
	`warnings` INT NOT NULL DEFAULT 0,
	`group_id` INT NOT NULL DEFAULT 1,
	PRIMARY KEY (`id`),
	UNIQUE KEY (`name`)
) ENGINE=InnoDB;

-- Account 1 is for the Account Manager; account name 10 is reserved for Cast.
-- The Cast list does not require a separate sample character.
INSERT INTO `accounts`
(`id`,`name`,`password`,`salt`,`premdays`,`lastday`,`email`,`coins`,`coins_transferable`,`key`,`blocked`,`warnings`,`group_id`)
VALUES
	(1,'1','356a192b7913b04c54574d18c28d46e6395428ab','',65535,0,'',0,0,'0',0,0,1),
	(10,'10','10','',65535,0,'',0,0,'0',0,0,1);

-- PLAYERS
CREATE TABLE `players` (
	`id` INT NOT NULL AUTO_INCREMENT,
	`name` VARCHAR(255) NOT NULL,
	`world_id` TINYINT(4) UNSIGNED NOT NULL DEFAULT 0,
	`group_id` INT NOT NULL DEFAULT 1,
	`account_id` INT NOT NULL DEFAULT 0,
	`level` INT NOT NULL DEFAULT 1,
	`vocation` INT NOT NULL DEFAULT 0,
	`health` INT NOT NULL DEFAULT 150,
	`healthmax` INT NOT NULL DEFAULT 150,
	`experience` BIGINT UNSIGNED NOT NULL DEFAULT 0,
	`lookbody` INT NOT NULL DEFAULT 0,
	`lookfeet` INT NOT NULL DEFAULT 0,
	`lookhead` INT NOT NULL DEFAULT 0,
	`looklegs` INT NOT NULL DEFAULT 0,
	`looktype` INT NOT NULL DEFAULT 136,
	`lookaddons` INT NOT NULL DEFAULT 0,
	`lookmount` INT NOT NULL DEFAULT 0,
	`maglevel` INT NOT NULL DEFAULT 0,
	`mana` INT NOT NULL DEFAULT 0,
	`manamax` INT NOT NULL DEFAULT 0,
	`manaspent` BIGINT UNSIGNED NOT NULL DEFAULT 0,
	`soul` INT UNSIGNED NOT NULL DEFAULT 0,
	`town_id` INT NOT NULL DEFAULT 0,
	`posx` INT NOT NULL DEFAULT 0,
	`posy` INT NOT NULL DEFAULT 0,
	`posz` INT NOT NULL DEFAULT 0,
	`conditions` LONGBLOB NOT NULL,
	`cap` INT NOT NULL DEFAULT 0,
	`sex` INT NOT NULL DEFAULT 0,
	`lastlogin` BIGINT UNSIGNED NOT NULL DEFAULT 0,
	`lastip` INT UNSIGNED NOT NULL DEFAULT 0,
	`save` TINYINT(1) NOT NULL DEFAULT 1,
	`skull` TINYINT(1) UNSIGNED NOT NULL DEFAULT 0,
	`skulltime` INT NOT NULL DEFAULT 0,
	`rank_id` INT NOT NULL DEFAULT 0,
	`guildnick` VARCHAR(255) NOT NULL DEFAULT '',
	`lastlogout` BIGINT UNSIGNED NOT NULL DEFAULT 0,
	`blessings` TINYINT(2) NOT NULL DEFAULT 0,
	`pvp_blessing` TINYINT(1) NOT NULL DEFAULT 0,
	`balance` BIGINT UNSIGNED NOT NULL DEFAULT 0,
	`stamina` INT NOT NULL DEFAULT 151200000,
	`direction` INT NOT NULL DEFAULT 2,
	`loss_experience` INT NOT NULL DEFAULT 100,
	`loss_mana` INT NOT NULL DEFAULT 100,
	`loss_skills` INT NOT NULL DEFAULT 100,
	`loss_containers` INT NOT NULL DEFAULT 100,
	`loss_items` INT NOT NULL DEFAULT 100,
	`premend` INT NOT NULL DEFAULT 0,
	`online` TINYINT(1) NOT NULL DEFAULT 0,
	`onlinetime` INT UNSIGNED NOT NULL DEFAULT 0,
	`marriage` INT UNSIGNED NOT NULL DEFAULT 0,
	`promotion` INT NOT NULL DEFAULT 0,
	`deleted` INT NOT NULL DEFAULT 0,
	`deletion` BIGINT UNSIGNED NOT NULL DEFAULT 0,
	`description` VARCHAR(255) NOT NULL DEFAULT '',
	`castDescription` VARCHAR(255) NOT NULL DEFAULT '',
	`broadcasting` TINYINT(4) DEFAULT '0',
	`viewers` INT(1) DEFAULT '0',
	`ip` VARCHAR(17) NOT NULL DEFAULT '0',
	`offlinetraining_time` SMALLINT UNSIGNED NOT NULL DEFAULT 43200,
	`offlinetraining_skill` INT NOT NULL DEFAULT -1,
	`reset` INT NOT NULL DEFAULT 0,
	PRIMARY KEY (`id`),
	UNIQUE KEY (`name`,`deleted`),
	KEY `account_id` (`account_id`),
	KEY `group_id` (`group_id`),
	KEY `online` (`online`),
	KEY `deleted` (`deleted`),
	CONSTRAINT `fk_players_account` FOREIGN KEY (`account_id`) REFERENCES `accounts`(`id`) ON DELETE CASCADE
) ENGINE=InnoDB;

CREATE TABLE `account_viplist` (
	`account_id` INT NOT NULL,
	`world_id` TINYINT(2) UNSIGNED NOT NULL DEFAULT 0,
	`player_id` INT NOT NULL,
	PRIMARY KEY (`account_id`,`world_id`,`player_id`),
	KEY `idx_account_vip_player` (`player_id`),
	FOREIGN KEY (`account_id`) REFERENCES `accounts`(`id`) ON DELETE CASCADE,
	FOREIGN KEY (`player_id`) REFERENCES `players`(`id`) ON DELETE CASCADE
) ENGINE=InnoDB;

CREATE TABLE `player_statements` (
	`id` INT NOT NULL AUTO_INCREMENT,
	`player_id` INT NOT NULL,
	`channel_id` INT NOT NULL DEFAULT 0,
	`text` VARCHAR(255) NOT NULL,
	`date` BIGINT NOT NULL DEFAULT 0,
	PRIMARY KEY (`id`),
	KEY `idx_player_statements_player` (`player_id`),
	KEY `idx_player_statements_channel` (`channel_id`),
	FOREIGN KEY (`player_id`) REFERENCES `players`(`id`) ON DELETE CASCADE
) ENGINE=InnoDB;

-- Initial Account Manager Setup
INSERT INTO `players`
(`id`,`name`,`world_id`,`group_id`,`account_id`,`level`,`vocation`,`health`,`healthmax`,`experience`,`looktype`,`conditions`,`cap`,`sex`,`save`)
VALUES (1,'Account Manager',0,1,1,1,0,150,150,0,110,'',400,0,1);

-- PLAYER RELATED TABLES
CREATE TABLE `player_skills` (
	`player_id` INT NOT NULL,
	`skillid` TINYINT(2) NOT NULL DEFAULT 0,
	`value` INT UNSIGNED NOT NULL DEFAULT 0,
	`count` INT UNSIGNED NOT NULL DEFAULT 0,
	UNIQUE (`player_id`,`skillid`),
	KEY (`player_id`),
	FOREIGN KEY (`player_id`) REFERENCES `players`(`id`) ON DELETE CASCADE
) ENGINE=InnoDB;

CREATE TABLE `player_spells` (
	`player_id` INT NOT NULL,
	`name` VARCHAR(255) NOT NULL,
	UNIQUE (`player_id`,`name`),
	KEY (`player_id`),
	FOREIGN KEY (`player_id`) REFERENCES `players`(`id`) ON DELETE CASCADE
) ENGINE=InnoDB;

CREATE TABLE `player_storage` (
	`player_id` INT NOT NULL,
	`key` VARCHAR(32) NOT NULL DEFAULT '0',
	`value` TEXT NOT NULL,
	UNIQUE (`player_id`,`key`),
	KEY (`player_id`),
	FOREIGN KEY (`player_id`) REFERENCES `players`(`id`) ON DELETE CASCADE
) ENGINE=InnoDB;

CREATE TABLE `player_viplist` (
	`player_id` INT NOT NULL,
	`vip_id` INT NOT NULL,
	UNIQUE (`player_id`,`vip_id`),
	KEY (`player_id`), KEY (`vip_id`),
	FOREIGN KEY (`player_id`) REFERENCES `players`(`id`) ON DELETE CASCADE,
	FOREIGN KEY (`vip_id`) REFERENCES `players`(`id`) ON DELETE CASCADE
) ENGINE=InnoDB;

CREATE TABLE `player_items` (
	`player_id` INT NOT NULL,
	`pid` INT NOT NULL DEFAULT 0,
	`sid` INT NOT NULL DEFAULT 0,
	`itemtype` INT NOT NULL DEFAULT 0,
	`count` INT NOT NULL DEFAULT 0,
	`attributes` LONGBLOB NOT NULL,
	`serial` VARCHAR(255) NOT NULL DEFAULT '',
	UNIQUE (`player_id`,`sid`),
	UNIQUE KEY uniq_player_items_serial (`serial`,`player_id`),
	KEY (`player_id`),
	FOREIGN KEY (`player_id`) REFERENCES `players`(`id`) ON DELETE CASCADE
) ENGINE=InnoDB;

CREATE TABLE `player_depotitems` (
	`player_id` INT NOT NULL,
	`sid` INT NOT NULL,
	`pid` INT NOT NULL DEFAULT 0,
	`itemtype` INT NOT NULL,
	`count` INT NOT NULL DEFAULT 0,
	`attributes` LONGBLOB NOT NULL,
	`serial` VARCHAR(255) NOT NULL DEFAULT '',
	UNIQUE (`player_id`,`sid`),
	UNIQUE KEY uniq_player_depotitems_serial (`serial`,`player_id`),
	KEY (`player_id`),
	FOREIGN KEY (`player_id`) REFERENCES `players`(`id`) ON DELETE CASCADE
) ENGINE=InnoDB;

CREATE TABLE `player_deaths` (
	`id` INT NOT NULL AUTO_INCREMENT,
	`player_id` INT NOT NULL,
	`date` BIGINT UNSIGNED NOT NULL,
	`level` INT UNSIGNED NOT NULL,
	PRIMARY KEY (`id`),
	INDEX (`date`),
	FOREIGN KEY (`player_id`) REFERENCES `players`(`id`) ON DELETE CASCADE
) ENGINE=InnoDB;

CREATE TABLE `killers` (
	`id` INT NOT NULL AUTO_INCREMENT,
	`death_id` INT NOT NULL,
	`final_hit` TINYINT(1) UNSIGNED NOT NULL DEFAULT 0,
	`unjustified` TINYINT(1) UNSIGNED NOT NULL DEFAULT 0,
	`war` BIGINT NOT NULL DEFAULT 0,
	PRIMARY KEY (`id`),
	FOREIGN KEY (`death_id`) REFERENCES `player_deaths`(`id`) ON DELETE CASCADE
) ENGINE=InnoDB;

CREATE TABLE `player_killers` (
	`kill_id` INT NOT NULL,
	`player_id` INT NOT NULL,
	FOREIGN KEY (`kill_id`) REFERENCES `killers`(`id`) ON DELETE CASCADE,
	FOREIGN KEY (`player_id`) REFERENCES `players`(`id`) ON DELETE CASCADE
) ENGINE=InnoDB;

CREATE TABLE `environment_killers` (
	`kill_id` INT NOT NULL,
	`name` VARCHAR(255) NOT NULL,
	FOREIGN KEY (`kill_id`) REFERENCES `killers`(`id`) ON DELETE CASCADE
) ENGINE=InnoDB;

CREATE TABLE `player_namelocks` (
	`player_id` INT NOT NULL,
	`name` VARCHAR(255) NOT NULL,
	`new_name` VARCHAR(255) NOT NULL,
	`date` BIGINT NOT NULL DEFAULT 0,
	KEY (`player_id`),
	FOREIGN KEY (`player_id`) REFERENCES `players`(`id`) ON DELETE CASCADE
) ENGINE=InnoDB;

CREATE TABLE `player_xlog_sessions` (
	`id` BIGINT UNSIGNED NOT NULL AUTO_INCREMENT,
	`player_id` INT UNSIGNED NOT NULL,
	`world_id` INT UNSIGNED NOT NULL,
	PRIMARY KEY (`id`),
	KEY `idx_player_world` (`player_id`, `world_id`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8;

-- HOUSES AND TILES
CREATE TABLE `houses` (
	`id` INT UNSIGNED NOT NULL,
	`world_id` TINYINT(4) UNSIGNED NOT NULL DEFAULT 0,
	`owner` INT NOT NULL,
	`paid` INT UNSIGNED NOT NULL DEFAULT 0,
	`warnings` INT NOT NULL DEFAULT 0,
	`lastwarning` INT UNSIGNED NOT NULL DEFAULT 0,
	`name` VARCHAR(255) NOT NULL,
	`town` INT UNSIGNED NOT NULL DEFAULT 0,
	`size` INT UNSIGNED NOT NULL DEFAULT 0,
	`price` INT UNSIGNED NOT NULL DEFAULT 0,
	`rent` INT UNSIGNED NOT NULL DEFAULT 0,
	`doors` INT UNSIGNED NOT NULL DEFAULT 0,
	`beds` INT UNSIGNED NOT NULL DEFAULT 0,
	`tiles` INT UNSIGNED NOT NULL DEFAULT 0,
	`guild` TINYINT(1) UNSIGNED NOT NULL DEFAULT 0,
	`clear` TINYINT(1) UNSIGNED NOT NULL DEFAULT 0,
	`isprotected` TINYINT(1) UNSIGNED NOT NULL DEFAULT 1,
	UNIQUE KEY uniq_house_world (`id`,`world_id`)
) ENGINE=InnoDB;

CREATE TABLE `house_purchase_reservations` (
	`world_id` TINYINT UNSIGNED NOT NULL,
	`house_id` INT UNSIGNED NOT NULL,
	`buyer_id` INT NOT NULL,
	`account_id` INT NOT NULL,
	`guild_id` INT UNSIGNED NOT NULL DEFAULT 0,
	`amount` BIGINT UNSIGNED NOT NULL,
	PRIMARY KEY (`world_id`, `house_id`),
	UNIQUE KEY `uniq_house_purchase_buyer` (`world_id`, `buyer_id`),
	KEY `idx_house_purchase_account` (`world_id`, `account_id`),
	FOREIGN KEY (`house_id`, `world_id`) REFERENCES `houses` (`id`, `world_id`) ON DELETE RESTRICT,
	FOREIGN KEY (`buyer_id`) REFERENCES `players` (`id`) ON DELETE RESTRICT
) ENGINE=InnoDB;

-- A NULL buyer denotes the server; state 0 is pending and state 1 is accepted/reserved.
CREATE TABLE `house_sale_offers` (
	`world_id` TINYINT UNSIGNED NOT NULL,
	`house_id` INT UNSIGNED NOT NULL,
	`seller_id` INT NOT NULL,
	`buyer_id` INT NULL,
	`price` BIGINT UNSIGNED NOT NULL,
	`state` TINYINT UNSIGNED NOT NULL,
	PRIMARY KEY (`world_id`, `house_id`),
	KEY `idx_house_sale_buyer_state` (`world_id`, `buyer_id`, `state`),
	FOREIGN KEY (`house_id`, `world_id`) REFERENCES `houses` (`id`, `world_id`) ON DELETE RESTRICT,
	FOREIGN KEY (`seller_id`) REFERENCES `players` (`id`) ON DELETE RESTRICT,
	FOREIGN KEY (`buyer_id`) REFERENCES `players` (`id`) ON DELETE RESTRICT
) ENGINE=InnoDB;

CREATE TABLE `tiles` (
	`id` INT UNSIGNED NOT NULL,
	`world_id` TINYINT(4) UNSIGNED NOT NULL DEFAULT 0,
	`house_id` INT UNSIGNED NOT NULL,
	`x` INT(5) UNSIGNED NOT NULL,
	`y` INT(5) UNSIGNED NOT NULL,
	`z` TINYINT(2) UNSIGNED NOT NULL,
	UNIQUE KEY uniq_tile_world (`id`,`world_id`),
	KEY idx_tiles_house_world (`house_id`,`world_id`),
	KEY idx_tiles_xyz (`x`,`y`,`z`),
	FOREIGN KEY (`house_id`,`world_id`) REFERENCES `houses`(`id`,`world_id`) ON DELETE CASCADE
) ENGINE=InnoDB;

CREATE TABLE `tile_items` (
	`tile_id` INT UNSIGNED NOT NULL,
	`world_id` TINYINT(4) UNSIGNED NOT NULL DEFAULT 0,
	`sid` INT NOT NULL,
	`pid` INT NOT NULL DEFAULT 0,
	`itemtype` INT NOT NULL,
	`count` INT NOT NULL DEFAULT 0,
	`attributes` LONGBLOB NOT NULL,
	`serial` VARCHAR(255) NOT NULL DEFAULT '',
	UNIQUE KEY uniq_tileitems (`tile_id`,`world_id`,`sid`),
	KEY idx_tile_items_tile_world (`tile_id`,`world_id`),
	KEY idx_tile_items_sid (`sid`),
	UNIQUE KEY uniq_tile_items_serial (`serial`,`world_id`),
	FOREIGN KEY (`tile_id`, `world_id`) REFERENCES `tiles`(`id`, `world_id`) ON DELETE CASCADE
) ENGINE=InnoDB;

CREATE TABLE `house_lists` (
	`house_id` INT UNSIGNED NOT NULL,
	`world_id` TINYINT(4) UNSIGNED NOT NULL DEFAULT 0,
	`listid` INT NOT NULL,
	`list` TEXT NOT NULL,
	UNIQUE KEY uniq_houselists (`house_id`,`world_id`,`listid`),
	KEY idx_house_lists_house_world (`house_id`,`world_id`),
	FOREIGN KEY (`house_id`,`world_id`) REFERENCES `houses`(`id`,`world_id`) ON DELETE CASCADE
) ENGINE=InnoDB;

CREATE TABLE `house_auctions` (
	`house_id` INT UNSIGNED NOT NULL,
	`world_id` TINYINT(4) UNSIGNED NOT NULL DEFAULT 0,
	`player_id` INT NOT NULL,
	`bid` INT UNSIGNED NOT NULL DEFAULT 0,
	`limit` INT UNSIGNED NOT NULL DEFAULT 0,
	`endtime` BIGINT UNSIGNED NOT NULL DEFAULT 0,
	UNIQUE KEY uniq_houseauctions (`house_id`,`world_id`),
	KEY idx_house_auctions_endtime (`endtime`),
	FOREIGN KEY (`house_id`,`world_id`) REFERENCES `houses`(`id`,`world_id`) ON DELETE CASCADE,
	FOREIGN KEY (`player_id`) REFERENCES `players`(`id`) ON DELETE CASCADE
) ENGINE=InnoDB;

-- GUILDS
CREATE TABLE `guilds` (
	`id` INT NOT NULL AUTO_INCREMENT,
	`world_id` TINYINT(4) UNSIGNED NOT NULL DEFAULT 0,
	`name` VARCHAR(255) NOT NULL,
	`ownerid` INT NOT NULL,
	`creationdata` INT NOT NULL,
	`checkdata` INT NOT NULL,
	`motd` VARCHAR(255) NOT NULL,
	`balance` BIGINT UNSIGNED NOT NULL DEFAULT 0,
	PRIMARY KEY (`id`),
	UNIQUE KEY uniq_guild_name_world (`name`,`world_id`)
) ENGINE=InnoDB;

CREATE TABLE `guild_invites` (
	`player_id` INT NOT NULL DEFAULT 0,
	`guild_id` INT NOT NULL DEFAULT 0,
	UNIQUE KEY uniq_guild_invites (`player_id`,`guild_id`),
	FOREIGN KEY (`player_id`) REFERENCES `players`(`id`) ON DELETE CASCADE,
	FOREIGN KEY (`guild_id`) REFERENCES `guilds`(`id`) ON DELETE CASCADE
) ENGINE=InnoDB;

CREATE TABLE `guild_ranks` (
	`id` INT NOT NULL AUTO_INCREMENT,
	`guild_id` INT NOT NULL,
	`name` VARCHAR(255) NOT NULL,
	`level` INT NOT NULL,
	`is_default` TINYINT NOT NULL DEFAULT 0,
	`display_order` INT UNSIGNED NOT NULL DEFAULT 0,
	PRIMARY KEY (`id`),
	FOREIGN KEY (`guild_id`) REFERENCES `guilds`(`id`) ON DELETE CASCADE
) ENGINE=InnoDB;

-- WAR & MARKET
CREATE TABLE `guild_wars` (
	`id` INT NOT NULL AUTO_INCREMENT,
	`guild_id` INT NOT NULL,
	`enemy_id` INT NOT NULL,
	`begin` BIGINT NOT NULL DEFAULT 0,
	`end` BIGINT NOT NULL DEFAULT 0,
	`frags` INT UNSIGNED NOT NULL DEFAULT 0,
	`payment` BIGINT UNSIGNED NOT NULL DEFAULT 0,
	`guild_kills` INT UNSIGNED NOT NULL DEFAULT 0,
	`enemy_kills` INT UNSIGNED NOT NULL DEFAULT 0,
	`status` TINYINT(1) UNSIGNED NOT NULL DEFAULT 0,
	PRIMARY KEY (`id`),
	KEY idx_guild_wars_status (`status`),
	KEY idx_guild_wars_guild (`guild_id`),
	KEY idx_guild_wars_enemy (`enemy_id`),
	FOREIGN KEY (`guild_id`) REFERENCES `guilds`(`id`) ON DELETE CASCADE,
	FOREIGN KEY (`enemy_id`) REFERENCES `guilds`(`id`) ON DELETE CASCADE
) ENGINE=InnoDB;

-- GUILD KILLS
CREATE TABLE `guild_kills` (
	`id` INT NOT NULL AUTO_INCREMENT PRIMARY KEY,
	`guild_id` INT NOT NULL,
	`war_id` INT NOT NULL,
	`death_id` INT NOT NULL,
	FOREIGN KEY (`guild_id`) REFERENCES `guilds`(`id`) ON DELETE CASCADE,
	FOREIGN KEY (`war_id`) REFERENCES `guild_wars`(`id`) ON DELETE CASCADE,
	FOREIGN KEY (`death_id`) REFERENCES `player_deaths`(`id`) ON DELETE CASCADE
) ENGINE=InnoDB;

-- MARKET
CREATE TABLE `market_offers` (
	`id` INT UNSIGNED NOT NULL AUTO_INCREMENT,
	`player_id` INT NOT NULL,
	`sale` TINYINT(1) NOT NULL DEFAULT 0,
	`itemtype` INT UNSIGNED NOT NULL,
	`amount` SMALLINT UNSIGNED NOT NULL,
	`created` BIGINT UNSIGNED NOT NULL,
	`anonymous` TINYINT(1) NOT NULL DEFAULT 0,
	`price` INT UNSIGNED NOT NULL DEFAULT 0,
	PRIMARY KEY (`id`),
	KEY idx_market_sale_item (`sale`,`itemtype`),
	KEY idx_market_created (`created`),
	FOREIGN KEY (`player_id`) REFERENCES `players`(`id`) ON DELETE CASCADE
) ENGINE=InnoDB;

CREATE TABLE `market_history` (
	`id` INT UNSIGNED NOT NULL AUTO_INCREMENT,
	`player_id` INT NOT NULL,
	`sale` TINYINT(1) NOT NULL DEFAULT 0,
	`itemtype` INT UNSIGNED NOT NULL,
	`amount` SMALLINT UNSIGNED NOT NULL,
	`price` INT UNSIGNED NOT NULL DEFAULT 0,
	`expires_at` BIGINT UNSIGNED NOT NULL,
	`inserted` BIGINT UNSIGNED NOT NULL,
	`state` TINYINT(1) UNSIGNED NOT NULL,
	PRIMARY KEY(`id`),
	KEY idx_market_history_player_sale (`player_id`,`sale`),
	FOREIGN KEY (`player_id`) REFERENCES `players`(`id`) ON DELETE CASCADE
) ENGINE=InnoDB;

-- LOGIN HISTORY
CREATE TABLE `login_history` (
	`account_id` INT(11) NOT NULL DEFAULT 0,
	`player_id` INT(11) NOT NULL DEFAULT 0,
	`type` TINYINT(1) NOT NULL DEFAULT 0,
	`login` TINYINT(1) NOT NULL DEFAULT 0,
	`ip` INT(11) NOT NULL DEFAULT 0,
	`date` INT(11) NOT NULL DEFAULT 0,
	KEY idx_login_history_account (`account_id`),
	KEY idx_login_history_player (`player_id`)
) ENGINE=InnoDB;

-- AUTOLOOT
CREATE TABLE `player_autoloot` (
	`player_id` INT NOT NULL,
	`autoloot_list` LONGBLOB NOT NULL,
	PRIMARY KEY (`player_id`),
	FOREIGN KEY (`player_id`) REFERENCES `players`(`id`) ON DELETE CASCADE
) ENGINE=InnoDB;

-- TRADE OFFERS
CREATE TABLE `trade_off_offers` (
	`id` INT(11) NOT NULL AUTO_INCREMENT,
	`player_id` INT(11) NOT NULL,
	`type` INT(1) NOT NULL DEFAULT '0',
	`item_id` INT(11),
	`item_count` INT(11) NOT NULL DEFAULT '1',
	`item_charges` INT(11) NULL,
	`item_duration` INT(11) NULL,
	`item_name` VARCHAR(255),
	`item_trade` TINYINT(1) NOT NULL DEFAULT '0',
	`cost` BIGINT(20) UNSIGNED NOT NULL,
	`cost_count` INT(11) NOT NULL DEFAULT '1',
	`date` BIGINT(20),
	PRIMARY KEY (`id`)
) ENGINE=InnoDB;

CREATE TABLE `trade_off_container_items` (
	`offer_id` INT(11) NOT NULL,
	`item_id` INT(11),
	`item_charges` INT(11) NULL,
	`item_duration` INT(11) NULL,
	`count` INT(11) DEFAULT '1',
	KEY idx_trade_offer_id (`offer_id`),
	CONSTRAINT `offer_id_fk` FOREIGN KEY (`offer_id`) REFERENCES `trade_off_offers`(`id`) ON DELETE CASCADE
) ENGINE=InnoDB;

-- BANS
CREATE TABLE `bans` (
	`id` INT UNSIGNED NOT NULL AUTO_INCREMENT,
	`type` TINYINT(1) NOT NULL,
	`value` INT UNSIGNED NOT NULL,
	`param` INT UNSIGNED NOT NULL,
	`active` TINYINT(1) NOT NULL DEFAULT 1,
	`expires` INT NOT NULL DEFAULT -1,
	`added` INT UNSIGNED NOT NULL,
	`admin_id` INT UNSIGNED NOT NULL DEFAULT 0,
	`comment` TEXT NOT NULL,
	`reason` INT UNSIGNED NOT NULL DEFAULT 0,
	`action` INT UNSIGNED NOT NULL DEFAULT 0,
	`statement` VARCHAR(255) NOT NULL DEFAULT '',
	PRIMARY KEY (`id`),
	KEY idx_bans_type_value (`type`,`value`),
	KEY idx_bans_active (`active`)
) ENGINE=InnoDB;

CREATE TABLE `bank_logs` (
	`id` INT NOT NULL AUTO_INCREMENT,
	`player_id` INT NOT NULL,
	`player_name` VARCHAR(255) NOT NULL,
	`action` VARCHAR(50) NOT NULL,
	`amount` BIGINT NOT NULL,
	`target` VARCHAR(255) NOT NULL,
	`balance` BIGINT NOT NULL,
	`time` INT NOT NULL,
	PRIMARY KEY (`id`),
	INDEX (`player_id`),
	INDEX (`player_name`),
	INDEX (`action`),
	INDEX (`time`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8;

-- GLOBAL STORAGE
CREATE TABLE `global_storage` (
	`key` VARCHAR(32) NOT NULL,
	`world_id` TINYINT(4) UNSIGNED NOT NULL DEFAULT 0,
	`value` TEXT NOT NULL,
	UNIQUE KEY uniq_global_storage (`key`,`world_id`)
) ENGINE=InnoDB;

-- SERVER CONFIG / MOTD / RECORD / REPORTS
CREATE TABLE `server_config` (
	`config` VARCHAR(35) NOT NULL DEFAULT '',
	`value` VARCHAR(255) NOT NULL DEFAULT '',
	UNIQUE KEY uniq_server_config (`config`)
) ENGINE=InnoDB;

INSERT INTO `server_config` VALUES ('db_version', '0');

CREATE TABLE `server_motd` (
	`id` INT UNSIGNED NOT NULL,
	`world_id` TINYINT(4) UNSIGNED NOT NULL DEFAULT 0,
	`text` TEXT NOT NULL,
	UNIQUE KEY uniq_server_motd (`id`,`world_id`)
) ENGINE=InnoDB;

INSERT INTO `server_motd` VALUES
	(1,0,'Welcome to The OTX Server!'),
	(1,1,'Welcome to The OTX Server!'),
	(1,2,'Welcome to The OTX Server!');

CREATE TABLE `server_record` (
	`record` INT NOT NULL,
	`world_id` TINYINT(4) UNSIGNED NOT NULL DEFAULT 0,
	`timestamp` BIGINT NOT NULL,
	UNIQUE KEY uniq_server_record (`record`,`world_id`,`timestamp`)
) ENGINE=InnoDB;

INSERT INTO `server_record` VALUES
	(0,0,0),
	(0,1,0),
	(0,2,0);

CREATE TABLE `server_reports` (
	`id` INT NOT NULL AUTO_INCREMENT,
	`world_id` TINYINT(4) UNSIGNED NOT NULL DEFAULT 0,
	`player_id` INT NOT NULL DEFAULT 1,
	`posx` INT NOT NULL DEFAULT 0,
	`posy` INT NOT NULL DEFAULT 0,
	`posz` INT NOT NULL DEFAULT 0,
	`timestamp` BIGINT NOT NULL DEFAULT 0,
	`report` TEXT NOT NULL,
	`reads` INT NOT NULL DEFAULT 0,
	PRIMARY KEY (`id`),
	KEY idx_server_reports_world (`world_id`),
	KEY idx_server_reports_reads (`reads`),
	FOREIGN KEY (`player_id`) REFERENCES `players`(`id`) ON DELETE CASCADE
) ENGINE=InnoDB;

-- MONSTER BOOST
CREATE TABLE `monster_boost` (
	`id` INT(11) NOT NULL AUTO_INCREMENT,
	`monster` VARCHAR(255) NOT NULL DEFAULT '0',
	`loot` INT(11) NOT NULL DEFAULT 0,
	`exp` INT(11) NOT NULL DEFAULT 0,
	`date` TIMESTAMP NOT NULL DEFAULT CURRENT_TIMESTAMP(),
	PRIMARY KEY (`id`)
) ENGINE=InnoDB;

-- TRIGGERS
DELIMITER |
CREATE TRIGGER `ondelete_accounts`
BEFORE DELETE ON `accounts`
FOR EACH ROW
BEGIN
	DELETE FROM `bans` WHERE `type` NOT IN (1,2) AND `value` = OLD.`id`;
END|
CREATE TRIGGER `oncreate_guilds`
AFTER INSERT ON `guilds`
FOR EACH ROW
BEGIN
	INSERT INTO `guild_ranks` (`name`,`level`,`guild_id`) VALUES ('Leader',3,NEW.`id`);
	INSERT INTO `guild_ranks` (`name`,`level`,`guild_id`) VALUES ('Vice-Leader',2,NEW.`id`);
	INSERT INTO `guild_ranks` (`name`,`level`,`guild_id`) VALUES ('Member',1,NEW.`id`);
END|
CREATE TRIGGER `ondelete_guilds`
BEFORE DELETE ON `guilds`
FOR EACH ROW
BEGIN
	UPDATE `players` SET `guildnick` = '', `rank_id` = 0
		WHERE `rank_id` IN (SELECT `id` FROM `guild_ranks` WHERE `guild_id` = OLD.`id`);
END|

CREATE TRIGGER `oncreate_players`
AFTER INSERT ON `players`
FOR EACH ROW
BEGIN
	INSERT INTO `player_skills` (`player_id`,`skillid`,`value`) VALUES (NEW.`id`,0,10);
	INSERT INTO `player_skills` (`player_id`,`skillid`,`value`) VALUES (NEW.`id`,1,10);
	INSERT INTO `player_skills` (`player_id`,`skillid`,`value`) VALUES (NEW.`id`,2,10);
	INSERT INTO `player_skills` (`player_id`,`skillid`,`value`) VALUES (NEW.`id`,3,10);
	INSERT INTO `player_skills` (`player_id`,`skillid`,`value`) VALUES (NEW.`id`,4,10);
	INSERT INTO `player_skills` (`player_id`,`skillid`,`value`) VALUES (NEW.`id`,5,10);
	INSERT INTO `player_skills` (`player_id`,`skillid`,`value`) VALUES (NEW.`id`,6,10);
END|

CREATE TRIGGER `ondelete_players`
BEFORE DELETE ON `players`
FOR EACH ROW
BEGIN
	DELETE FROM `bans` WHERE `type` = 2 AND `value` = OLD.`id`;
	UPDATE `houses` SET `owner` = 0 WHERE `owner` = OLD.`id`;
END|
DELIMITER ;
