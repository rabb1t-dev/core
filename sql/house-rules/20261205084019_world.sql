INSERT INTO `migrations` VALUES ('20261205084019');

-- Argent Dawn Valor Token (item 12844): using one grants 75 Argent Dawn reputation instead of 25, at the player's request.
-- The token's use spell 17047 "Increase Reputation" is SPELL_EFFECT_REPUTATION (103) on faction 529, and nothing else
-- casts it. The stored value is the gain minus one: basePoints 74 plus a 1d1 roll is 75. Reverting is basePoints 24.
UPDATE `spell_template` SET `effectBasePoints1`=74 WHERE `entry`=17047 AND `build`=4222;
