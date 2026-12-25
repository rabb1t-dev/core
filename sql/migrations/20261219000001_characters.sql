INSERT INTO `migrations` VALUES ('20261219000001');

-- Raid guild bots: take away the Temple of Ahn'Qiraj book ranks they never looted.
--
-- Before a2480402d (2026-12-17) LearnClassSpellsForLevel walked every skill line ability and
-- taught a level sixty bot each rank in it, including the ranks that only the AQ40 class books
-- teach. That loop now takes only trainer, quest, vendor-book and racial spells, but the roster
-- characters saved under the old loop still carry those ranks. The guild has cleared Onyxia and
-- Lucifron and nothing in Ahn'Qiraj, so none of these can have been earned.
--
-- The lower rank needs no row here: MakeCharacterCurrentForLevel runs on every summon and
-- relearns the highest trainer rank the bot's level allows.
--
-- Apply with mangosd stopped, or a loaded bot keeps the rank in memory until it next loads.
-- Tranquilizing Shot (19801, a Molten Core book) is deliberately left alone.

DELETE cs FROM `character_spell` cs
JOIN `raidguild_member` m ON m.`guid` = cs.`guid`
WHERE cs.`spell` IN (
    25286,  -- Heroic Strike 9
    25288,  -- Revenge 6
    25289,  -- Battle Shout 7
    25294,  -- Multi-Shot 5
    25295,  -- Serpent Sting 9
    25296,  -- Aspect of the Hawk 7
    25297,  -- Healing Touch 11
    25298,  -- Starfire 7
    25299,  -- Rejuvenation 11
    25300,  -- Backstab 9
    25302,  -- Feint 5
    25304,  -- Frostbolt 11
    25306,  -- Fireball 12
    25307,  -- Shadow Bolt 10
    25309,  -- Immolate 8
    25311,  -- Corruption 7
    25314,  -- Greater Heal 5
    25315,  -- Renew 10
    25316,  -- Prayer of Healing 5
    25345,  -- Arcane Missiles 8
    25347   -- Deadly Poison V
);
