# Lord Kazzak (Blasted Lands, world boss)

Status: bot logic built and reviewed; awaiting deploy and first pull.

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

**Vanilla (2005-2006),** from the two period guides and the wiki: a full forty, because the
three-minute enrage is the fight. The tank holds him briefly and then everyone unloads. Priests
(and on the Alliance, paladins) remove Twisted Reflection the moment it lands, "from all melee".
Mages and druids decurse the Mark; casters keep a mana buffer (1,000-1,500) so a Mark has seconds
to be removed before it detonates. No deaths after the opening seconds, and nothing small that he
can kill: no pets, no grounding totem. There is no positioning beyond keeping out of his front.

**Era raids** cannot be read: WarcraftLogs indexes no world bosses (see Mechanics). Era raids have
world buffs and better gear, so the vanilla account, written by raids of our gear level, is the
better guide anyway.

**What this server adds to that.** Every shaman totem dies to a single Volley and counts as a
kill, so for us "no grounding totem" becomes **no totems at all**. Thunderclap is a magic debuff
on every melee every 7-12 s, and to a bot every dispellable debuff from a world boss is worth a
cast: left alone, the priests would spend the fight dispelling Thunderclap (the Garr failure).

## Threats to the raid

| Threat | Who it hits | Cost if ignored | What a player does | What our bots do today | Plan |
|---|---|---|---|---|---|
| Capture Soul via totems and pets | Every totem in 100 yd dies to one Volley; pets die in a few | 70,000 per death. Five shamans' totems on the first Volley is 700,000+, two of his health bars | Drops no totems, fights with pets dismissed | Shamans drop totems every fight (`CombatBotBaseAI::SummonShamanTotems`); hunters and warlocks keep pets out (`SummonPetIfNeeded`) | New creature field: near him, shamans unsummon and drop nothing, hunters and warlocks dismiss and do not resummon |
| Capture Soul via player deaths | Anyone | 70,000 and a body | Stays alive | Normal healing | Budget below |
| Twisted Reflection | Random player, tank included | 25,000 per hit the carrier takes: every Volley (4-6 s) on anyone, every swing (2 s) and Void Bolt on the tank | Priest dispels at once | Accepted by `IsWorthDispelling` (world-boss rule). Healers dispel ahead of heals only while nobody is under 45% (`PartyBotAI.cpp`, "dispelfirst"); under that, after the heal. 30 yd reach | Dispel it ahead of every heal, emergency included |
| Thunderclap | Everyone within 10 yd (melee, tank) every 7-12 s | A slow and -35% attack speed on melee. Dispelling it is the cost: a priest GCD and ~300 mana per melee per 10 s | Ignores it | Accepted by the world-boss rule, so priests dispel it, and Dispel Magic may take it instead of a Twisted Reflection on the same body | Never dispel it from him |
| Mark of Kazzak | Random player with mana (after the migration) | 4,000 to every ally within 15 yd once the carrier's mana is gone | Mage or druid decurses at once | Accepted by the world-boss rule. Non-healers dispel near the top of their tick, ahead of the rotation; 11 mages and a druid | Nothing new. Watch the decurse latency in the first pull |
| Shadow Bolt Volley | Everyone in 100 yd every 4-6 s | ~28,000 raid damage per Volley | Heals through it; shadow protection | Healing. Priests never cast Shadow Protection (`PartyBotAI.cpp`, "No Shadow Protection here, deliberately", which names a per-encounter tactics field as the way to bring it back) | New creature field: priests buff Shadow Protection (Prayer if known) before the pull |
| Void Bolt plus melee | Tank | 3,500-4,500 shadow every 9-12 s, cannot be interrupted, on top of ~2,300 swings that can crush: a 6,000+ second is possible against Grav's ~6,000 unbuffed health | Tank cooldowns, healers on the tank | Tank healing | Shadow Protection helps; residual risk |
| Cleave | Up to 10 in front of him | 1,000-2,000 each | Stands behind | Melee usually come in behind, nothing enforces it | `frontalConeRange` |
| Enrage at 180 s | Everyone | A wipe in seconds | Kills him first | Damage | Budget below |
| Pull | The demon camps (elite Dreadlords, Felguards, Manahounds, Doomguard Commanders, level 60-62) around his south loop | Extra elites in a fight with a timer | Pulls him away from them | Nothing | Pull at waypoint 20 (-12260.2, -2442.2), where he stands for 120 s: the nearest demon is 109 yd away. Never on the south half of the loop, which passes within 8 yd of a Dreadlord |

## Budgets

