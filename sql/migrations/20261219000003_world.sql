INSERT INTO `migrations` VALUES ('20261219000003');

-- Warrior tank stat weights: armour and block value up, defense down.
--
-- The tank row came from Classic Gear Ranker, which values a point of defense at 11.424 (2.9
-- stamina) and a point of armour at 0.084 (0.021 stamina). On those numbers Draconian Deflector
-- (2153 armour, 7 stamina, 10 defense, 10 fire resistance) outscored Drillborer Disk (2539
-- armour, 46 block, 10 stamina, 2% block, 23 block value) for the main tank by 58 points, and
-- the disk went to a fury warrior instead.
--
-- Against a level 63 boss, damage taken is (1 - A / (A + 5755)) of a hit. At the 7000 armour of
-- a raid-geared tank, 386 more armour is 3% less damage: 3% effective health, about 21 stamina
-- on a 7000 health warrior, or 0.055 stamina a point -- two and a half times the sheet's value.
-- Ten defense is 0.4% each of miss, dodge, parry and block and 0.4% less crit: about 1.6% less
-- damage, worth 12 to 15 stamina, half what the sheet gives. Block value also feeds Shield Slam,
-- the tank's largest threat, which the sheet's pure-mitigation 0.28 does not count.
--
-- New values, in the row's units of four to a point of stamina: armour 0.2 (0.05 stamina),
-- defense 8 (2 stamina, still generous for a tank short of the 440 crit cap), block value 1.
-- Drillborer Disk now scores 625 to the Deflector's 584 for the main tank.
UPDATE `raidguild_stat_weight` SET `armor` = 0.2, `defense` = 8, `block_value` = 1
WHERE `class` = 1 AND `spec` IN ('tank', 'protection-pve');
