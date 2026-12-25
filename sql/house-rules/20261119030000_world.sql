INSERT INTO `migrations` VALUES ('20261119030000');

-- Triple the original Argent Dawn reputation from Scourgestone turn-ins, at the player's request.
-- Supersedes the doubling in 20261011130000 for these quests: Minion's, Invader's and Corruptor's
-- Scourgestones go from 25 originally to 75, and Dispelling Evil from 50 to 150.
UPDATE `quest_template` SET `RewRepValue1` = 75
WHERE `entry` IN (5402, 5403, 5404, 5406, 5407, 5408, 5508, 5509, 5510) AND `RewRepFaction1` = 529;
UPDATE `quest_template` SET `RewRepValue1` = 150
WHERE `entry` = 8414 AND `RewRepFaction1` = 529;
