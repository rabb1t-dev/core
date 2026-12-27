# Lord Kazzak (Blasted Lands, world boss)

Status: server audited; Mark of Kazzak targeting corrected. Strategy next.

## Identity

| Entry | Name | Rank | Level | Health | AI / script | Spell list | Notes |
|---|---|---|---|---|---|---|---|
| 12397 | Lord Kazzak | 3 (world boss) | 63 | 366,410 (3,331 x 110) | EventAI, no C++ script | 123970, then 123971 after 3 min | Resists 15 in every school. Melee 127.7 x 18 = ~2,300 per 2.0 s swing before armour. Detection 20 yd, call for help 5 yd. `mechanic_immune_mask` 650854235 |

- **No C++ script.** Everything is in `creature_spells` 123970/123971, `creature_ai_events` 1239701-1239703 and `creature_ai_scripts`. One line of core code touches him: `SpellAuras.cpp`, the Mark of Kazzak explosion in the mana-leech tick. Twisted Reflection's proc is in `UnitAuraProcHandler.cpp` (21063 triggers 21064).
- **Spawn:** creature guid 156950, map 0, (-12226.8, -2433.6, 1.8), the Tainted Scar. Patrols a 20-point waypoint path (`creature_movement`, movement type 2). Respawn 259,200-604,800 s (3-7 days, random). Patches 1-10.
- **Up now:** yes. No `creature_respawn` row on 2026-12-26, so he has never been killed on this server.
- **Linked or summoned creatures:** none. No summons in the spell lists or AI events, and no `creature_linking`. Nearby Blasted Lands packs can still be pulled by his patrol (call for help 5 yd); still to be surveyed.

## Mechanics

Server values from the spell lists, the AI events, and the newest `spell_template` row at or below build 5875 (the row the server loads). Radius, cast time and duration were read from the 5875 DBCs on the Pi.

| Mechanic | Spell (id, effect) | Server | Classic Era | Period sources | Verdict |
|---|---|---|---|---|---|
| Shadow Bolt Volley | 21341, school damage, all enemies within 100 yd (radius index 12) | Instant (triggered, cannot be interrupted). 638-862 shadow. First at 8-12 s, then every 4-6 s | No data | wiki: 800-1000, ignores line of sight, "anything it can target in distance", irregular 5-30 s | Damage: matches TenTonHammer's 600-800 (the wiki's 800-1000 is the outlier). Range and repeat: match |
| Cleave | 16044, weapon damage +50, chain 10 | On his victim and up to 10 in front of him. 3 s, then every 7-10 s | No data | wiki: 1000-2000 to each player in melee range in front | Matches |
| Thunderclap | 8078, 24-26 damage, 10 yd, attack speed -35%, movement -40%, 10 s | Instant. 4-8 s, then every 7-12 s | No data | wiki: unsure of the damage, slows movement | Matches |
| Void Bolt | 21066, 3,500-4,500 shadow + 50% snare, 1.5 s cast | On his victim (the tank). 10 s, then every 9-12 s | No data | wiki: 3000 "or more", on the player with aggro | Matches |
| Mark of Kazzak | 21056, curse, mana leech 250/s, 60 s | **Random target, any player.** On a target with mana it drains 250/s. At 0 mana the target casts 21058: 4,000 shadow to every friendly unit within 15 yd (radius index 18), itself included. On a warrior, rogue or druid in bear or cat form the tick returns before draining, so the Mark does nothing. 10 s, then every 10 s | No data | wiki: "random player in range **with mana**", 250/s, 4,000 AoE explosion, a curse; mages decurse | **Server differs:** targets anyone, not only mana users |
| Twisted Reflection | 21063, magic, dummy aura, 45 s; proc 21064 heals 25,000 | **Random target, any player, tank included.** Each time the carrier takes damage (melee, ability, ranged, spell or periodic), the carrier casts 21064 on whoever dealt it, healing them 25,000. In practice that is Kazzak. 12 s, then every 15 s | No data | wiki: random player **other than the tank**; heals Kazzak 25,000 each time he damages that player; magic, priests dispel at once | **Server differs:** can land on the tank |
| Capture Soul | 21054, heal 70,000 on Kazzak | AI event 5 (killed a unit), repeatable, condition 12397 (`CONDITION_IS_PLAYER` value 1: a player **or anything a player owns**). Every player, pet or totem he kills heals him 70,000 | No data | wiki: player, pet or totem, 70,000; do not use pets, grounding totems or anything small he can kill | Matches |
| Enrage | AI event 3 at 180 s, swaps to spell list 123971 | At 180 s from the pull the Volley repeats every **1 s**, other spells unchanged. A hard wipe timer | No data | wiki: "exactly three minutes", then Volley every 1 s (strategy section) or every 2 s (abilities section) | Matches |
| Melee | 2.0 s swing, ~2,300 before armour | | No data | | Not checked |

