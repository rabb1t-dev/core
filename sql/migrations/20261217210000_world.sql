INSERT INTO `migrations` VALUES ('20261217210000');

-- Molten Core, round 3: values measured from Classic Era 40-man combat logs on WarcraftLogs (non-
-- ranked guild raids plus two full clears). The evidence for each line is in
-- docs/molten-core-server-audit.md, section "Round 3". creature_spells delays are whole seconds;
-- creature_ai_events params are ms. Ranges are the 10th-90th percentile of the logged intervals.

-- Magmadar: Panic first at 6.5-11 s, and never a second one in 9 kills lasting up to 88 s, so
-- its repeat is at least 80 s. The logs give no upper bound. It was 31-50 s.
UPDATE `creature_spells` SET `delayRepeatMin_2`=80, `delayRepeatMax_2`=90 WHERE `entry`=119820;

-- Flamewaker Protector (Lucifron's adds): each one casts Dominate Mind about 5 s in, then every
-- 5-8 s, read from the debuff (Era does not log it as a cast). Cleave every 7-12 s.
UPDATE `creature_spells` SET
  `delayInitialMin_1`=4, `delayInitialMax_1`=6, `delayRepeatMin_1`=5, `delayRepeatMax_1`=8,
  `delayInitialMin_2`=4, `delayInitialMax_2`=7, `delayRepeatMin_2`=7, `delayRepeatMax_2`=12
WHERE `entry`=121190;

-- Flamewaker (Gehennas's adds): Fist of Ragnaros every 9-11 s, Sunder Armor every 5-8 s.
UPDATE `creature_spells` SET
  `delayInitialMin_2`=4, `delayInitialMax_2`=8, `delayRepeatMin_2`=9, `delayRepeatMax_2`=11,
  `delayInitialMin_3`=5, `delayInitialMax_3`=8, `delayRepeatMin_3`=5, `delayRepeatMax_3`=8
WHERE `entry`=116610;

-- Flamewaker Priest (Sulfuron's adds): Dark Mending 6-13 s, Shadow Word: Pain 3-11 s (it was 18-26),
-- Immolate 5-10 s (it was 15-25), Dark Strike 5-10 s.
UPDATE `creature_spells` SET
  `delayInitialMin_1`=8,  `delayInitialMax_1`=20, `delayRepeatMin_1`=6,  `delayRepeatMax_1`=13,
  `delayInitialMin_2`=3,  `delayInitialMax_2`=7,  `delayRepeatMin_2`=3,  `delayRepeatMax_2`=11,
  `delayInitialMin_3`=3,  `delayInitialMax_3`=10, `delayRepeatMin_3`=5,  `delayRepeatMax_3`=10,
  `delayInitialMin_4`=5,  `delayInitialMax_4`=14, `delayRepeatMin_4`=5,  `delayRepeatMax_4`=10
WHERE `entry`=116620;

-- Flamewaker Healer (Majordomo's adds): Shadow Shock every 13-29 s (it was 8-12).
UPDATE `creature_spells` SET `delayRepeatMin_2`=13, `delayRepeatMax_2`=29 WHERE `entry`=116630;

-- Flamewaker Elite (Majordomo's adds): Fire Blast first 10-21 s, then 8-21 s. Fireball (read from
-- its damage) first 15-40 s, then 13-45 s; it was every 4-5 s at 60%. Blast Wave was missing:
-- first 13-24 s, then 24-48 s.
UPDATE `creature_spells` SET
  `delayInitialMin_1`=10, `delayInitialMax_1`=21, `delayRepeatMin_1`=8,  `delayRepeatMax_1`=21,
  `probability_2`=100,
  `delayInitialMin_2`=15, `delayInitialMax_2`=40, `delayRepeatMin_2`=13, `delayRepeatMax_2`=45,
  `spellId_3`=20229, `probability_3`=100, `castTarget_3`=0, `castFlags_3`=0,
  `delayInitialMin_3`=13, `delayInitialMax_3`=24, `delayRepeatMin_3`=24, `delayRepeatMax_3`=48
WHERE `entry`=116640;

-- Lava Spawn: split once, at 30 s. In the logs, 10 spawns died 5-19 s after being summoned and none
-- split. It was every 10 s, which doubled them every 10 s.
UPDATE `creature_ai_events` SET `event_flags`=0,
  `event_param1`=30000, `event_param2`=30000, `event_param3`=0, `event_param4`=0
WHERE `id`=1226502;

-- Flameguard: Summon Flames (19629) on death. In the logs, Flames (19628) hit players for up to
-- 14.5 s after each of 9 Flameguard deaths, and never before one.
DELETE FROM `creature_ai_scripts` WHERE `id`=1166704 AND `command`=15;
INSERT INTO `creature_ai_scripts` (`id`, `delay`, `command`, `datalong`, `datalong2`, `target_type`, `data_flags`, `comments`)
VALUES (1166704, 0, 15, 19629, 7, 0, 4, 'Flameguard - Cast Spell Summon Flames');

-- Firesworn Eruption: back to the spell's own 1850-2150 damage. 28 logged hits fell between 1691
-- and 2364; the override raised it to 3501-4300.
DELETE FROM `spell_effect_mod` WHERE `Id`=19497 AND `EffectIndex`=0;
