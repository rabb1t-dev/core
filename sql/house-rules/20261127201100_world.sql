INSERT INTO `migrations` VALUES ('20261127201100');

-- General Drakkisath: add a frontal Flame Breath, at the player's request.
-- No sniff-derived source has one (upstream vmangos 103630, cmangos ACID 10363, Wowhead TBC/WotLK ability
-- data all list the same six spells); Classic-era guides and the 2006 WoWWiki strategy do describe a breath
-- that the tank must face away from the group. This is that breath, and dropping slot 7 reverts it.
-- 16390 is Gyth's Flame Breath from the same Blackrock Spire spell block: 2 second cast, 20 yard 90 degree
-- cone, about 1240 Fire at level 62. Range is combat reach, so it only fires on a victim in melee.
-- No source gives a timer; Gyth repeats it every 10 seconds as one of four abilities, widened here to
-- 10-20 seconds as one of seven.
UPDATE `creature_spells` SET
    `spellId_7`=16390, `probability_7`=100, `castTarget_7`=1, `targetParam1_7`=0, `targetParam2_7`=0, `castFlags_7`=0,
    `delayInitialMin_7`=7, `delayInitialMax_7`=15, `delayRepeatMin_7`=10, `delayRepeatMax_7`=20, `scriptId_7`=0
WHERE `entry`=103630;