**Damage.** 366,410 health. Our raid did 7,404 per second to Ragnaros while moving around lava, so
about 50 s here, and 60 s with a margin for Twisted Reflection leaks. The enrage is at 180 s.
**Every leaked Twisted Reflection hit adds ~3.4 s**, every totem or pet death ~9.5 s, every player
death ~9.5 s plus that player's damage. The timer is safe unless the heals pile up; the totem
problem alone would break it.

**Healing**, over 60 s.
- Incoming: ~11 Volleys x 40 x ~750 x 0.94 (level resistance) = ~310,000; the tank's melee
  (~30 swings, ~1,000 after armour and avoidance) ~20,000 and Void Bolts (6 x 4,000) ~24,000.
  Total ~354,000, ~5,900 per second.
- The raid's own health absorbs some: 40 x ~5,000 = ~200,000; ending at 30 percent leaves
  ~213,000 to heal, ~3,550 per second effective. On Ragnaros the healers delivered 2,841 per second
  effective (422 overheal) without being at capacity.
- Mana: at ~2.5 effective healing per mana, ~85,000. Eleven healers carry ~77,000 plus one
  Demonic Rune each (~11,000) and potions. **It closes, with a margin of about a quarter.** No Mana
  Tide Totem: it is a totem.
- Shadow Protection (+60 shadow, ~14 percent average mitigation at level 63) takes ~43,000 off
  the Volley total, about 17,000 mana. That is the margin made comfortable, and why the buff is
  in the plan.

**Corrected after review.** The roster's health is ~4,100 on average unbuffed (cloth 3,000-3,550,
Grav 6,330), not 5,000, so the buffer is ~165,000. His armour is 4,712 (multiplier 1.3) against
Ragnaros' 3,625, and without Windfury, Strength of Earth, Grace of Air or pets the kill is more
likely 65-75 s, ~13-15 Volleys, with each death costing ~12-13 s. On Ragnaros average healer mana
fell 93 -> 49 percent by 60 s and six of eleven healers reached zero by 148 s; here the healing
asked is ~1.5-1.8x that rate. **The binding limit is healer mana at about 60-90 s, not the
enrage.** It closes only with every healer's Prayer of Healing reaching its own party (see the
seating below), runes and potions drunk early, and no deaths that feed him.

**Threat.** Nothing resets or drops threat. The main tank is the reference for everyone; no adds.

**Resistances.** ~88 percent of the incoming damage is shadow. No bot carries shadow resistance
gear, and there is none to collect before the pull; Shadow Protection is the lever.

## Bot logic

All keyed on his entry or spells; an instance without them behaves as before. Commits 24be9b348,
2e1caa35d and the review fixes after them.

| Threat | Bot response | Where |
|---|---|---|
| Totems die to Volley, 70k each | Shamans within 110 yd recall every totem each tick and drop none; Mana Tide gated | `RecallTotemsNearMinionKillHealer`, `SummonShamanTotems` (CombatBotBaseAI), PartyBotAI update loop |
| Pets die to Volley, 70k each | Hunters' pets dismissed as the pet bar does, demons unsummoned; no resummon within 110 yd | `UpdatePetCombat` (PartyBotAI), `SummonPetIfNeeded` |
| Twisted Reflection, 25k per hit taken | Healers dispel it before any heal, past the 8 s repeat window, top priority | `DispelUrgentDebuff`, `SelectDispelTarget` urgent branch |
| ...on someone no priest reaches | Nearest bot priest walks to 22 yd of the carrier when every priest is past 28 | `CloseOnUrgentDispel` |
| Thunderclap, a magic slow | Never dispelled from him | `IsNeverDispelAura`, `IsWorthDispelling` |
| Mark of Kazzak | Mages decurse (ordinary dispel). Carrier under 2,000 mana breaks its cast and drinks a potion, gem or rune; under 1,000 walks 18 yd clear of everyone | `DrinkForManaBomb`, `CarryBombAway`, map-0 `spreadAuras` with `belowMana` |
| Self-resurrection into the Volley | No Reincarnation, soulstone or Rebirth while he is in combat within 110 yd | `UseSelfResurrection`, druid Rebirth gate |
| Tank death hands Void Bolt to cloth | Off-tanks stand on him second on threat (`offTankSecondOnThreat`) | map-0 tactic, `KeepsBossOverOrder` and the boss-tank branch |
| Cleave (a chain on this server: every unit within melee range of the tank, any side) | Everyone but his victim more than 85 degrees off his front, about 6.5 yd from the tank | `ConeTactic` + `frontalConeArc` |
| Shadow damage | Priests buff Shadow Protection within 150 yd before the pull | priest buff routine, `FindResistBuffWantNear` |

