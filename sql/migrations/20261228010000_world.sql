INSERT INTO `migrations` VALUES ('20261228010000');

-- Gahz'ranka's Slam (24326) hits for 321 to 356 before armour, not for 2,800. The spell is "normal
-- damage plus 250", and the normal damage in it is his level's plain weapon damage, 71 to 106, without
-- the twentyfold multiplier that makes his melee a raid boss's. This core adds the multiplied swing.
-- Classic Era logs, eleven fights from March 2025 to December 2026: 469 Slams 301 to 356 before armour
-- (the low end is him under an attack power debuff), 90 to 318 after it, the same at every distance up
-- to 30 yards and at every angle to him; his melee in the same logs is 2,202 to 2,910 before armour,
-- which is what it is here. A flat amount of the same physical damage gives the same result.
INSERT INTO `spell_effect_mod` (`Id`, `EffectIndex`, `Effect`, `EffectDieSides`, `EffectBaseDice`, `EffectBasePoints`, `Comment`)
VALUES (24326, 0, 2, 36, 1, 320, 'Slam (Gahz''ranka): 321 to 356 physical, without his melee multiplier');
