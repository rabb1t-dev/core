INSERT INTO `migrations` VALUES ('20261229000000');

-- Onyxia's Fireball (18392) carried its patch 1.2 form: 400 to 1200 damage, and Engulfing Flames
-- (20019), 250 a second for six seconds to the target and everybody within five yards. Patch 1.3
-- took the burn off and raised the impact. In 53 Classic Era fights the Fireball hits 2504 times,
-- 1696 to 2328 from the 5th to the 95th percentile, and never sets anybody alight. Without these
-- rows it does the 1700 to 2300 of its own spell data.
DELETE FROM `spell_effect_mod` WHERE `Id` = 18392 AND `EffectIndex` IN (0, 1);
