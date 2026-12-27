INSERT INTO `migrations` VALUES ('20261226230000');

-- Lord Kazzak's Mark of Kazzak (21056) goes only to players with mana. Every source that says who
-- gets it agrees: warcraft.wiki.gg, "a random player in range with mana"; TenTonHammer (April
-- 2005), "targets casters"; Strangely Ironic (September 2005), "dispel Mark of Kazzak from mana
-- users". None says otherwise, and no WarcraftLogs data exists for world bosses. The rows had
-- castTarget 4 with no select flags, so the Mark also went to warriors and rogues, where the mana
-- leech tick returns before draining and the cast is wasted. targetParam1 4 is
-- SELECT_FLAG_POWER_MANA. Twisted Reflection's target is left alone: the wiki excludes the tank,
-- and the 2005 guides have it dispelled "from all melee". See docs/encounters/lord-kazzak.md.
UPDATE `creature_spells` SET `targetParam1_5`=4 WHERE `entry` IN (123970, 123971) AND `spellId_5`=21056;
