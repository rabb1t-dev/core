# The Edge of Madness (Zul'Gurub): Gri'lek, Hazza'rah, Renataki, Wushoolay

Status: server audited; strategy and logic in progress.

One of four bosses, chosen by the calendar, summoned at the Brazier of Madness.

## Identity

| Entry | Name | Rank | Level | Health | AI / script | Spell list | Notes |
|---|---|---|---|---|---|---|---|
| 15082 | Gri'lek | 3 | 63 | 333,100 | EventAI, no C++ script | 150820 | Melee 127.7 x 22.5 = ~2,870 per 2.5 s before armour. `immunity_flags` 10: **immune to taunt** (2) and to slowed casting (8) |
| 15083 | Hazza'rah | 3 | 63 | 266,500 | EventAI, no C++ script | 150830 | Melee 118.8 x 22.5 = ~2,670 per 2.5 s |
| 15084 | Renataki | 3 | 63 | 333,100 | `boss_renataki` | none (0) | Melee 127.7 x 15.05 = ~1,920 per 1.5 s, plus Thrash. Can be taunted |
| 15085 | Wushoolay | 3 | 63 | 293,150 | EventAI, no C++ script | 150850 | Melee ~2,670 per 2.5 s. `mechanic_immune_mask` 650854235 adds **interrupt immunity**, which the other three do not have |
| 15163 | Nightmare Illusion | 0 | 60 | ~460 (3,052 x 0.15) | EventAI | none | Hazza'rah's summon. Melee 120.9 x 51.95 = **~6,280 per 3.0 s**. Runs at 0.714 (5 yd/s, slower than a player). Immune to fear |

- **Spawn:** none of the four has a `creature` row. Brazier of Madness, gameobject 180327, at (-11887.1, -1889.8, 63.5) on map 309. Its `gameobject_scripts` summon the boss 19 s after it is used, at **(-11901.3, -1906.5, 65.4)**, 21 yards away, for 900,000 ms (despawn type 1: 15 minutes out of combat, or when the corpse goes). The brazier respawns after 7,200 s.
- **Which one:** four brazier spawns on the same spot, each tied to a game event (`game_event_gameobject`), and each guid's script summons its own boss. The events are 14 days long on a 56-day cycle.

| Event | Boss | Brazier guid |
|---|---|---|
| 29 | Gri'lek | 28704 |
| 30 | Hazza'rah | 21608 |
| 31 | Renataki | 21609 |
| 32 | Wushoolay | 21610 |

- **Active on 2026-12-27: event 31, Renataki** (`.event list`). By the table's start times Wushoolay follows on 2026-12-28 at 20:00.
- The instance script's own boss choice (`GenerateRandomBoss`, `SpawnRandomBoss`) is dead code: `SpawnRandomBoss` returns before it summons. It neither helps nor harms.
- **Key:** the brazier's lock (1619) is opened by Gurubashi Mojo Madness (item 19931, spell 24264). Alchemy makes three for Blood of Heroes, Massive Mojo, 6 Powerful Mojo and a Black Lotus (spell 24266), learned from the Tablet of Madness in the same room. **Nobody in the characters database has alchemy at 250 or above, the recipe, or the item.**
- **Neighbours:** two Hakkari Blood Priests and nine Mad Servants stand within 25 yards of the brazier. The room has to be cleared first.

## Mechanics

Server values from the spell lists, EventAI and the newest `spell_template` row at or below build 5875. Era values are ranges over the fights listed below.

### Gri'lek

| Mechanic | Spell (id, effect) | Server | Classic Era | Verdict |
|---|---|---|---|---|
| Avatar | 24646: +500% damage, -75% speed, 15 s. With it 24647, a 2 s self stun, and a full threat wipe | First 24-28 s, **then every 24-28 s** | First 16-26 s, then every 42-49 s | **Server differs:** almost twice as often, so 15 s of every 26 instead of 15 of 45 |
| Entangling Roots | 24648: root and 219-281 nature per 3 s, 10 s, dispel type magic, 30 yd, on his victim | 10-15 s, then every 10-15 s | First 10-23 s, then every 11-26 s | Server more often |
| Ground Tremor | 6524: 2 s stun, 20 yd round him | Every 18-20 s | First 13-15 s, then every 13-24 s | Matches |
| Sweeping Strikes | 18765 | **Not cast** | First 12-34 s, then every 29-38 s | Server easier |

### Hazza'rah

