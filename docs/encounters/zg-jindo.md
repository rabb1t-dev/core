# Jin'do the Hexxer (Zul'Gurub, map 309)

Status: server audited; bot logic live. Two wipes on 2026-12-28, best 28 percent; see Pulls.

## Identity

| Entry | Name | Rank | Level | Health | AI / script | Spell list | Notes |
|---|---|---|---|---|---|---|---|
| 11380 | Jin'do the Hexxer | 3 (world boss) | 63 | 319,800 (class 2 base 2,665 x 120) | `boss_jindo` | 0 | Melee ~2,025 per 2.0 s swing before armour (118.8 x 17.05). Resists 15 all. Detection 20 yd. `mechanic_immune_mask` 650854235 |
| 14986 | Shade of Jin'do | 0 (patch 8+) | 57-60 | ~1,400-1,526 | `mob_shade_of_jindo` | 0 | Invisible (24307, invisibility type 2, level 1000). Only damage from a caster carrying Delusions counts |
| 14987 | Powerful Healing Ward | 0 | 60 | 1,000 (spell value) | TotemAI | 0 | Casts 24310: 24311 every 3 s, 10,000 healing on Jin'do only (`spell_script_target`) |
| 15112 | Brain Wash Totem | 0 | 60 | 4,000 (spell value) | `mob_brain_wash` | 0 | Avoidance aura 23198. Channels 24261 on one player |
| 14826 | Sacrificed Troll | 0 | 60 | 763 | none | 0 | Ten permanent spawns in the pit, guids 49078-49087, respawn 10 s, detection 18 yd |

