INSERT INTO `migrations` VALUES ('20261218000000');

-- The simulated auction market (AHBot.Market.* in mangosd.conf). One row per item that trades on
-- a live Classic Era realm: the TradeSkillMaster region figures as downloaded, and `price`, the
-- figure the server uses, calibrated from them to the vanilla economy by
-- contrib/auctionhouse/market_prices.py. That script owns the table and refills it in full.
CREATE TABLE IF NOT EXISTS `auction_market_price` (
  `item` INT UNSIGNED NOT NULL,
  `price` INT UNSIGNED NOT NULL DEFAULT 0 COMMENT 'copper per unit, vanilla-calibrated',
  `era_market_value` INT UNSIGNED NOT NULL DEFAULT 0 COMMENT 'copper, TSM marketValue',
  `era_avg_sale_price` INT UNSIGNED NOT NULL DEFAULT 0 COMMENT 'copper, TSM avgSalePrice',
  `sale_rate` FLOAT NOT NULL DEFAULT 0 COMMENT 'share of listings that sell',
  `sold_per_day` FLOAT NOT NULL DEFAULT 0 COMMENT 'units sold a day on one realm, staples raised to a vanilla floor',
  `era_sold_per_day` FLOAT NOT NULL DEFAULT 0 COMMENT 'units sold a day on one realm, TSM as downloaded',
  `staple` TINYINT UNSIGNED NOT NULL DEFAULT 0 COMMENT 'kept listed in every faction house',
  `calibration` VARCHAR(32) NOT NULL DEFAULT '' COMMENT 'which calibration rule set price',
  `requires_maps` VARCHAR(64) NOT NULL DEFAULT '' COMMENT 'raid maps it comes only from, comma separated',
  `updated` DATETIME NULL COMMENT 'TSM scan time',
  PRIMARY KEY (`item`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8 COMMENT='Simulated auction market prices';