| Mechanic | Spell (id, effect) | Server | Classic Era | Verdict |
|---|---|---|---|---|
| Sleep | 24664: stun aura, mechanic sleep, 6 s, 100 yd (radius index 12), broken by damage, **not dispellable** | First 12-15 s, then every 17-33 s | First 10-17 s, then every 23-38 s | Matches, a little more often |
| Nightmare Illusions | 24728, 24681, 24729: three summons, 20 yd out | First 20-25 s, then every 20-25 s | First 16-18 s, then every 16-37 s | Matches |
| Chain Burn | 24684: burns 1,313-1,687 mana, half of it as damage, 3 targets, from his victim | Every 20-26 s | First 18-32 s, then every 12-34 s | Matches |
| Earth Shock | 24685: 1,094-1,406 nature and an interrupt, on his victim | Every 9-15 s | First 7-15 s, then every 6-35 s | Matches |

### Renataki

| Mechanic | Spell (id, effect) | Server | Classic Era | Verdict |
|---|---|---|---|---|
| Vanish | Scripted (`EnterVanish`): invisible, unselectable, threat to zero, 20 s | First 28-32 s, then 30-42 s after he is back | First 31 s, then every 35-43 s | To be measured: how long he stays away |
| Ambush | 24337: weapon damage +300, from behind, on a random attacker | As the vanish ends; he then attacks that player | To be measured | |
| Thousand Blades | 24649: 1,094-1,406 physical | On his victim only, 4-8 s, then every 7-12 s | First 11-15 s, then every 17-35 s | Server more often. Targets to be measured |
| Gouge | 24698: 4 s stun, 8 yd round him, broken by damage | Every 9-11 s | First 11-15 s, then every 13-17 s | Server more often |
| Thrash | 3391: 2 extra attacks | One swing in three | About every 5 s | Matches |
| Threat drop | Script: his victim's threat -50% and a swing to a random other player | 15-25 s, then every 7-20 s | To be measured | |
| Enrage | 8269 under 30%: +60% attack speed, +50 damage | Same | Once, late in every kill | Matches |

### Wushoolay

| Mechanic | Spell (id, effect) | Server | Classic Era | Verdict |
|---|---|---|---|---|
| Lightning Cloud | 24683: DynamicObject, 10 yd, 15 s, 463-537 at once and 875-1,125 per 5 s, laid under his victim | Every 12-15 s | First 13-24 s, then every 11-32 s | Matches |
| Forked Lightning | 24682: 1,157-1,343 nature, 120 degree cone (`spell_cone`), 100 yd | Every 7-11 s | First 9-22 s, then every 7-39 s | Matches, more often |
| Chain Lightning | 24680: 1.5 s cast, 875-1,125 nature, 10 targets, on a random player who is not top on threat | Every 15-19 s | First 15-21 s, then every 22-37 s | Matches, more often |

Era fights used (Classic Era zone 2003, 13-20 players, kills only; many older reports are archived and refuse their events):

| Boss | Report, fight, length |
|---|---|
| Gri'lek | CDTpv2qYN4FAc7bd 30 (113 s), 3DMFLpZaW4J6XHRC 96 (112 s), 7w1Bftp2WzT8mLxh 80 (131 s), xZN3frhTKR6ntCXw 16 (102 s) |
| Hazza'rah | nzTCp27PFrfDqWbG 97 (102 s), QGRK9LvpqBAchtaT 14 (159 s), hVkgCMRt9HxXBfwL 26 (106 s), dLbTXJDmPr6nCVtq 72 (95 s) |
| Renataki | F6YVr2cDtmjLzP1C 37 (98 s), tJw3vRzgcnWpZ81H 37 (116 s), N4P2pR8zxbw7GyZf 41 (92 s), yTJRLfHAbP8YNa2x 21 (85 s) |
| Wushoolay | akTLJVKRXnpcHYWv 7 (76 s), 8JdkTgGrM4tpLZKc 47 (70 s) |

Sources:

- https://us.millenium.gg/guide/6831.html?page=9 (2019 Classic guide, read in full): kite Gri'lek while he is powered up; the illusions die in one hit; Renataki backstabs a random target after each vanish; the tank holds Wushoolay away from the raid.
- Search extracts only, the pages themselves refused the fetch: https://wowwiki.fandom.com/wiki/Gri%27lek_(original) (a priest assigned to dispel roots from Gri'lek's target; from patch 1.10.2 he does not fixate while enraged), https://wowwiki-archive.fandom.com/wiki/Hazza'rah_(original) (one Multi-Shot or Fire Blast kills an illusion; three hunters or mages assigned), https://www.toxicgaming.us/forums/topic/edge-off-madness/ (illusions hit for about 5,000 with about 500 health), https://www.wowhead.com/classic/guide/edge-of-madness-zul-gurub-strategy (everyone runs from Gri'lek during Avatar).
