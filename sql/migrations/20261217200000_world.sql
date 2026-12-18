INSERT INTO `migrations` VALUES ('20261217200000');

-- Molten Core: server behaviour brought in line with 1.12. The evidence for every value is in
-- docs/molten-core-server-audit.md and the per-creature tables under docs/mc-audit/. Timers are
-- the intervals measured from WoW Classic combat logs (DBM-Vanilla, BigWigs_Classic), which ran
-- 1.12 server logic. creature_spells delays are in seconds; creature_ai_events params in ms.

-- Golemagg's Attract Rager (20544) had no script target, so its 100 yard area took every unit in
-- range, players included: two seconds of damage immunity and a debuff purge for the raid at 10%.
DELETE FROM `spell_script_target` WHERE `entry`=20544;
INSERT INTO `spell_script_target` (`entry`, `type`, `targetEntry`, `conditionId`, `inverseEffectMask`, `build_min`, `build_max`)
VALUES (20544, 1, 11672, 0, 0, 0, 5875);

-- Magmadar: Magma Spit (19449), the passive that puts a stacking fire DoT on 20% of melee
-- attackers, was missing. 2006 WoWWiki and cmangos both have it; it is in the 1.12 spell data.
UPDATE `creature_template` SET `auras`='19449' WHERE `entry`=11982;

-- Magmadar: Frenzy first 6-11 s then 16-21 s (was 15, then 15-20); Panic first 6-11 s then
-- 31-50 s (was 10, then 30-35).
UPDATE `creature_spells` SET
    `delayInitialMin_1`=6, `delayInitialMax_1`=11, `delayRepeatMin_1`=16, `delayRepeatMax_1`=21,
    `delayInitialMin_2`=6, `delayInitialMax_2`=11, `delayRepeatMin_2`=31, `delayRepeatMax_2`=50
WHERE `entry`=119820;

-- Molten Destroyer: Massive Tremor first about 7 s then 13-17 s (was 9-12, then 8-11).
UPDATE `creature_spells` SET
    `delayInitialMin_1`=6, `delayInitialMax_1`=8, `delayRepeatMin_1`=13, `delayRepeatMax_1`=17
WHERE `entry`=116590;

-- Molten Destroyer: no threat drop. The script cut 30% of the current victim's threat every
-- 7-10 s whether or not its Knockdown, cast on a random target, hit that victim. No source has it.
DELETE FROM `creature_ai_scripts` WHERE `id`=1165901 AND `command`=29;

-- Molten Giant: Smash first 3-4 s then 7-10 s (was 7 fixed, then 8 fixed); Knock Away first
-- 5-10.5 s then 10.7-14.8 s (was 15 s fixed).
UPDATE `creature_spells` SET
    `delayInitialMin_1`=3, `delayInitialMax_1`=4, `delayRepeatMin_1`=7, `delayRepeatMax_1`=10
WHERE `entry`=116580;
UPDATE `creature_ai_events` SET
    `event_param1`=5000, `event_param2`=10500, `event_param3`=10700, `event_param4`=14800
WHERE `id`=1165802;

-- Flameguard: Cone of Fire repeats every 13-16 s (was 10 s fixed).
UPDATE `creature_spells` SET `delayRepeatMin_1`=13, `delayRepeatMax_1`=16 WHERE `entry`=116670;

-- Lava Annihilator: two hour respawn, as the Firelords it shares its spawn points with already have.
UPDATE `creature` SET `spawntimesecsmin`=7200, `spawntimesecsmax`=7200 WHERE `map`=409 AND `id`=11665;
