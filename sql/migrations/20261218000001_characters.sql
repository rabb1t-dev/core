INSERT INTO `migrations` VALUES ('20261218000001');

-- Where each item's price stands in each auction house for the simulated market
-- (AHBot.Market.*): a log factor on its reference price in world `auction_market_price`, which
-- demand and supply move and time relaxes. Kept here so a restart does not reset the market.
CREATE TABLE IF NOT EXISTS `auction_market_state` (
  `house` INT UNSIGNED NOT NULL COMMENT 'AuctionHouse.dbc id',
  `item` INT UNSIGNED NOT NULL,
  `drift` FLOAT NOT NULL DEFAULT 0 COMMENT 'log of current price over reference',
  `updated` BIGINT UNSIGNED NOT NULL DEFAULT 0 COMMENT 'unix time',
  PRIMARY KEY (`house`, `item`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8 COMMENT='Simulated auction market price state';

-- Raids whose loot the simulated market may list: a raid is added the first time its last boss
-- dies with a real player in the instance, so the auction house shows only what the guild could
-- have brought back. Seed it by hand for raids cleared before the market existed.
CREATE TABLE IF NOT EXISTS `auction_market_unlock` (
  `map` INT UNSIGNED NOT NULL,
  `unlocked` DATETIME NULL,
  PRIMARY KEY (`map`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8 COMMENT='Raids unlocked for the simulated auction market';

-- Onyxia's Lair was cleared before the market was built.
INSERT IGNORE INTO `auction_market_unlock` (`map`, `unlocked`) VALUES (249, NOW());
