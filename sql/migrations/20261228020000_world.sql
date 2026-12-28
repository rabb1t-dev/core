INSERT INTO `migrations` VALUES ('20261228020000');

-- Prayer of Shadow Protection (27683) was missing from the group that ranks the Shadow Protection
-- spells, where Prayer of Fortitude and Prayer of Spirit both stand beside their single versions. The
-- bots ask that group whether a buff already covers a member, so a priest saw the single version
-- missing under the prayer and the prayer missing under the single version, and recast both for ever.
-- On 2026-12-28 two priests went into a Jin'do pull at 43 and 55 percent mana from it.
INSERT INTO `spell_group` (`group_id`, `group_spell_id`, `spell_id`, `build_min`, `build_max`)
VALUES (1071, 3, 27683, 5302, 5875);
