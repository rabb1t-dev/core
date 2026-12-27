# High Priestess Mar'li (Zul'Gurub)

Status: server audited, strategy in progress.

## Identity

| Entry | Name | Rank | Level | Health | AI / script | Spell list | Notes |
|---|---|---|---|---|---|---|---|
| 14510 | High Priestess Mar'li | 3 (world boss) | 63 | 333,125 (2,665 x 125, class 2) | `boss_marli` (C++) | none, all in the script | Melee 118.8 x 14.05 = ~1,670 per 2.0 s swing before armour. Resists 15 except holy. Detection 20 yd, call for help 5 yd. Run speed 2.14 (15 yd/s). `mechanic_immune_mask` 617299803: immune to fear, root, snare, stun, silence, polymorph, banish; **not** immune to interrupt (26) |
| 15041 | Spawn of Mar'li | 0 (normal) | 59-60 | ~5,900-6,100 (x2) | EventAI 1504101-1504103 | none | No mechanic immunity. Beast. 1.4 s swing. Summoned from the eggs |
| 11388 | Witherbark Speaker | 0 | | | | | Creature guid 49257, 9 yd from her spawn |
| 14881 | Spider | 0 | | | | | Ambient critters in the hollow |

- Script: `src/scripts/eastern_kingdoms/stranglethorn_vale/zulgurub/boss_marli.cpp`; hooks in
  `instance_zulgurub.cpp` (`TYPE_MARLI`).
- Spawn: creature guid 49258, map 309, (-12326.5, -1577.1, 133.6). Respawn 259,200 s. Patches 5-10.
  No Zul'Gurub instance save exists, so she is up.
- **Linked trash.** On `TYPE_MARLI` IN_PROGRESS the instance script walks its list of every Razzashi
  Skitterer, Venombrood, Broodwidow and Hakkari Shadowcaster (`m_lMarliTrashGUIDList`).
- Nearest elite trash: Venombroods at 21, 33, 39, 43 and 49 yd, a Broodwidow at 48, a Shadowcaster
  at 54.
- Eggs: 100+ gameobjects 179985 across the hollow. The four nearest to her hatch on the pull.

## Mechanics

Server values from the script and the newest `spell_template` row at or below build 5875. Durations,
radii and ranges from the 5875 DBCs. Era values from the nine kills below.

| Mechanic | Spell (id, effect) | Server | Classic Era | Verdict |
|---|---|---|---|---|
| Hatch Eggs | 24083, visual | On the pull 4 spawns, then 1-4 every 20-30 s of troll phase (first at 20 s) | 4 on the pull, then exactly 1 at 24-31 s and 1 at 48-60 s (6 per kill, 5 in the 50 s kill) | **Server harder**: up to four per wave |
| Spawn: Growth | 24087 -> 24086 | +25% damage and size every 4 s, 10 stacks; then 24088 Full Grown (attack speed +50) | Not checked | - |
| Spawn: Poison | 19448, poison, 12 per 3 s for 30 s | 4-12 s | Same spell, ~48 a tick | Matches |
| Poison Bolt Volley | 24099, instant, poison. 375-625 nature + 289-411 every 2 s for 10 s, stacks 3 | Everyone within 30 yd (radius index 10) of her. Troll phase: 15 s, then every 10-20 s | First 17.6-28.7 s, ~28-34 s apart; 18-68k raid damage a kill | Spell matches; **server casts it more often** |
| Drain Life | 24300, 7 s channel, 500 shadow a second, multiplier 25 | Victim. Troll phase: 30 s, then every 20-50 s. **Heals her 12,500 a tick, 87,500 a channel, 26% of her health** | 28.8-46.9 s. 26 heals averaging 12,081; the channel lasted 2.6 ticks on average because it was kicked (3 logged) or dispelled | Matches |
| Enlarge | 24109, magic, +50% physical damage, 60 s | **On herself**, from the first second, recast 10-20 s after it is gone | 16 casts, **all on Spawns of Mar'li**, never on her | **Server wrong, harder** |
| Spider form | 24084 | After 35 s of troll phase, then 35 s each. +35% melee, threat reset | First seen at 60-75 s (Corrosive Poison marks it) | **Server differs**: phase at 35 s |
| Enveloping Webs | 24110, instant, 10 yd (radius index 13) round her: root, silence, attack speed, 8 s. No dispel type | 5 s into spider form, then 10-20 s after each Charge. **Webbed players lose all threat** | 8-18 s after the change, 3-11 victims | Matches, but earlier |
| Charge | 22911, 8-25 yd, 2 s stun | 1 s after Webs, on the top of the threat list, so on whoever leads it outside the webs. **Then wipes threat** and attacks that player | No cast logged; her next swings are on a new, unwebbed player every time | Matches |
| Corrosive Poison | 24111, poison, 657-843 every 5 s for 30 s, **-5,000 armour** | Victim, 1 s into spider form, then 25-35 s | Same moment, on the tank | Matches |
| Poison Shock | 24112, 875-1,125 nature in front | **Not in the script** | 13 casts in 7 kills, ~950 a hit, every 10-13 s of spider form | **Missing, server easier** |
| Thrash | 3391, extra attacks | Every 10-20 s in both forms | Spider form only | Server slightly harder |
| Melee | 2.0 s | ~1,670 before armour, x1.5 Enlarged, x1.35 in spider form | 620 average, 850 crushing, on the tank | - |

Drain Life can be interrupted: `PreventionType` 1 and channel flag 0x4 are what
`Spell::EffectInterruptCast` tests, and her immunity mask leaves interrupts open. It is also dispel
type magic on its victim, so a priest can remove it.

Era fights used (all kills, Classic Era 2026):

| Report | Fight | Length | Raid size | Deaths | Raid damage on her per second |
|---|---|---|---|---|---|
| X1rfqZ2yRWQC8m6c | 12 | 50 s | 20 | 0 | 6,875 |
| d8LzxcPT1f6bnrGv | 14 | 79 s | 20 | 0 | 5,456 |
| g9cYDAKXzbBM2Z6C | 21 | 80 s | 20 | 1 | 5,263 |
| RfQgcJdkaA9NrKzX | 23 | 86 s | 20 | 3 | 4,045 |
| F6YVr2cDtmjLzP1C | 25 | 89 s | 20 | 1 | 3,892 |
| jQ1H9xJD7Tz4kNt3 | 24 | 90 s | 20 | 1 | 3,830 |
| XFb2Nr7t6D9zkf8a | 24 | 90 s | 20 | 1 | 3,950 |
| TLvq3zF2akCwxJGX | 26 | 93 s | 20 | 2 | 4,082 |
| tJw3vRzgcnWpZ81H | 54 | 98 s | 20 | 0 | 3,532 |

The older, longer kills in the rankings are archived and cannot be read, and the 100-200 s ones are
Season of Mastery, not Era.
