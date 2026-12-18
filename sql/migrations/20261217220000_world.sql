INSERT INTO `migrations` VALUES ('20261217220000');

-- Molten Core, round 4: settled with positions and proc events from Classic Era 40-man logs
-- (contrib/wcl/wcldb.py, docs/molten-core-server-audit.md "Round 4").

-- Melee passives. Era logs extra swings landing at the same instant as a normal swing:
--   Core Rager 25% and Lava Reaver 35% of swings, logged as Thrash (3391) procs;
--   Molten Giant 19-24% and Molten Destroyer 22-28%, with no proc event, the same pattern as
--   Golemagg, who already has Double Attack (18943).
-- None of the four had a passive.
UPDATE `creature_template` SET `auras`='20553 8876' WHERE `entry`=11672;   -- Core Rager: keep Golemagg's Trust, add Thrash
UPDATE `creature_template` SET `auras`='8876'       WHERE `entry`=12100;   -- Lava Reaver: Thrash
UPDATE `creature_template` SET `auras`='18943'      WHERE `entry` IN (11658, 11659);   -- Molten Giant, Molten Destroyer: Double Attack

-- Lucifron stands still. Across 8 Era raids he is first seen at the pull within a 13 x 22 yard
-- box, while the server walked him along a 39-point path about 120 x 60 yards that runs through
-- a Core Hound pack.
UPDATE `creature` SET `movement_type`=0, `wander_distance`=0 WHERE `id`=12118 AND `map`=409;