- Script: `src/scripts/eastern_kingdoms/stranglethorn_vale/zulgurub/boss_jindo.cpp`. `instance_zulgurub.cpp` only stores his guid and encounter state.
- Spawn: guid 49655, (-11515.8, -1275.5, 79.7), facing west, no movement. Respawn 259,200 s.
- No creature linking. Ten level 60 elites (4075-coded rats aside: 14825 Withered Mistress x4, 14882 Atal'ai Mistress x4, 14883 Voodoo Slave x2) stand 8-20 yards in front of him, and four more Withered Mistresses at 29-33 yards, one of them patrolling. All must be dead before he is pulled.
- The pit: Banish lands at (-11582.9, -1251.2, 90) and drops to the floor at 77.6, 71 yards west of his spawn. More packs stand 95-100 yards from him on the far side of the pit.

## Mechanics

Timers: server from the script; Era as 10th / 50th / 90th percentile over the ten fights below.

| Mechanic | Spell (id, effect) | Server | Classic Era | Period sources | Verdict |
|---|---|---|---|---|---|
| Melee | | ~2,025 a swing, 2.0 s | 701 average after armour and avoidance, 3,071 max | | matches |
| Brain Wash Totem | 24262 summons 15112; 24261 charm (aura 6, no dispel type, no mechanic, no duration, channelled) | First 10-20 s, then 10-30 s. **The totem kills itself on its first update** (see defects), so nobody is ever charmed | First 12.6 / 18.1 / 29.1, gap 12.9 / 14.5 / 25.8. 67 charms from 64 totems; the charm lasts 1.6 / 3.3 / 6.6 s, until the totem dies | TenTonHammer 2005: "just over 4000 health", sheep the controlled player while the totem dies | **server wrong, easier** |
| Powerful Healing Ward | 24309 summons 14987; 24311 heals 10,000 | First 20-30 s, then 20-30 s, none while one stands | First 22.4 / 25.9 / 35.6, gap 21.0 / 24.3 / 30.7. Only 18 heals landed in ten fights: most wards die before their first tick | TenTonHammer: "just over 1000 hp", first priority | matches |
| Hex | 17172, magic, confuse + transform, 5 s, 20 yd | On his victim. First 20-50 s, then 20-60 s. Victim's threat goes to zero and comes back when the aura ends | First 22.6 / 40.4 / 75.9, gap 22.5 / 48.4 / 58.3. Lasts 1.6 / 2.7 / 5.0 s (dispelled) | Dispel at once; tanks swap | matches |
| Delusions of Jin'do | 24306, curse, 175-225 shadow every 2 s and invisibility detection 9,999+ of type 2, 20 s | Random player. First 3-6 s, then 3-9 s | First 3.4 / 6.2 / 11.4, gap 3.2 / 4.9 / 11.3. Lasts 13.0 / 20.0 / 20.0 s: raids leave it on | Three of four sources: do **not** decurse, the carrier is who can kill the shades | matches |
| Shade of Jin'do | 24308 summons 14986 (duration index 26, 240 s, and only counted down out of combat); 24458 Shadow Shock 602-698 shadow, instant | Every 7-8 s, on the last player cursed. Shocks its victim every 2 s | 7-25 a fight, one per ~8 s. A shade nobody kills stays (one lasted 142 s). Shock 568 average, 49-412 raid damage a second: the raids that killed them quickly took a sixth of what the slow ones did | ~1,500 health; carriers kill them at once | matches |
| Banish | 24466, teleport to the pit | Random player. First 15-30 s, then 15-35 s | First 22.4 / 24.2 / 45.0, gap 16.2 / 25.9 / 62.9 | "Run back immediately"; a mage kills the skeletons | matches (server slightly more often) |
| Sacrificed Trolls | melee | Ten, 763 health, respawn 10 s | 72 a hit average, 27-61 raid damage a second | Respawn ~20 s (TenTonHammer) | matches |

Era fights used (WarcraftLogs encounter 50792):

| Report | Fight | Kill | Length | Raid deaths |
|---|---|---|---|---|
| fqYpB6mRHWNJFzw7 | 91 | yes | 115 s | 5 |
| dQCfmxX7DBrtkzTn | 68 | yes | 103 s | 0 |
| 4vgTMBJNFfCRmZrp | 109 | yes | 120 s | 3 |
| cdHJAMVGYxXPB8FT | 76 | yes | 132 s | 2 |
| GCBcLbH2NYM6hf3p | 59 | **wipe at 20%** | 208 s | 17 |
| GCBcLbH2NYM6hf3p | 62 | yes | 120 s | 2 |
| b7JF8fAndzVGWjQx | 63 | yes | 84 s | 0 |
| d8LzxcPT1f6bnrGv | 48 | yes | 66 s | 0 |
| ZtYragmVT2XzWcJp | 90 | yes | 101 s | 3 |
| t73KYzWbXrDm4GxH | 47 | yes | 123 s | 4 |

Raid damage taken 556-1,141 a second in all: his melee 201-511, Delusions 153-366, Shadow Shock 49-412, trolls 27-61.

Sources:

- https://www.tentonhammer.com/guides/zul-gurrub-boss-guide-boss-7-jin-do-the-hexxer (28 Sep 2005): totem and shade health, ward first, sheep the controlled, a mage on pit duty.
- https://us.millenium.gg/guide/6831.html?page=8 (Apr 2020): clear the room first; do not remove the curse from the damage dealers; dispel Hex quickly.
- https://www.thecomfywizard.com/posts/wow-classic-zg-quick-guide: kill totems at once, run back from the pit, carriers kill shades, dispel after the shades are dead.
- https://wow-anniversary.fi/en/zul-gurub/ (Aug 2026): ward > brain wash totem > shades > Jin'do; tank him in the centre.
- Wowhead's guide body, Icy Veins and the wiki pages could not be read.

## Server defects and decisions

| Defect | Evidence | User decision | Commit |
|---|---|---|---|
| ~~Brain Wash Totem dies the instant it is summoned~~ | Wrong, read from the code and disproved by the first pulls: on 2026-12-28 twelve totems charmed twelve times, 1.3 to 9 s each, until they were killed | no change needed | |

Two smaller points, neither needing a change: Shadow Shock and Delusions are ordinary shadow damage,
so Shadow Protection helps; and Banish leaves a bot at z 90, twelve yards above the floor, because
nothing falls without a client (the bot code puts it on the floor).

## Strategy

**Vanilla and Era agree.** Clear the ten elites in front of him and the four behind them. Tank him
near where he stands. Kill the Powerful Healing Ward first and the Brain Wash Totem second, the
moment either appears. Leave Delusions on the damage dealers, because only its carriers can see or
hurt the shades, and have the carriers kill every shade at once. Dispel Hex off the tank; a second
tank stays next on his threat list. Anyone Banished runs straight back: in the ten Era fights they
were 20 yards out of the pit in 5-6 s (median) and back in the fight in 9-10 s.

**What separates a clean kill from a wipe is the shades.** They do not expire in combat. The Era raid
that kept up best took 49 Shadow Shock damage a second and the worst 412, and the one
wipe in the sample ended at 208 s with 17 dead.

**Where.** Fight him at his spawn (-11515.8, -1275.5, 79.7). The raid waits about 36 yards west, near
(-11551, -1281, 78), 44 yards from the pit. Paths were measured offline on the server's own
navigation tiles with Detour: pit floor 77.7, a complete 72-yard path from the pit to his spawn by
(-11566, -1260), and complete paths from his spawn to every waiting and casting position tried.
Ground was not probed in game: `.harness ground` needs a character on map 309 and none was there.

## Threats to the raid

| Threat | Who it hits | Cost if ignored | What a player does | What bots did before | Plan |
|---|---|---|---|---|---|
| Shades pile up | The last player cursed, then anyone | ~325 shadow a second each, one more every 7-8 s | Carriers kill them | Mages and druids decursed Delusions, so nobody could see one; a carrier that kept it stayed on the group's target | Never decurse it; carriers hunt shades |
| Healing Ward | Nobody | 10,000 healing every 3 s, more than the raid's damage | Kills it (1,000 health) | Ignored: it attacks nobody, and a bot nearer than the tank waited for the tank to reach it | Intercept, first |
| Brain Wash Totem | One player at a time | A member fights the raid until it dies | Kills it (4,000 health) | Same, and the group would have killed the charmed member | Intercept, second; charmed member left alone. Does nothing on this server today |
| Hex | His tank | 5 s without a tank, threat at zero | Dispels at once | Ordinary dispel, behind emergency heals | Urgent dispel; second tank on his list |
| Banish | Anyone, every 15-35 s | A body on its own among ten trolls that respawn every 10 s | Runs back | Fought the trolls, hanging in the air | Runs back at once |
| Delusions | Anyone | ~100 shadow a second for 20 s, about three carriers at a time | Heals through it | Decursed | Heals; Shadow Protection |
| Pull | The ten elites 8-20 yd in front of him | Pull with a pack is a wipe | Clears them | Not enforced | In the guide |

## Budgets

**Composition for twenty.** Two tanks, six healers, twelve damage dealers with the player:

| Role | Members |
|---|---|
| Tanks | Grav (main), Patch |
| Healers | Priests Jasmine, Pris, Omnia, Astra; shamans Mogrim, Crumble |
| Melee | Warriors Netti, Roll; rogues Slick, Null |
| Ranged | Hunters Berry, Thorn; mages Pong, Pop, Ping; warlocks Grime, Moxy; Nox |

Four priests because they are the only answer to Hex. Three mages because the trolls that follow a
banished player come as a crowd of 763-health mobs. No druid needed: nothing here wants decursing.

**Damage.** 319,800 health. Our damage dealers do 200-260 each, so ~2,750 from twelve. Shade work,
ward swaps and one bot in the pit cost about 15 percent: ~2,350, a kill in **about 135-150 s**
(Era 66-132 s). No enrage.

**Shades.** One every 7-8 s, ~1,500 health. A curse every 3-9 s for 20 s is ~3.3 carriers at a time,
of whom twelve in twenty are damage dealers: ~2 hunters, ~3-4 s of damage a shade plus the walk. That
keeps up on average. About 5 percent of the time no damage dealer is cursed, and a shade then lives
until the next curse, ~6 s later.

**Healing.** Incoming per second: melee ~350, Delusions ~330, shades ~330, trolls ~60, so ~1,070,
about 160,000 over 150 s. The raid's own health absorbs ~30,000. The remaining 130,000 at ~2.9
effective healing per mana is ~45,000 mana; six healers carry ~42,000 and add ~15,000 from
potions and runes. Rate is not the limit (six healers deliver ~1,550 a second). **It closes by about
a quarter with six healers and not at all comfortably with five.** Shadow Protection takes another
~13,000 off.

**Threat.** Only Hex touches it. The threat ceiling stays as it is; shades are exempt from it.

## Bot logic

Everything is keyed on his entries, spells or map 309. Code outside the table is wrapped in
`ZG Jin'do: begin` / `end`.

| Threat | Bot response | Where |
|---|---|---|
| Ward, totem | Whoever sees one orders the damage dealers onto it; tanks and healers stay | `AddZGJindo`: `focusFirst`, `interceptEntries`, `interceptSparesTank` (instance-wide) |
| ...bots waiting for the tank to reach it | They do not wait: he is already fighting | `CombatBotBaseAI::IsAheadOfTankOnPull` |
| Charmed member | Not attacked | `CombatBotBaseAI::IsFreeablyDominatedPlayer` |
| Delusions | Never dispelled from him | `IsNeverDispelAura` |
| Shades | A cursed damage dealer takes the best visible shade within 40 yd: on a healer, on itself, nearest. Ahead of orders and the ward | `SelectCursedShade`, target pick in `UpdateAI` |
| ...everyone else | Leaves them alone; a cursed healer hits its own as filler; the tank he is on never turns to one | `selfDefenceOnlyEntries`, `SelectSelfDefenceAttacker` |
| ...threat and spacing rules | No ceiling on a shade, no backing away from one (it runs at twice our speed) | `IsOverThreatCeiling`, `RunAwayFromTarget`, `KeepCasterStandoff` |
| Hex | Dispelled ahead of every heal; a priest walks in if none is in reach | `IsUrgentDispelAura` |
| ...his next target | Off-tank second on threat | `offTankSecondOnThreat` |
| Banish | Put on the floor, one Frost Nova if a mage with three on it, then runs to within 28 yd of him | `ReturnFromJindoPit` |
| ...the others | Healers do not walk to someone in the pit; trolls standing in it are nobody's target | `SelectHealTargetOutOfReach`, `IsIgnoredByParty` |
| Shadow damage | Shadow Protection within 150 yd before the pull | `GetResistBuffSchool`, `GetResistBuffEntries` |

Tactic lines to read after the pull: `shadehunt`, `trollpit`, `selfdefenceonly`, `dispelurgent`,
`urgentclose`, `secondthreat`, `shadowprot`; and the `intercept` lines.

## Timeline walk

From the code, not observed.

- **-60 s.** Raid at the waiting spot. Priests lay Shadow Protection, everyone drinks.
- **0 s.** `.partybot pull Grav`. Patch joins and climbs to second. Damage waits out the eight-second
  opening.
- **3-6 s.** First Delusions. Nobody removes it. **6-8 s.** First shade, on that player. If the
  carrier is a damage dealer it turns on the shade at once; a healer heals through it until the
  next damage dealer is cursed.
- **10-20 s.** First Brain Wash Totem, which kills itself on its first update. The order on it, if
  one goes out at all, clears by itself.
- **15-30 s.** First Banish. The bot drops to the floor, and is back in range after ~50 yards, 7-8 s.
  Trolls that follow die to the mages. If it was Grav, Jin'do follows him towards the pit, and they
  meet part way.
- **20-30 s.** First ward, two yards from him. Every free damage dealer switches; 1,000 health is one
  volley. It should not reach its first heal at three seconds.
- **20-50 s.** First Hex on Grav. A priest dispels it within a tick or a cast. He is on Patch
  meanwhile and returns to Grav when Grav's threat is given back.
- **30-150 s.** The same, on repeat. Healer mana about half at 75 s, potions and runes after that.
- **135-150 s.** Kill. Shades, wards and totems despawn with him.

## Review

Pending: the integrating session runs the independent review.

Checked here: the three changed source files pass a compiler syntax check on the workstation (clang,
client build 5875, a stub `mysql.h`), with a deliberate error confirmed to fail it. That is not a
build, and nothing was linked or run.

## Residual risks

1. **Shades on healers.** ~325 a second plus the curse on 3,300 health is under ten seconds. Shows as
   healer deaths with Shadow Shock (24458) as the killing blow and few `shadehunt` lines.
2. **A curse gap.** No damage dealer cursed for two draws running leaves two shades up. Shows as
   more than two living 14986 at once.
3. **Banished main tank.** He chases across 40 yards of raid. Shows as `trollpit` for Grav.
4. **Trolls following a healer back.** Up to ten at 72 a hit. Shows as Sacrificed Troll damage on one
   healer after `trollpit`.
5. **The room was not cleared.** Ten elites 8-20 yards in front of him join the pull.
6. **If the Brain Wash Totem is repaired,** the fight becomes a good deal harder: a 4,000-health
   intercept every 10-30 s and a member out of the raid for its length. No bot sheeps the charmed
   member. Do the first kill before repairing it.
7. **The player.** Nox is Banished and cursed like anyone else, and nothing here plays Nox.

## Pulls

| Date | Result | Length | Deaths | Root cause or what worked | Change made |
|---|---|---|---|---|---|

## Pulls

Combat database code `srv-20261228-309-104`.

| Fight | Length | His health | What happened |
|---|---|---|---|
| 120-121 | 136 s | 67% | He joined 7 s into the pull of the ten elites in front of him, and the raid spent 40 s on them. First shade lived 47 s. Healers at 13% mana after 40 s |
| 123 | 92 s | 28% | Clean pull. Twelve shades, two killed; Shadow Shock did 84,000 of about 147,000 damage taken. The player removed Delusions five times, four of them from damage dealers, and no shade died after 39 s. Thorn lay in Feign Death from 27 s to the end. Astra began at 43% mana and Hylix at 55% |

Bot fixes from these: a hunter stands up from Feign Death on time (`UpdateAI`), and no curse is
removed from anyone carrying Delusions (`IsKeptDebuff`).
