INSERT INTO `migrations` VALUES ('20261224020000');

-- Healer stat weights: mana regeneration and spell crit brought in line with Classic healing values.
--
-- Every healer row had mp5 at 3 against +healing at 5, so one point of mana every five seconds was
-- scored below one point of healing, where Classic valuations put it at about twice. And spell crit
-- was 0, so a percent of it counted for nothing, where it is worth about eight healing to a shaman or
-- a priest (a crit heals half again; Ancestral Healing and Inspiration hang off it) and about five to
-- a druid. On 2026-12-24 every healer ran dry in Garr's first two minutes while wearing gear that had
-- been chosen as though mana did not matter.
UPDATE `raidguild_stat_weight` SET `mp5` = 10
WHERE (`class`, `spec`) IN ((2, 'holy-pve'), (5, 'discipline-holy-pve'), (5, 'holy-pve'),
                            (7, 'resto-pve'), (11, 'resto-swiftmend-pve'))
  AND `mp5` = 3;

UPDATE `raidguild_stat_weight` SET `spcrit` = 40
WHERE (`class`, `spec`) IN ((2, 'holy-pve'), (5, 'discipline-holy-pve'), (5, 'holy-pve'), (7, 'resto-pve'))
  AND `spcrit` = 0;

UPDATE `raidguild_stat_weight` SET `spcrit` = 25
WHERE `class` = 11 AND `spec` = 'resto-swiftmend-pve' AND `spcrit` = 0;
