INSERT INTO `migrations` VALUES ('20261219000002');

-- Molten Core: Flame Imps and Core Hounds on the two hour trash timer.
--
-- The imps were on 5-8 minutes and the Core Hounds on an hour, so a raid found the imp packs
-- back before it had reached the next boss. Classic raid trash was on two hours apart from the
-- documented exceptions (Ancient Core Hounds 18 minutes, Lava Surgers 28 minutes), which are
-- left as they are.
UPDATE `creature` SET `spawntimesecsmin` = 7200, `spawntimesecsmax` = 7200
WHERE `map` = 409 AND `id` IN (11669, 11671);
