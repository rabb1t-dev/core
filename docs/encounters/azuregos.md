# Azuregos (Azshara, world boss)

Status: server audited, strategy chosen; logic being written.

## Identity

| Entry | Name | Rank | Level | Health | AI / script | Spell list | Notes |
|---|---|---|---|---|---|---|---|
| 6109 | Azuregos | 3 (world boss) | 63 | 916,025 (3,331 x 275) | EventAI, no C++ script | 61090 | Mana 47,350. Armour 4,712 (x1.3). Melee 127.7 x 20.45 = ~2,610 per 2.0 s swing before armour. Resistances: frost 300, arcane 300, fire/nature/shadow 126. `school_immune_mask` 64: immune to arcane. `immunity_flags` 8 (cast speed only), so **he can be taunted**. `mechanic_immune_mask` 651116543 |

- **No C++ script.** `creature_spells` 61090, `creature_ai_events` 610900 (aggro yell) and 610901 (kill yell), aura 23184 from `creature_template`. Core code: Arcane Vacuum and Aura of Frost in `SpellEffects.cpp`, Mark of Frost in `SpellAuras.cpp`.
- **He is neutral** (faction 7) and does not aggro on sight. Any attack starts the fight. His gossip (menu 6626) also starts it, by turning him to faction 14 and onto the talker. **Every `IsHostileTo` test in the bot code answers no for him** unless he was started by the gossip.
- **He is huge**: combat reach 17.5, bounding radius 1.75 (`creature_display_info_addon` 11460). A thirty yard spell reaches him from 49 yards of his centre, and he hits from about 20.
- **Spawn:** creature guid 52349, map 1, (2680.7, -6159.5, 98.2). Walks a 75-point loop without pauses (`creature_movement_template`). Respawn 259,200-604,800 s (3-7 days). Patches 1-10.
- **Up now:** yes, no `creature_respawn` row on 2026-12-27: never killed on this server.
- **Linked or summoned creatures:** none in his data. Spirit of Azuregos (15481) walks the same loop and is a quest NPC. Elite Cliff Breakers and Cliff Walkers (level 55, detection 20 yd, wander up to 70 yd) and non-elite Mosshoof Coursers share the ground.

## Mechanics

Server values from `creature_spells` 61090 and the newest `spell_template` row at or below build 5875. Radii, cast times and durations from the 5875 DBCs. Areas are measured from his centre to the player's, with no combat reach (`SpellNotifierCreatureAndPlayer`).

| Mechanic | Spell (id, effect) | Server | Classic Era | Period sources | Verdict |
|---|---|---|---|---|---|
| Arcane Vacuum | 21147, dummy, 45 yd (radius 11), instant | Everyone within 45 yd: threat to zero, then teleported to his feet (21150). First at 20 s, then every 30-45 s | No data | wiki and Thottbot guide: ~30 yd, about every 45 s, threat wiped, players out of range keep their threat and he goes to them. Classic client: 45 yd. DBM: first 6-12 s, 16-35 s apart | Radius: sources conflict, client data agrees with the server. Timer: near |
| Chill | 21098, frost damage, 25 yd (radius 20), instant | 744-956 frost, time between swings x4 (aura 138, -301), movement -41%, 30 s, **magic**. 14 s, then every 22-29 s | No data | 25 yd, same numbers, about every 30 s, "can be dispelled" | Matches |
| Frost Breath | 21099, frost damage and stun, 30 yd cone (target 24), 2 s cast | 850-1,150 frost and a **5 s stun** on everyone in front, tank included. No dispel type. 12 s, then every 10-20 s | No data | ~900, wide cone, ~5 s freeze, about every 30 s. DBM 10-40 s | Matches; more often than the guide says, inside DBM's range |
| Manastorm | 21097, persistent area (DynamicObject), 2 s cast, 60 yd range | On a random attacker, 8 yd (radius 14), 10 s: about 448 frost and 576 mana every 2 s at level 63 (7 and 9 per caster level). 16 s, then every 11-22 s | No data | ~400 frost a second and a heavy drain; 8 yd, 10 s | Period per-second figure is about double |
| Reflection | 22067, aura 28 at 100%, 10 s, on himself | Every reflectable spell comes back. Dispel type magic, but Purge and Dispel Magic are reflectable themselves. 21 s, then every 20-35 s | No data | 10 s, 100%. Raids wand through it. No source says it was purged | Matches |
| Cleave | 19983, weapon damage +50, chain 10 | His victim and up to nine near them. 7 s, then every 7 s | No data | +100, "one extra target" | Target count harder than the one period claim, spell data agrees with the server |
| Mark of Frost | 23183 every 10 s on everyone within 100 yd; on death 23182, 15 min, persists through death | Whoever dies near him is marked for fifteen minutes | No data | 15 min on players he kills | Matches |
| Aura of Frost | 23185 every 3-5 s in combat, 100 yd | Anyone with the Mark is stunned 90 s (23186). Also ends bandages, sitting and stealth for everyone | No data | Freezes the marked; pulse and length conflict (20 s and 45 s, or 5 s) | Same outcome: a marked player is out of the fight |
| Summon Player | 21150, only when he cannot reach his target | Pulls his target to him | No data | not mentioned | Unknown |
| Melee | 2.0 s | ~2,610 before armour | No data | 500-800 on a tank, crushing 1,000-1,200 | Consistent: Kazzak's 2,300 did 577 a landed swing to Grav |
| Enrage | none | none | | none; kills took over half an hour early on | Matches |

**Classic Era logs: none.** WarcraftLogs has no world boss encounter in any vanilla zone (zone list read 2026-12-27).

Sources:

- https://warcraft.wiki.gg/wiki/Azuregos_(tactics) -- strategy, 1.4 and 1.8 changes, neutral start, stop damage and healing for about 5 s after a teleport.
- https://warcraft.wiki.gg/wiki/Talk:Azuregos -- an undated player guide copied from Thottbot; the only period source with numbers.
- https://raw.githubusercontent.com/DeadlyBossMods/DBM-Vanilla/master/DBM-Azeroth/Azuregos.lua -- timer samples, version not stated.
- https://raw.githubusercontent.com/BigWigsMods/BigWigs_Classic/HEAD/World_Classic/Azuregos.lua -- Era module.
- https://www.wowhead.com/classic/spell=21147 (and 21098, 21099, 21097, 22067, 23182, 23186) -- Classic client spell data.
- https://blizzardwatch.com/2016/08/30/wow-archivist-world-bosses-mon/ -- early kill lengths.
- Not readable: icy-veins and warcrafttavern (403), fandom (402). No raid size was found in any page that opened.

## Server defects and decisions

None proposed. Where a value differs from a period source, the Classic client's spell data agrees with the server, or the sources disagree with each other.

## Strategy

**Vanilla.** One tank, everybody at his sides, all damage and healing stopped for about five seconds after each teleport so that the tank is first back on an empty threat list. Casters run out of the pile, wand through Reflection, and drink in turns after a teleport. The guides insist that nobody stands outside the teleport, because whoever does keeps their threat and he runs to them.

**What we do instead, and why.** He can be taunted here, and a taunt puts the tank level with the top of the list. So damage dealers at range stand *outside* the vacuum (46-48 yards of his centre, still inside spell range because of his size), keep their threat, and hold fire until a tank has him. They then never run in and out, never stand in the pile for a Cleave, and are never in Chill or the breath. Our bots already recover a boss this way: after each of Shazzrah's threat wipes on 2026-12-26 he hit nobody but a tank.

Healers cannot stand that far out and reach the tank all round him. They stand outside 30 yards, which clears Chill and the breath, and accept being vacuumed.