**Volley versus totems.** Every shaman totem at level 60 has 15 to 1,342 health (Tranquil Air 153, Windfury 1,342 at its template level). One Volley is 638-862 and reaches 100 yards, so it kills almost every totem in range, and each kill is a 70,000 heal. Pets take the Volley too and die in a few repeats.

**Classic Era logs: none available.** WarcraftLogs indexes no world-boss encounters on vanilla, fresh or classic, and the `zones` list of each has no Kazzak encounter. The Anniversary Kazzak (npc 121818) is a different boss with a different ability set. Period sources are therefore the only external check, and they are thin.

Sources:

- https://warcraft.wiki.gg/wiki/Lord_Kazzak_(tactics) -- abilities and strategy, pre-2.0.3 fight.
- https://warcraft.wiki.gg/wiki/Lord_Kazzak_(Anniversary) -- confirms the Anniversary version is a different fight.
- https://www.strangelyironic.net/world-boss-lord-kazzak/ -- Proudmoore guild guide, September 2005. Mark 400/s (the spell data says 250), 4,000 in 15 yd, decursed from mana users; Twisted Reflection dispelled "from all melee"; Void Bolt 2,000 (4,000 crit).
- https://www.tentonhammer.com/guides/tentonhammers-guide-to-kazzak-outdoor-raid-01d60c5c-8375-42f2-8bbf-892efc4eab80 -- April 2005. Volley "roughly six to eight hundred" (matches the server's 638-862); Mark "targets casters". It swaps the dispel types of Mark and Twisted Reflection, against the spell data.
- The deleted C++ script (`src/scripts/world/boss_lord_kazzak.cpp` before 0b8ccb6af, 2019) copies the wiki's wording, so it is not an independent source. Its notes: an elite Felguard stands at his feet beside the warlock quest NPC and joins a bad pull, and he evades if dragged too far.
- icy-veins and warcrafttavern Classic guides refused the fetch (403). A search summary of them said: 3-minute enrage, a 40-player raid advised, Mark and Twisted Reflection dispelled the moment they land, Capture Soul on players, pets and totems.

## Server defects and decisions

| Defect | Evidence | User decision | Commit |
|---|---|---|---|
| Mark of Kazzak targets any player, not only mana users | `creature_spells` 123970/123971 slot 5: castTarget 4 (random), targetParam1 0. `SELECT_FLAG_POWER_MANA` (4) would restrict it. wiki: "random player in range with mana". On a non-mana target it does nothing, so the server is easier than the source | Correct (user, 2026-12-26: if the sources agree). They do: wiki, TenTonHammer (Apr 2005) "targets casters", Strangely Ironic (Sep 2005) "from mana users"; none disagrees | `sql/migrations/20261226230000_world.sql`, applied to the Pi DB; live after the next restart |
| Twisted Reflection can land on the tank | Slot 6: castTarget 4 (random, top threat included); `TARGET_T_HOSTILE_RANDOM_NOT_TOP` (5) excludes the tank. wiki: "other than the tank". On the tank, every melee swing is 25,000 healing until dispelled, so the server is harder than the source | Leave (user: only if the sources agree). They do not: Strangely Ironic (2005) has it dispelled "from all melee", which includes the tank | |
| Volley 638-862 against the wiki's 800-1000 | 1.12 spell data. One period source, no logs | not proposed: the sources conflict and the wiki number may be before resistance | |

## Strategy

To be written (Phase 2).

## Threats to the raid

To be written (Phase 2). Known gaps in today's bot code:

- **Totems and pets:** no mechanism keeps shamans from dropping totems or makes hunters and warlocks dismiss pets. Each one killed is 70,000 healing.
- **Dispels:** `IsWorthDispelling` returns true for any dispellable debuff a world boss casts, so Mark (curse: mages, druid) and Twisted Reflection (magic: priests) are both accepted. Healers dispel ahead of non-emergency heals (`PartyBotAI.cpp`, the "dispelfirst" branch). Reach is 30 yards from the dispeller, and one dispeller will not repeat on the same ally within 8 s.

## Budgets

To be written (Phase 2).

## Bot logic

To be written (Phase 3).

## Timeline walk

To be written (Phase 4).

## Review

To be written (Phase 4).

## Residual risks

To be written (Phase 4).

## Pulls

| Date | Result | Length | Deaths | Root cause or what worked | Change made |
|---|---|---|---|---|---|
