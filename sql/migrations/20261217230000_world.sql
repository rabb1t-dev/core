INSERT INTO `migrations` VALUES ('20261217230000');

-- Magmadar's Panic repeat: 2019 Classic timers, by the user's decision to use them where the Era
-- logs fall short. Era raids kill him before a second Panic (one cast in each of 8 fights),
-- which only bounds the repeat from below. DBM measured 37.3-66.4 s on 2019 Classic and BigWigs
-- 31-50 s, "sometimes even higher". DBM's range is used: it is the wider one and agrees best
-- with the Era logs. See docs/molten-core-server-audit.md, round 4.
UPDATE `creature_spells` SET `delayRepeatMin_2`=37, `delayRepeatMax_2`=66 WHERE `entry`=119820;
