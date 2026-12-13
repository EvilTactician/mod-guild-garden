-- mod-guild-garden: what each guild has grown

CREATE TABLE IF NOT EXISTS `guild_garden_bed` (
  `guild` int unsigned NOT NULL,
  `bed` tinyint unsigned NOT NULL COMMENT 'bed 1 comes with the house and has no row',
  PRIMARY KEY (`guild`, `bed`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;

CREATE TABLE IF NOT EXISTS `guild_garden_plot` (
  `guild` int unsigned NOT NULL,
  `plot` int unsigned NOT NULL,
  `seed` int unsigned NOT NULL,
  `progress` double NOT NULL DEFAULT 0 COMMENT 'growth seconds so far',
  `updated_at` int unsigned NOT NULL DEFAULT 0 COMMENT 'unix time progress was worked out at',
  `water_until` int unsigned NOT NULL DEFAULT 0 COMMENT 'unix time the water runs out',
  `fertiliser` tinyint unsigned NOT NULL DEFAULT 0 COMMENT '0 none, 1 Compost, 2 Mulch',
  `waterings` tinyint unsigned NOT NULL DEFAULT 0 COMMENT 'times watered, up to 3, for the Lotus chance',
  `mutation` tinyint unsigned NOT NULL DEFAULT 0 COMMENT '0 not rolled yet, 1 none, 2 Lotus',
  PRIMARY KEY (`guild`, `plot`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;

CREATE TABLE IF NOT EXISTS `guild_garden_discovery` (
  `guid` int unsigned NOT NULL,
  `misses` int unsigned NOT NULL DEFAULT 0 COMMENT 'splices since the last discovery, for bad-luck protection',
  PRIMARY KEY (`guid`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;
