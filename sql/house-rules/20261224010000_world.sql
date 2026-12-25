INSERT INTO `migrations` VALUES ('20261224010000');

-- Eternal Quintessence: Douse Rune on a five minute cooldown instead of an hour. The raid here is one
-- player and bots, so one person douses all seven runes, and an hour each kept Majordomo out of reach
-- for most of a night. The item cooldown and the category cooldown (1149) carry the same value; both
-- are changed so neither holds the other back.
UPDATE `item_template` SET `spellcooldown_1` = 300000, `spellcategorycooldown_1` = 300000
WHERE `entry` = 22754 AND `spellcooldown_1` = 3600000;
