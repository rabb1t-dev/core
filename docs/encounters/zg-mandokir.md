# Bloodlord Mandokir and Ohgan (Zul'Gurub, map 309)

Status: server audited, strategy chosen; logic in progress.

## Identity

| Entry | Name | Rank | Level | Health | AI / script | Spell list | Notes |
|---|---|---|---|---|---|---|---|
| 11382 | Bloodlord Mandokir | 3 | 63 | 466,340 (3,331 x 140) | `boss_mandokir` | 0, all in the script | 127.7 x 21.25 = ~2,714 a swing before armour, every 2.5 s. Armour 3,625. Resists 15 in every school. Run speed 2.14 |
| 14988 | Ohgan | 3 | 60 | 91,560 (3,052 x 30) | `mob_ohgan` | 0, all in the script | 120.9 x 13.6 = ~1,644 a swing before armour, every 1.6 s. Armour 3,813 |
| 11391 | Vilebranch Speaker | 0 from patch 9 | 61 | 3,144 | EventAI | 113910: Demoralizing Shout 13730, Cleave 15663 | Killing him starts the encounter |
| 15117 | Chained Spirit | 0 | 60 | 3,052 | `mob_chained_spirit` | 0 | Friendly (faction 35). 19 of them, summoned on the pull |

- Script: `src/scripts/eastern_kingdoms/stranglethorn_vale/zulgurub/boss_mandokir.cpp`. `TYPE_OHGAN` in `instance_zulgurub.cpp` records the raptor.
- Spawn: Mandokir guid 49286 at (-12167.8, -1927.3, 153.7), on the platform, respawn 259,200 s. Speaker guid 49288 at (-12196.3, -1948.4, 130.4), at the foot of the stairs, respawn 7,200 s. No `creature_linking` rows.
- **How it starts.** While the Speaker lives, Mandokir is pacified, unselectable and immune to players. When the Speaker dies those flags go, his home moves to (-12195, -1948, 130), and he runs there and attacks the first player he sees within 40 yards. There is no quiet moment between the two: **killing the Speaker is the pull.**
- Ohgan is summoned on Mandokir's first update in combat and attacks Mandokir's victim, so both arrive on the same person.
- **After a wipe** with the Speaker dead, Mandokir waits at the foot of the stairs and takes anyone he sees within 40 yards.

## Mechanics

Server values from the script and the newest `spell_template` row at or below build 5875. Era values are 10th percentile / median / 90th over 12 kills.

| Mechanic | Spell (id, effect) | Server | Classic Era | Period sources | Verdict |
|---|---|---|---|---|---|
| Threatening Gaze | 24314, 2 s cast, 6 s dummy aura, 100 yd, ignores line of sight | First at 33 s, then every 20 s. Random player except whoever is top of his threat list. When the aura ends the watched player is killed if their threat **on Mandokir** rose at all, or if they moved more than 2 yd | First 0.9 / 14.9 / 23 s, repeat 12.9 / 16.2 / 34 s. 62 gazes, 9 killed. Ten of the 62 moved 8 to 27 yd and seven of those lived. Players with one or two DoT ticks and no direct damage mostly lived; several who landed heals lived | wiki: "If the player takes any action while watched". Period comments: do nothing that creates threat; "You may move, you may jump" | **Server differs:** later and rarer, but it kills for moving and for any DoT, HoT or heal threat |
| Guillotine | 24315 charge, then 24316 | Killed outright (`DoKillUnit`) whatever the spell does. The victim's threat is first set to the main tank's plus 2,000 | 24316 lands as the aura ends, 3,594 to 5,824 after mitigation, sometimes fully avoided | wiki: ~15,000 physical | Server harsher |
| Charge | 24408, weapon damage +75, 2 s stun | First at 15 s, then every 30-35 s, on the **farthest** unit 8 to 40 yd off, pushed back 9 s by a Gaze. No threat change | First 20.6 / 40 / 71 s, repeat 32 / 40 / 55 s. In 11 of 18 charges the next swing landed on someone other than the tank | wiki: wipes his threat. Comments: "this charge reduces his aggro on the MT"; goes to the farthest | **Server easier:** no threat loss |
| Intimidating Shout | 19134, triggers 29544 (stun) on the target, fear and slow on enemies within 8 yd (radius index 14), 8 s | Once after each Charge, when he is within 4 yd of the charged player | 0 to 2 victims a kill | wiki: fears all nearby for 6 s | Matches |
| Whirlwind | 13736, triggers 15589 at 2 s: weapon damage +300, 8 yd | First at 20 s, then every 18 s, not during a Gaze | First 9 / 20.5 / 29 s, repeat 19 / 26 / 32 s. 4 to 9 players hit, ~1,450 each, 2,499 at most | wiki: ~2,500 in melee range | Matches, a little more often |
| Mortal Strike | 16856, weapon +200, healing -50%, 5 s | On his victim under 50% health, at most every 15 s | Repeat 21 / 26 / 45 s | wiki: 200% weapon damage | Matches |
| Overpower | 24407 | In the enum, never cast | 20 repeats seen, ~800 each | wiki: on each dodge | **Missing on the server** (easier) |
| Enrage | 24318: +50% damage, +65% attack speed, 90 s | When Ohgan dies while he fights | Two of 12 kills | wiki: the same numbers, 1.5 min | Matches |
| Level Up | 24312: +20% damage, +10% size, stacks | On **every** player kill, his or Ohgan's, plus one real level | Not in the logs | wiki: every 3 kills | **Server harsher** (one source) |
| Sunder Armor (Ohgan) | 24317: -1,000 armour, 20 stacks, 20 s | 5 s, then every 10-15 s | Repeat 6.5 / 9.7 / 19.5 s | wiki: the same | Matches |
| Thrash (Ohgan) | 3391: two extra attacks | Every 5-9 s | Repeat 13 / 17 / 29 s | wiki: 2 extra attacks | **Server harsher:** about twice as often |
| Execute (Ohgan) | 7160 | On his victim under 20% health, every 10 s | None seen | wiki lists it under Mandokir | Accepted |
| Chained Spirits | 24341, revive | The nearest free spirit walks to the corpse, waits 2.5 s and offers the resurrection. One use each | 0 to 6 a kill | wiki: back at full health and mana, a limited number | Matches |

