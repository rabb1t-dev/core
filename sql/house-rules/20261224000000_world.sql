INSERT INTO `migrations` VALUES ('20261224000000');

-- Head of Onyxia turn-ins made repeatable. This realm is one player and a raid of bots, so the
-- one-per-character limit meant one Onyxia kill's head, one trinket or ring choice, and one
-- Rallying Cry of the Dragonslayer, ever. Repeatable also lets the head drop again for a player
-- who has done the quest: LootItem skips its quest-status check for repeatable start quests.
-- Victory for the Horde / For All To See, and Victory for the Alliance / Celebrating Good Times.
UPDATE `quest_template` SET `SpecialFlags` = `SpecialFlags` | 1 WHERE `entry` IN (7490, 7491, 7495, 7496);
