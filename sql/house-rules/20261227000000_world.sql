INSERT INTO `migrations` VALUES ('20261227000000');

-- Triple Zandalar Tribe reputation (faction 270) from every source.
--
-- Every reputation-giving creature in Zul'Gurub rewards this faction and no other, so the faction
-- is the instance. reputation_reward_rate multiplies kills, quests (coins, bijous, class set
-- turn-ins on Yojamba Isle) and spells separately; all three are tripled. The standing a kill stops
-- paying at is a different table and is unchanged.
--
-- To apply without a restart: `.reload reputation_reward_rate`.
REPLACE INTO `reputation_reward_rate` (`faction`, `quest_rate`, `creature_rate`, `spell_rate`) VALUES (270, 3, 3, 3);