**What "threat rose" covers on this server** (`CheckWatchedPlayer` compares his threat list, not actions): damage of any kind including DoT ticks (`Unit::DealDamage`), heals and HoT ticks through the healed player's attackers (`HostileRefManager::threatAssist`), non-mana energize ticks, and the flat threat of shouts and buffs (`Spell::HandleThreatSpells`). Mana ticks make none. Pets and totems hold threat of their own.

**A softness.** If the watched player dies during the Gaze, `m_uiWatchTarget` is not cleared until they are resurrected, and he casts no Gaze, Charge or Whirlwind until then.

Era fights used (all kills, 20-player):

| Report | Fight | Length | Deaths |
|---|---|---|---|
| F6YVr2cDtmjLzP1C | 33 | 116 s | 0 |
| fqYpB6mRHWNJFzw7 | 60 | 87 s | 0 |
| b7JF8fAndzVGWjQx | 40 | 137 s | 2 |
| d8LzxcPT1f6bnrGv | 20 | 160 s | 3 |
| RvyGcpb64gXF83Dq | 60 | 93 s | 2 |
| hgdn6k1LfQqMAZ9F | 16 | 102 s | 3 |
| 9K14XGVQhajydRv8 | 13 | 89 s | 0 |
| dfnX7Dq8RPpCcLgV | 12 | 107 s | 4 |
| 7W4VfZwamqjgAr3v | 103 | 92 s | 0 |
| Wk8FJTQ2hfBq6y3Z | 24 | 106 s | 2 |
| FkjRZy6GAc4gMXP3 | 40 | 107 s | 1 |
| BrkaP7whp1Q2GLN3 | 19 | 124 s | 0 |

No wipe was read: the rankings only list kills, and most older reports are archived.

Sources:

- https://warcraft.wiki.gg/wiki/Bloodlord_Mandokir_(Classic) -- abilities, both kill orders.
- https://www.wowhead.com/classic/npc=11382/bloodlord-mandokir -- comments from 2005-2006: Gaze rules, charge goes to the farthest, kill order, spirits.
- https://www.wowhead.com/classic/spell=24314/threatening-gaze -- 2 s cast, 6 s, 100 yd, ignores line of sight.
- DBM-Vanilla `VanillaZG/Bloodlord.lua` and BigWigs_Classic `ZulGurub_Classic/Mandokir.lua` -- neither has timers; DBM's Gaze warning is "stopcast", not "stop moving", and is read from his yell because that is 1.5 to 2 s ahead of the aura.

## Strategy

**Vanilla** raids split. Better geared ones held Ohgan on an off-tank and killed Mandokir first, so the Enrage never happened; weaker ones killed Ohgan at once, put every heal on the main tank for 90 s and then fought Mandokir alone. Everyone agreed on the rest: stop dead when watched, keep the raid just outside Whirlwind so a charge does not run far, and do not feed him kills.

**Era** raids kill Mandokir first: Ohgan was still alive at the end of at least 10 of the 12 kills, on a tank of his own for nearly every swing.

**Ours: Mandokir first, Ohgan held.** The Enrage is x2.5 damage for 90 s against a tank whose healing Mortal Strike halves.
