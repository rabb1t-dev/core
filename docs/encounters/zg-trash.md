# Zul'Gurub trash (map 309)

Status: server audited, strategy written; logic in progress. Not built, not pulled.

Covers every hostile non-boss creature spawned on map 309. The bosses, and the adds that belong to
their fights, have their own `zg-<boss>.md`.

## Identity

From `creature` and `creature_template` (newest patch row <= 10). Health is the class level value
(3,052 at 60, 3,144 at 61, 3,237 at 62) times the multiplier. Levels 60-62, rank 1 (elite) unless
marked. "Script" wins over EventAI when a creature has both (`CreatureAISelector.cpp` asks
`GetCreatureAI` first), so the `creature_ai_events` rows of those are dead data.

| Entry | Name | Spawns | Health | Damage mult | AI | Spell list | Mechanic immunities |
|---|---|---|---|---|---|---|---|
| 11365 | Zulian Panther | 53 | 21,400 | 5 | list | 113650 | none |
| 11368 | Bloodseeker Bat (not elite) | 42 | 5,300 | 1.25 | EventAI | - | none |
| 15043 | Zulian Crocolisk (water) | 41 | 9,200 | 4.05 | list | 150430 | none |
| 11353 | Gurubashi Blood Drinker | 35 | 18,300 | 9 | EventAI | 113530 | none |
| 11361 | Zulian Tiger | 35 | 9,200 | 4 | none | - | none |
| 11371 | Razzashi Serpent | 35 | 15,300 | 4 | list | 113710 | none |
| 11830 | Hakkari Priest | 34 | 21,400 | 5.05 | EventAI | 118300 | none |
| 14821 | Razzashi Raptor | 32 | 15,300 | 8 | EventAI | 148210 | none |
| 11350 | Gurubashi Axe Thrower | 31 | 21,400 | 4.05 | EventAI | 113500 | none |
| 14532 | Razzashi Venombrood | 31 | 12,200 | 5 | list | 145320 | none |
| 11374 | Hooktooth Frenzy (water) | 30 | 9,200 | 2.4 | list | 113740 | none |
| 14825 | Withered Mistress (undead) | 29 | 15,300 | 5 | list | 148250 | fear, horror |
| 11372 | Razzashi Adder | 27 | 15,300 | 4.2 | list | 113720 | none |
| 11356 | Gurubashi Champion | 25 | 31,400 | 7 | EventAI | 113560 | sleep, banish, shackle |
| 11357 | Son of Hakkar | 20 | 15,300 | 5 | EventAI | 113570 | none |
| 11352 | Gurubashi Berserker | 18 | 48,600 | 14 | **script** `npc_gurubashi_berserker` | 113520 (unused) | everything but taunt and bleed |
| 14882 | Atal'ai Mistress | 18 | 15,300 | 3.5 | EventAI | 148820 | none |
| 15111 | Mad Servant (demon) | 14 | 15,700 | 6 | EventAI | 151110 | none |
| 11339 | Hakkari Shadow Hunter | 14 | 31,400 | 6 | EventAI | 113390 | none |
| 11360 | Zulian Cub (not elite) | 12 | 3,100 | 1 | EventAI | - | none |
| 14750 | Gurubashi Bat Rider | 11 | 31,400 | 10 | **script** `npc_guru_bat_rider` | 147500 (unused) | stun, fear, silence, polymorph, sleep, snare, root |
| 11359 | Soulflayer | 10 | 44,000 | 12 | EventAI | 113590 | none |
| 11351 | Gurubashi Headhunter | 9 | 21,400 | 5 | EventAI | 113510 | none |
| 14883 | Voodoo Slave | 9 | 15,300 | 5 | list | 148830 | none |
| 14880 | Razzashi Skitterer (56-58) | 8 | ~4,200 | 2 | list | - | none |
| 11831 | Hakkari Witch Doctor | 7 | 30,500 | 6.05 | **script** `npc_hakkari_doctor` | - | none |
| 11340 | Hakkari Blood Priest | 7 | 18,900 | 6 | list | 113400 | none |
| 11370 | Razzashi Broodwidow | 7 | 31,400 | 10.25 | EventAI | 113700 | none |
| 11338 | Hakkari Shadowcaster | 4 | 31,400 | 8 | EventAI | 113380 | none |
| 11373 | Razzashi Cobra | 4 | 15,300 | 6 | list | 113730 | none (Venoxis's adds) |
| 15067 | Zulian Stalker | 1 | 22,000 | 5.15 | none | - | none |
| 11387-11391 | Tribal Speakers (not elite) | 1 each | 3,100 | 5 | EventAI | 1138x0 | none |

Critters, triggers (14758, 15091), Zanza (15042) and the Sacrificed Trolls (14826, Jin'do's pit)
are left out.

**Linking** (`creature_groups`, 105 groups, 464 members). `creature_linking` has no row for the map.
Flag bits: 1 moves in formation, 2 aggro together, 4 evade together, 8 respawn together. Most packs
are 2 or 14, so touching one brings all. Flag 1 alone (the Soulflayer with two Sons, the Withered
Mistress foursomes) moves together **without** linked aggro; those come through call for help (5
yards) instead, usually all of them. Detection is 20 yards for everything.

**Patrols that matter:** nine Gurubashi Berserkers walk paths, between them covering the serpent
approach, the Venoxis terrace, the tiger slope, the ramp to Mandokir, his plaza, and the bat
plateau. Seven groups of Soulflayers with Sons walk the ring round Hakkar's altar. Two foursomes of
Withered Mistresses walk between Jin'do's packs. Another eleven Berserkers stand still round the
altar's base.

## Packs, by area

Positions are pack centres. Bosses can be done in several orders; this is the usual one.

| Area | Packs |
|---|---|
| Entrance steps (-11,900 -1,320 78) | Pairs of Axe Throwers; pairs and trios of Serpents and Adders; Axe Thrower + Priest at (-11,871 -1,417) and (-11,829 -1,320) |
| Bat plateau, to Jeklik (-12,000 -1,475 80 up to -12,220 -1,450 130) | Bat Rider with 2-4 Bats (11 riders in all); Headhunters with a Witch Doctor; a Berserker patrol; the largest cluster has 12 Bats and 5 Riders inside a few yards of each other |
| Serpent terrace, to Venoxis (-11,985 -1,700 32) | 4-7 Serpents and Adders with an Axe Thrower and a Priest; the Sandfury Speaker; crocolisks in the water on the way |
| Spider cave, to Mar'li (-12,300 -1,650 131) | Four packs of 8 Venombroods with 2 Broodwidows, a Skitterer and a Shadowcaster, 9-12 mobs each. Everything still alive in the cave joins Mar'li when she is pulled (`instance_zulgurub.cpp`) |
| Mandokir's plaza (-12,250 -1,900 131) | Six raptor packs of 6; Champions in fours; Champions with a Blood Drinker and a Priest; **four Blood Drinkers with two Priests** at (-12,269 -1,862) and four Drinkers at (-12,350 -1,844); a Berserker patrol |
| Tiger slope, to Thekal (-11,700 -1,930 57) | 3-6 Tigers with 1-3 Axe Throwers, some with Cubs; one pack of 10 |
| Mad Servants (-11,880 -1,875 63) | 3-4 Servants with a Blood Priest, or four alone: the Edge of Madness |
| Panther temple, to Arlokk (-11,520 -1,630, floors at 49, 60 and 71) | Four Panthers with two Shadow Hunters or two Blood Drinkers |
| Jin'do's hollow (-11,570 -1,280 78) | Five packs of about ten: 4 Withered Mistresses, 3-4 Atal'ai Mistresses, 2-3 Voodoo Slaves; two Withered patrols |
| Hakkar's altar (-11,790 -1,650) | Soulflayer patrols, static Berserkers, Sons with Blood Priests and Champions, and a linked group of 12 on the top (4 Soulflayers, 4 Priests, 2 Blood Priests, 2 Champions) |

## Mechanics

Server values are from the script, or the spell list and events, and the newest `spell_template` row
at or below build 5875; radius, duration and cast time come from the 5875 DBCs. "Era" is measured
from the reports below.

| Mob | What it does | Server | Classic Era | Verdict |
|---|---|---|---|---|
| Blood Drinker | Blood Leech 24437, instant health leech, every enemy within **20 yd** | 263-337 shadow each, heals the caster by the same per target; first at 5-10 s, then every 5-10 s | 5-16 s apart (median 8, 136 gaps). **Median 12 victims a cast, up to 18.** 280 a hit, 234 healed a victim | matches |
| Blood Drinker | Drain Life 24435 on an ally below 50% | drains an ally of its own | cast 60 times in 5 reports | matches |
| Bat Rider | Unstable Concoction 24024: 3 s cast, 4,375-5,625 fire within **10 yd**, kills the rider | script: below **40%**, once. Stun, silence and fear immune, so it cannot be stopped | begins at 13-31% on last logged health; 5,167 average, 37 hits, **27 deaths**. In the five fights read in full the raid killed the rider 0.3-2.1 s into the cast | matches |
| Bat Rider | Demoralizing Shout 23511, Battle Command 5115, Infected Bite 16128, Thrash 3391 | script | seen | matches |
| Berserker | Knock Away 11130, 10 yd, weapon damage +30 and a knockback | every 10 s, and the script **zeroes its whole threat list** | hits about 8 players a cast for ~930-1,290 | matches; the threat wipe cannot be read from a log |
| Berserker | Intimidating Roar 16508, 8 yd fear, 8 s | first 15 s, then 25-30 s; **zeroes threat** | seen, 24 fears in 3 casts | matches |
| Berserker | Thunderclap 15588, 10 yd | 5 s, then 14-16 s | seen | matches |
| Berserker | Enrage 8269 | below 50% | applied at 33-50% of its health, six times | matches the script. The unused EventAI row says 30% and is wrong |
| Hakkari Priest | Psychic Scream 13704, 8 yd fear, 6 s | first 8 s, then 20-27 s, 80% | 29-36 s apart | server a little faster |
| Hakkari Priest | Heal 22883, 1,760-2,040, 3.5 s cast | on itself below 50%, every 25 s | begun with the caster at up to ~80%: it heals its pack | server easier |
| Hakkari Priest | Anti-Magic Shield 24021 (8 s magic immunity), Cleanse Nova 24022 | 16-18 s; 30-33 s | 21-31 s; 20-29 s | close |
| Hakkari Blood Priest | Drain Life 24618 on its victim, 300 a second for 5 s, channelled, magic; Blood Funnel 24617 heals an ally; Dispel Magic | list | seen, often interrupted | matches |
| Withered Mistress | Curse of Blood 24673, 15 yd: **+500 damage from every physical hit**, 10 min, curse; Veil of Shadow 24674, healing taken -75%, curse; Unholy Frenzy; Dispel Magic | 5-15 s; 12-17 s; 20-25 s | 100 curses in the fights read | matches |
| Atal'ai Mistress | Pummel 15615 on a casting victim, Snap Kick 24671 | list | seen | matches |
| Voodoo Slave | Shadow Bolt 24668 (638-862), Rain of Fire 24669 (500 every 2 s, 8 yd, 10 s, on the floor), Curse of the Elements, two Corrupted Infernals 23426 | infernals instant | infernal cast is spell 24670 and gets interrupted | infernal cast differs, small |
| Soulflayer | Fear 22678, 1.5 s cast, 20 yd, on its victim, magic | 7 s, then **every 7-8 s** | 15 casts begun, 5 finished | matches |
| Soulflayer | Soul Tap 24619: mana burn and silence, only on a victim that is casting; Thrash; Frenzy at 20% | list | seen | matches |
| Son of Hakkar | Knockdown 16790; on death a Poisonous Cloud that puts Poisonous Blood 24321 (100 nature per 3 s, 90 s, poison) on everyone within 8 yd | EventAI | seen | matches. **The Hakkar fight needs this poison; nothing here may avoid it** |
| Shadow Hunter | Volley 22908, 300 a second for 6 s in 8 yd, on the floor; Wyvern Sting (12 s stun, poison); Multi-Shot | list and events | 301 a tick | matches |
| Shadowcaster | Shadow Bolt Volley 20741, 30 yd, 255-345; Mana Burn 22947 | 3-7 s, then 10-20 s | seen | matches |
| Axe Thrower | Axe Flurry 24018: thrown axes at random players, ~820 and a 2 s stun; Throw 16075; Enrage at 25% | 5 s, then 15-18 s | 5 deaths | matches |
| Headhunter | Whirling Trip 24048, 10 yd stun for 2 s; Mortal Strike; Impale | 5 s, then 7-8 s | 55 trips | matches |
| Champion | Berserker Charge 22886 on a random player out of melee; Shield Slam stun; Battle Shout; Strike | list | seen | matches |
| Raptor | Infected Bite 24339, 250 per 10 s and +100 physical damage taken, disease; Enrage at 30% | list and events | enrage at 8-25% | matches |
| Adder | Venom Spit 24011, 2 s cast, 10 yd cone at a random player, 525-875 nature and a poison | 5-9 s, then 12-18 s | 293 average, 3,211 hits, 5 deaths | matches |
| Serpent | Tranquilizing Poison 24002/24003 (slow, attack speed, mana leech, poison), Pierce Armor | list | seen | matches |
| Witch Doctor | Hex 24053 (polymorph-like, 5 s, magic) and Shadow Shock on the farthest player 10-20 yd away; toads | script | Hex every 2.5-6 s | server slower: 20-40 s |
| Witch Doctor | On death a Voodoo Spirit (cannot be attacked) crawls after its killer and bursts, Spirit Burst 24050: 525-675 shadow within 10 yd | script | 562 average | matches |
| Mad Servant | Fireball 24611, Flamestrike 24612 (1,157-1,343 on a random player, 2 s cast) | 3-8 s; 7-10 s | seen, interrupted | matches |
| Mad Servant | On death a Portal of Madness 15141, untargetable, which calls two Mad Voidwalkers 11 s later (Consuming Shadows 24615, 400 in 5 yd) | EventAI | 8 deaths to the voidwalkers | matches |
| Broodwidow | Web Spin 24600 (7 s stun, second on threat); on death **five Skitterers** | EventAI | seen | matches |
| Venombrood | Intoxicating Venom 24596 | list | seen | matches |
| Panther | Ravage 24333 (2 s stun), Rake | list | seen | matches |
| Bloodseeker Bat | Charge on aggro | EventAI | seen | matches |
| Crocolisk, Frenzy | Tendon Rip, Rend, Pierce Armor, in the water only | list | seen | matches |

**Era sample.** Damage and death tables with bosses filtered out, from 13 reports (10 of them
Zul'Gurub only); of their trash deaths, 154 were traced to a Zul'Gurub mob by the last hit:

| Killer | Deaths |
|---|---|
| Blood Drinker (28 melee, 18 Blood Leech) | 46 |
| Bat Rider, Unstable Concoction | 27 |
| Atal'ai Mistress 13, Withered Mistress 9 | 22 |
| Gurubashi Berserker | 10 |
| Raptor | 7 |
| Hakkari Priest 6, Adder 6 | 12 |
| Axe Thrower | 5 |
| Mad Voidwalker | 7 |

Trash fights read event by event: GCBcLbH2NYM6hf3p 34, 35, 45, 52; CaL6FRp8qx1vGzM7 1, 36, 39, 64;
b7JF8fAndzVGWjQx 15, 36, 55, 66; dQCfmxX7DBrtkzTn 10, 26, 75; XYkPzdvyHKrh2w4A 22, 35. Most of the
older reports on WarcraftLogs are archived and refuse a fetch, so guild type was not filtered as
the skill asks: these are ordinary raids by their length (30-45 minutes of trash), not chosen casual
ones.

Period write-ups were not searched for trash. Every verdict above rests on the server data and Era.
