INSERT INTO `migrations` VALUES ('20261228000000');

-- Son of Hakkar: the poison cloud it leaves (24320) lasts ten seconds, not three. The client's own
-- spell for it (24319 Summon Poison Cloud) has a ten second duration, and in Classic Era logs
-- Poisonous Blood (24321) is still being applied exactly 10.0 seconds after a Son dies, in seven of ten
-- deaths over six fights, and never later.
UPDATE `spell_mod` SET `DurationIndex` = 1, `Comment` = 'Poisonous Blood (Son of Hakkar): cloud lasts 10 sec'
WHERE `Id` = 24320 AND `DurationIndex` = 27;
