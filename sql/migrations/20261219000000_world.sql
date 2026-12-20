INSERT INTO `migrations` VALUES ('20261219000000');

-- Lucifron patrols. His spawn (guid 56605) carried a 39 point path in creature_movement and a
-- formation in creature_groups that holds his two Flamewaker Protectors six yards off his flanks,
-- but movement_type 0, so neither was ever used and he stood at his spawn. Waypoint movement walks
-- the path, and the formation brings the Protectors with him.
UPDATE `creature` SET `movement_type` = 2 WHERE `guid` = 56605 AND `id` = 12118;