Tactic lines to read after the pull: `nototems`, `nopet`, `dispelurgent`, `urgentclose`,
`bombdrink`, `bombbreak`, `bombcarry`, `noselfres`, `secondthreat`, `shadowprot`.

## Timeline walk

From the code, for a pull at waypoint 20 with the raid staged ~55 yd south-west.

- **-60 s to 0.** Raid walks inside 150 yd: priests lay Shadow Protection. Inside 110 yd: shamans
  recall totems, hunters and warlocks dismiss pets. Healers drink to full.
- **0 s.** `.partybot pull Grav`. Grav opens; off-tanks join and climb to second on threat; the
  damage dealers wait out the threat lead, melee behind him.
- **3 s.** First Cleave, on Grav (and an off-tank if in front: plate, accepted).
- **7-12 s.** First Thunderclap on the melee pile; nobody dispels it.
- **8-12 s.** First Volley, ~640 on everyone after Shadow Protection. No totem or pet is up to die.
  Healers start Prayer of Healing per party, shamans Chain Heal.
- **10 s.** First Void Bolt on Grav (1.5 s cast, uninterruptible, 3.5-4.5k), and first Mark on a
  random mana user. A mage decurses it in ~2-6 s; at 2,000 mana the carrier drinks, at 1,000 walks.
- **12 s.** First Twisted Reflection, random including Grav. A priest in range dispels it before
  its next heal (~1 s); out of range, the nearest priest walks in.
- **12-30 s.** Volleys every 4-6 s, Marks every 10, Reflections every 15, Void Bolts every 9-12.
  Grav takes swing + Cleave + Void Bolt + Volley; worst stacked case ~7.8k against ~7k buffed.
- **40-60 s.** Healer mana ~50 percent on the Ragnaros curve; runes and potions at the usual
  thresholds; Mark carriers drink at 2,000 regardless.
- **65-75 s.** Expected kill. A death adds ~12-13 s each; three deaths push it toward 110 s, where
  healers are dry. The enrage at 180 s is far behind that.

## Review

Independent review, 2026-12-26, read-only against the dossier, the diff and the server code.
Held up and fixed: Twisted Reflection out of dispel reach (`CloseOnUrgentDispel`); Mark explosion on
a low-mana carrier (drink, break cast, run out); self-resurrection feeding Capture Soul (gated); no
second tank (`offTankSecondOnThreat`). Held up and given to the user: Prayer of Healing reaches only
the caster's party and four priests sat in subgroup 2; kill time and raid health corrected in
Budgets. Verified sound: totem and pet handling, the dispel path in range, server mechanics as
described here. Not acted on: a mage breaking its cast to decurse a low-mana Mark (the carrier's own
drink and run cover it); the paladin branch's pet dispel in urgent mode (no paladins on Horde).

## Residual risks

1. **Healer mana.** The fight is lost here if anything adds three or more deaths. Shows as
   `fightsum` mana at 0 for several healers before he is under 30 percent.
2. **Tank spike.** Crushing + Cleave + Void Bolt + Volley inside 2 s is ~7.8k. Shows as a Grav
   death with Void Bolt as killing blow; the off-tank taking him should follow (`secondthreat`).
3. **Mark decurse latency.** A carrier already near empty explodes before anyone acts. Shows as
   21058 damage events and deaths with the carrier as source.
4. **Priests are the only magic dispel.** Priests dead means every Reflection runs its 45 s. Shows
   as 21064 heals on him after the priests' deaths.
5. **Your own pet or totem.** Nothing stops a player's; Capture Soul counts them.

## Pulls

| Date | Result | Length | Deaths | Root cause or what worked | Change made |
|---|---|---|---|---|---|
| 2026-12-27 | Wipe; he reached ~20% at 70 s, then 18 Capture Souls (531k) healed him to full | 105 s | 40 | Every map-0 tactic was dead: `m_tacticsMapId` started at 0, so bots that entered the world on map 0 never looked the entry up -- no Cleave walk, no second tank, no Mark run-out (Pris exploded on four). Cleave is a chain on this server, every unit within melee range of the tank in any direction: 8-10 targets every 9 s, five melee killed by it. Healers started at 81% mana and were all under 10% by 70 s; Grav then died to Void Bolt at 81 s. Twisted Reflection healed only 25k (dispels worked); no totem or pet died | Sentinel for `m_tacticsMapId`; Kazzak's front widened to 170 degrees (`frontalConeArc`) so melee stand far enough round him to be clear of the tank's five yards |
