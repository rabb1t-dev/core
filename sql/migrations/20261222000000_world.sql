INSERT INTO `migrations` VALUES ('20261222000000');

-- Molten Core, Majordomo Executus's adds, against 8 Classic Era kills on WarcraftLogs.

-- Flamewaker Elite Blast Wave: one source, not two. The EventAI range event cast it every 11-14 s
-- whenever the victim was within 8 yards, on top of slot 3 of its spell list (13-24 s, then
-- 24-48 s). Era: 54 casts, first at 11.7-27.5 s, then every 22.7-50.2 s (median 29), which is the
-- spell list alone.
DELETE FROM `creature_ai_scripts` WHERE `id`=1166401;
DELETE FROM `creature_ai_events` WHERE `id`=1166401;
UPDATE `creature_template` SET `ai_name`='' WHERE `entry`=11664 AND `ai_name`='EventAI';

-- Flamewaker Elite Fire Blast on its victim. Era: 118 of 121 casts hit a player that Elite was
-- meleeing. It was a random player.
UPDATE `creature_spells` SET `castTarget_1`=1 WHERE `entry`=116640;
