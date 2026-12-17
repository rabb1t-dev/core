#!/usr/bin/env python3
"""Upper Blackrock Spire, encounter by encounter, driven by nine level sixty bots and a leader.

UBRS is one map with LBRS (229) and everything here sits above z 65. Each stage is independently
runnable with --only, and each asserts the bit of the bot code it exists to exercise rather than
only that something died:

  summoners   Dragonspire Hall. Blackhand Summoners cast Summon Blackhand Veteran and Summon
              Blackhand Dreadweaver (15792, 15794): five second casts, SUMMON_WILD, every sixteen
              to twenty four seconds. Interrupting them is the trash rule of the hall. Reported:
              how many summoned adds appeared per summoner killed.
  altar       The Blackrock Altar (175706) is a summoning ritual needing three participants. The
              leader clicks it and nobody types anything; the bots have to join. Asserted: the
              ritual's event (4884) fires -- room doors close, Incarcerators engage -- within
              seconds of the click, then Emberseer dies.
  rookery     Father Flame starts the Rookery: waves of Rookery Hatchers and Guardians, then
              Solakar Flamewreath. The floor is covered in eggs (175124, a three yard trap each)
              that hatch whelps when walked over. Asserted: the event is won; reported: how many
              whelps hatched, which is the egg avoidance's score.
  stadium     Rend's arena. Started with `.instance setdata 3 1` because a harness leader has no
              client to send the area trigger. Waves of dragonkin then Gyth with Rend; anything
              evading fails the event. Asserted: TYPE_STADIUM reaches DONE, never FAIL.
  beast       The Beast: Terrifying Roar, a ten yard fear. The shaman's Tremor is chosen for this
              boss alone. Asserted: he dies.
  drakkisath  General Drakkisath and his two Chromatic Elite Guards, after the room's trash.
              Conflagration and a frontal Flame Breath. Asserted: he dies.

Run from the repo root on the server host. The verdicts of the movement rules (eggs, cones,
spreads) are in the bots' [BotCombat] log lines; count them on the Pi rather than reading them:

    grep -oE '\\[BotCombat\\] (cone|spread|trapblock|trailstuck|runner|flare|secondtank|straggler)' \\
        ~/server/logs/Server.log | sort | uniq -c
"""

import argparse
import fcntl
import math
import re
import sys
import time

from vmangos_harness import Harness

LEADER = "Harnessbot"
UBRS = 229
LEVEL = 60

# Nine bots behind a leader that has no client and does nothing, which is the instance's cap of
# ten: map_template gives Blackrock Spire ten players from patch 8, and `.partybot add` refuses
# the eleventh. A player brings the same nine. Two tanks because Drakkisath is a two tank fight:
# his Conflagration confuses whoever it lands on and he turns to the next on his threat list.
# Three healers, which is what a pre-raid group brings to this instance; the shaman is Horde
# only, and the harness leader is an orc.
COMPOSITION = [
    "warrior tank", "warrior tank",
    "priest healer", "priest healer", "shaman healer",
    "hunter ranged", "mage caster", "warlock caster", "rogue melee",
]

# Group buffs a prepared raid has on before a boss, by aura name. Fortitude on everyone and
# Arcane Intellect on everyone with mana; either spell's group version counts.
BUFF_FORTITUDE = ("Power Word: Fortitude", "Prayer of Fortitude")
BUFF_INTELLECT = ("Arcane Intellect", "Arcane Brilliance")
BUFF_TIMEOUT = 150.0

# Encounter data, read out of creature_template and the instance script on this server.
NPC_BLACKHAND_SUMMONER = 9818
NPC_SUMMONED_VETERAN = 10681
NPC_SUMMONED_DREADWEAVER = 10680
NPC_EMBERSEER = 9816
NPC_INCARCERATOR = 10316
NPC_ROOKERY_WHELP = 10161
NPC_SOLAKAR = 10264
NPC_BLACKHAND_VETERAN = 9819
NPC_BLACKHAND_DREADWEAVER = 9817
NPC_RAGE_TALON_DRAGONSPAWN = 9096
ALTAR_OUTSIDERS = [NPC_BLACKHAND_VETERAN, NPC_BLACKHAND_DREADWEAVER, NPC_RAGE_TALON_DRAGONSPAWN]
NPC_ROOKERY_GUARDIAN = 10258
NPC_ROOKERY_HATCHER = 10683
ROOKERY_ENTRIES = [NPC_ROOKERY_WHELP, NPC_ROOKERY_GUARDIAN, NPC_ROOKERY_HATCHER, NPC_SOLAKAR]
NPC_GYTH = 10339
NPC_REND = 10429
NPC_NEFARIUS = 10162
NPC_THE_BEAST = 10430
NPC_DRAKKISATH = 10363
NPC_CHROMATIC_ELITE_GUARD = 10814
# Everything else on Drakkisath's floor: Blackhand Elites, Assassins and Iron Guards, a Dragon
# Guard, Rage Talon Captains (one patrols x 6 from y -275 to -341) and Fire Tongues. All of it
# sits twenty six yards or more west and south of him, so a fight held at the north gate is out of
# its reach, and any of it in combat is the fight having drifted.
DRAKKISATH_HALL_TRASH = [10317, 10318, 10319, 10366, 10371, 10372]

GO_BLACKROCK_ALTAR = 175706
GO_ROOKERY_EGG = 175124
GO_FATHER_FLAME = 175245
GO_EMBERSEER_IN = 175244
GO_EMBERSEER_DOORS = 175705

# Instance data indices, from blackrock_spire.h, and the encounter states.
TYPE_EMBERSEER = 1
TYPE_STADIUM = 3
TYPE_SOLAKAR = 6
NOT_STARTED, IN_PROGRESS, FAIL, DONE = 0, 1, 2, 3

ANY_HOSTILE = 0
# Never a pull target. Nefarius stands on the stadium balcony and is not a fight.
NEVER_PULL = {NPC_NEFARIUS}

# Out on Blackrock Mountain, for unbinding between runs.
OUTSIDE = (-7524.0, -1228.0, 285.7, 0)

# Positions, measured with `.harness ground` (see contrib/harness/README.md) unless noted.
#
# The pair of Summoners nearest the Dragonspine door, standing six yards apart on the hall floor.
SUMMONER_PAIR = (128.0, -337.0, 70.9)
# Two and a half yards south of the altar, on the Emberseer room floor at z 91.5. Seven was
# outside the use range and the click was refused.
ALTAR_SPOT = (144.4, -283.4, 91.55)
# The Rookery entrance strip, the one stretch of floor twelve yards from every egg.
ROOKERY_ENTRANCE = (102.0, -250.0, 91.5)
# Three yards from Father Flame and six from the nearest egg, which is as close as the leader can
# stand to click it without hatching anything.
FATHER_FLAME_SPOT = (76.0, -337.7, 91.5)
# The middle of the arena floor, z 110.9 over x 108-192 and y -400 to -444.
STADIUM_CENTRE = (150.0, -420.0, 110.9)
# The Beast's bowl and Drakkisath's throne, both from the creature table.
BEAST = (124.2, -563.8, 107.0)
DRAKKISATH = (36.5, -286.0, 111.0)
# His hall, measured with `.harness ground`: flat at 111 over x -14..42, y -250..-354, entered
# from the south by a corridor eight yards wide (x 30..38) that runs down to y -433. His two gates
# (175946, 175947) at x 45.2 behind him are the way out to Blackwing Lair, onto a ledge at 106
# over the Rookery; a raid staged there stands in the air above the eggs, and bots added beside
# the leader drop to the Rookery floor and hatch them.
#
# Run boss only. The corridor's packs (y -381..-386 and -426..-433), the Iron Guard that patrols
# it from (35,-353) down to y -485, and the hall's four packs and Captain patrol are all despawned
# first, as a group that has cleared its way in leaves them. Staging, patrols and buffs failed
# three attempts that never reached him; this keeps the run on the fight itself.
DRAKKISATH_CORRIDOR = (34.0, -440.0, 111.0)
DRAKKISATH_CORRIDOR_RADIUS = 60.0
DRAKKISATH_CORRIDOR_ENTRIES = [10317, 10318, 10319, 10366]
# The cleared hall, thirty eight yards from him: room to pull him and his guards to the raid
# with nothing else left to wake.
DRAKKISATH_HALL = (20.0, -320.0, 111.0)
DRAKKISATH_HALL_CENTRE = (14.0, -302.0, 111.0)
DRAKKISATH_HALL_RADIUS = 62.0

STAGE_BACK = 30.0
STAGE_BEARINGS = 8
STAGE_MAX_SHORTFALL = 2.0
BAD_PATH_FLAGS = ("NOPATH", "NOT_USING_PATH", "INCOMPLETE", "SHORTCUT", "BLANK")

PACK_RADIUS = 25.0
ROOM_RADIUS = 45.0
FLOOR_TOLERANCE = 8.0
HALL_RADIUS = 60.0
PULL_TIMEOUT = 30.0
ROLE_TANK = 3
POLL = 3.0
CLEAR_TIMEOUT = 240.0
BOSS_TIMEOUT = 420.0
DRAKKISATH_TIMEOUT = 600.0
SNAPSHOT_EVERY = 9.0
EVENT_TIMEOUT = 600.0
REST_TIMEOUT = 240.0
COMBAT_SETTLE_TIMEOUT = 90.0
REST_HEALTH = 90.0
REST_MANA = 85.0
STALL_SECONDS = 45.0
GATHER_TIMEOUT = 45.0


def party(harness):
    info = harness.info(LEADER)
    if not info:
        return []
    return [m["name"] for m in info["members_detail"] if m.get("name") != LEADER]


def standing(harness, members):
    return [m for m in members
            if int((harness.info(m) or {"deathstate": 1})["deathstate"]) == 0]


def in_combat(harness):
    info = harness.info(LEADER)
    if not info:
        return []
    return [m["name"] for m in info["members_detail"] if int(m.get("incombat", 0))]


def instance_data(harness, index):
    """An encounter's state off the instance script, or None if it could not be read.

    None also outside the instance, where the command has no instance script to ask and answers
    "Incorrect syntax". Every stage reads this after teleporting in, never before.
    """
    text = harness.run(f"harness exec {LEADER} instance getdata {index}", allow_failure=True)
    m = re.search(r"Data\[\d+\]\s*=\s*(\d+)", text)
    return int(m.group(1)) if m else None


def door_states(harness):
    """{entry: statename} for the two Emberseer room doors the ritual's event closes."""
    out = {}
    for entry in (GO_EMBERSEER_IN, GO_EMBERSEER_DOORS):
        text = harness.run(f"harness gobject {LEADER} {entry} 120", allow_failure=True)
        m = re.search(r"statename=(\w+)", text)
        out[entry] = m.group(1) if m else None
    return out


def live(harness, entries, rng):
    out = {}
    for entry in entries:
        for guid, row in harness.enemies(LEADER, entry, rng).items():
            if int(row["alive"]):
                out[guid] = row
    return out


def dismiss(harness):
    harness.run(f"harness exec {LEADER} partybot removeall", allow_failure=True)
    time.sleep(2.0)
    for name in party(harness):
        harness.run(f"harness exec {name} partybot remove", allow_failure=True)
    time.sleep(2.0)


def rest(harness, members, label):
    """Wait out of combat until health and mana are back, reviving anyone who died."""
    settle = time.time()
    while time.time() - settle < COMBAT_SETTLE_TIMEOUT:
        if not in_combat(harness):
            break
        time.sleep(5.0)
    else:
        print(f"  no rest after {label}: still in combat ({', '.join(sorted(in_combat(harness)))})")
        return

    start = time.time()
    worst_hp = worst_mana = 100.0
    while time.time() - start < REST_TIMEOUT:
        if in_combat(harness):
            print(f"  rest after {label} interrupted: the group is in combat")
            return
        worst_hp = worst_mana = 100.0
        dead = []
        for m in members:
            info = harness.info(m)
            if not info:
                continue
            if int(info["deathstate"]) != 0:
                dead.append(m)
                continue
            worst_hp = min(worst_hp, 100.0 * float(info["health"]) / float(info["maxhealth"]))
            if int(info.get("powertype", 0)) == 0 and float(info.get("maxpower", 0)) > 0:
                worst_mana = min(worst_mana, 100.0 * float(info["power"]) / float(info["maxpower"]))
        for m in dead:
            harness.run(f"harness exec {m} revive", allow_failure=True)
        if not dead and worst_hp >= REST_HEALTH and worst_mana >= REST_MANA:
            print(f"  rested after {label}: worst hp {worst_hp:.0f}%, mana {worst_mana:.0f}%")
            return
        time.sleep(5.0)
    print(f"  WARN rest after {label} timed out: hp {worst_hp:.0f}%, mana {worst_mana:.0f}%")


def go(harness, spot):
    harness.execute(LEADER, "go xyz %f %f %f %d" % (spot + (UBRS,)))


def gathered(harness, members, spot, radius):
    """Members further than radius from a spot, as name@x,y strings. Empty when all are in."""
    away = []
    for m in members:
        info = harness.info(m)
        if not info or int(info["deathstate"]) != 0:
            continue
        d = math.hypot(float(info["x"]) - spot[0], float(info["y"]) - spot[1])
        if int(info["map"]) != UBRS or d > radius:
            away.append(f"{m}@{float(info['x']):.0f},{float(info['y']):.0f}")
    return away


def wait_gathered(harness, members, spot, radius):
    """None once every living member is within radius of the spot, else who is not.

    Asked to walk first and called over only if that does not work, so a corridor the bots cannot
    manage still shows up as a WARN with names in it.
    """
    away = []
    for attempt in range(2):
        start = time.time()
        while time.time() - start < GATHER_TIMEOUT:
            away = gathered(harness, members, spot, radius)
            if not away:
                return None
            time.sleep(2.0)
        if attempt == 0:
            print(f"  gather: {len(away)} still away after {GATHER_TIMEOUT:.0f}s, calling them over: "
                  f"{away}")
            harness.execute(LEADER, "partybot cometome")
    return away


def stage_at(harness, members, boss_entry, position):
    """Put the party a pull's length back from a boss, on ground with a clean route to it."""
    x, y, z = position
    seen = {}
    for i in range(STAGE_BEARINGS):
        angle = 2.0 * math.pi * i / STAGE_BEARINGS
        spot = (x + math.cos(angle) * STAGE_BACK, y + math.sin(angle) * STAGE_BACK, z)
        go(harness, spot)
        time.sleep(6.0)

        alive = live(harness, [boss_entry], ROOM_RADIUS + STAGE_BACK)
        if not alive:
            continue
        seen = alive
        row = next(iter(alive.values()))
        try:
            route = harness.path(LEADER, float(row["x"]), float(row["y"]), float(row["z"]))
        except Exception:
            continue
        shortfall = float(route.get("shortfall", 999.0))
        kind = route.get("type", "")
        if shortfall <= STAGE_MAX_SHORTFALL and "NORMAL" in kind and \
                not any(flag in kind for flag in BAD_PATH_FLAGS):
            print(f"  staged at bearing {i * 360 // STAGE_BEARINGS} deg, {float(row['dist']):.0f}y out")
            # The bots walked to every bearing tried before this one, and one that was not
            # walkable to the boss leaves them chasing an order through a wall. Drakkisath's
            # first bearing is the far side of his hall's east wall.
            away = wait_gathered(harness, members, spot, 12.0)
            if away:
                print(f"  WARN: not everyone reached the staging point: {away}")
            return alive
    if seen:
        print("  WARN: no bearing had a clean route; staging on the last that could see the boss")
    return seen


def main_tank(harness, members):
    """The main tank, chosen the way the bots choose it: the lowest guid among the tanks."""
    tanks = []
    for name in members:
        detail = harness.info(name)
        if detail and int(detail.get("role", 0)) == ROLE_TANK:
            tanks.append((int(detail["guid"]), name))
    return min(tanks)[1] if tanks else None


def pull(harness, tank, entry, guid, rng, label, name):
    """Have the tank fetch a pack back to the leader rather than walk the raid out to it.

    A boss's hall is cleared from a staging point beside the boss, and walking nine bots to a
    pack on the far side of him is walking them through his aggro radius: the first Drakkisath
    trash clear did exactly that and pulled him with the Dragon Guard.
    """
    if harness.select(LEADER, entry, rng, guid=guid) is None:
        return
    reply = harness.run(f"harness exec {LEADER} partybot pull {tank}", allow_failure=True)
    if "cannot pull" in reply:
        print(f"  {label}: {reply.splitlines()[0] if reply else 'the pull was refused'}")
        return
    start = time.time()
    while time.time() - start < PULL_TIMEOUT:
        row = harness.enemies(LEADER, entry, rng).get(int(guid))
        if not row or not int(row["alive"]):
            return
        if int(row.get("incombat", 0)) and float(row["dist"]) <= PACK_RADIUS:
            print(f"  {label}: pulled {name} to the group in {time.time() - start:.0f}s")
            return
        time.sleep(1.0)
    print(f"  {label}: the pull of {name} did not bring it to the group in {PULL_TIMEOUT:.0f}s")


def fight(harness, members, entries, rng, label, timeout=CLEAR_TIMEOUT, skip=(), watch=None,
          floor_z=None, centre=None, reach=None, pull_tank=None):
    """Kill everything of these entries in range, nearest first, re-ordering the attack each poll.

    floor_z keeps the search to one storey. The Spire's floors are twenty yards apart, so a
    search radius wide enough for a room reaches the room above or below it through the ceiling.
    centre measures rng from a point rather than from the leader, out of a search of reach yards
    around the leader: a boss's hall, cleared from where the leader is staged.

    Returns (error or None, killed).
    """
    killed = 0
    skipped = set(NEVER_PULL) | set(skip)

    def wanted(row):
        if int(row["entry"]) in skipped:
            return False
        if floor_z is not None and abs(float(row["z"]) - floor_z) > FLOOR_TOLERANCE:
            return False
        if centre is not None and math.hypot(float(row["x"]) - centre[0],
                                             float(row["y"]) - centre[1]) > rng:
            return False
        return True

    search = reach if centre is not None and reach else rng
    while True:
        rows = {g: r for g, r in live(harness, entries, search).items() if wanted(r)}
        if not rows:
            return None, killed

        guid, row = min(rows.items(), key=lambda kv: float(kv[1]["dist"]))
        entry = int(row["entry"])
        name = row.get("name", str(entry))
        if pull_tank and not int(row.get("incombat", 0)):
            pull(harness, pull_tank, entry, guid, search, label, name)
        start = time.time()
        last_pct = None
        last_change = time.time()
        while time.time() - start < timeout:
            still = harness.enemies(LEADER, entry, search).get(int(guid))
            if still is None:
                print(f"  {label}: lost {name} (entry {entry}) out of the {search:.0f}y search at "
                      f"{(last_pct or 0) * 10}% health")
                break
            if not int(still["alive"]):
                killed += 1
                break
            if harness.select(LEADER, entry, search) is not None:
                harness.execute(LEADER, "partybot attackstart")
            if watch:
                watch()
            if not standing(harness, members):
                return f"{label}: the party wiped on {name} after {killed} kills", killed
            pct = int(float(still["percent"]) // 10)
            if pct != last_pct:
                last_pct, last_change = pct, time.time()
            elif time.time() - last_change > STALL_SECONDS:
                print(f"  {label}: giving up on {name} (entry {entry}): no progress in "
                      f"{STALL_SECONDS:.0f}s")
                skipped.add(entry)
                break
            time.sleep(POLL)
        else:
            return f"{label}: {name} not dead inside {timeout:.0f}s", killed


def stage_summoners(harness, members):
    """Dragonspire Hall's summoners, counting the adds they got out."""
    if not stage_at(harness, members, NPC_BLACKHAND_SUMMONER, SUMMONER_PAIR):
        return "summoners: no Blackhand Summoner in reach of the staging point"

    summoned = set()

    def watch():
        for guid in live(harness, [NPC_SUMMONED_VETERAN, NPC_SUMMONED_DREADWEAVER], ROOM_RADIUS):
            summoned.add(guid)

    error, killed = fight(harness, members, [ANY_HOSTILE], PACK_RADIUS, "summoners", watch=watch,
                          floor_z=SUMMONER_PAIR[2])
    print(f"  summoners: {killed} killed, {len(summoned)} summoned adds got out")
    rest(harness, members, "summoners")
    return error


def stage_altar(harness, members):
    """The leader clicks the altar; the bots must make up the ritual's three."""
    go(harness, ALTAR_SPOT)
    time.sleep(3.0)
    state = instance_data(harness, TYPE_EMBERSEER)
    if state == DONE:
        return "altar: Emberseer is already done in this instance; run with --fresh"

    away = wait_gathered(harness, members, ALTAR_SPOT, 15.0)
    if away:
        print(f"  WARN altar: not everyone arrived: {away}")
    time.sleep(4.0)

    doors_before = door_states(harness)
    print(f"  altar: doors before the click {doors_before}")

    text = harness.run(f"harness gobject {LEADER} {GO_BLACKROCK_ALTAR} 15 use")
    print("  " + " ".join(line for line in text.splitlines() if line.startswith("gobjectuse")))
    if "used=1" not in text:
        return "altar: the leader's click on the altar was refused"

    # Not TYPE_EMBERSEER: nothing on this server sets it IN_PROGRESS. The ritual's completion is
    # map event 4884, which closes both room doors and sets the Incarcerators on the party, so
    # those are what is watched. The ritual cast is five seconds once the third member joins.
    start = time.time()
    while time.time() - start < 20.0:
        doors = door_states(harness)
        fighting = [g for g, r in live(harness, [NPC_INCARCERATOR], ROOM_RADIUS).items()
                    if int(r.get("incombat", 0))]
        if doors != doors_before or fighting:
            print(f"  altar: ritual completed {time.time() - start:.0f}s after the click: doors "
                  f"{doors}, {len(fighting)} Incarcerators in combat")
            break
        time.sleep(1.0)
    else:
        return ("altar: the ritual did not complete: doors unchanged and no Incarcerator in "
                "combat 20s after the click")

    # Nothing outside the room should join. When something does, where it was standing when it
    # entered combat says whether it was pulled through the ceiling, met by a runner, or walked
    # into by a bot.
    joined = {}
    t0 = time.time()

    def watch():
        for guid, row in live(harness, ALTAR_OUTSIDERS, 70.0).items():
            if int(row.get("incombat", 0)) and guid not in joined:
                joined[guid] = row
                print(f"  altar: {row.get('name')} (entry {row['entry']}) joined "
                      f"{time.time() - t0:.0f}s in at ({float(row['x']):.1f}, "
                      f"{float(row['y']):.1f}, {float(row['z']):.1f}) on {row.get('victim')}")

    # The encounter's own creatures only. Any hostile in range, which is what the trash halls use,
    # reaches the Blackhand Veterans on the floor above through twenty yards of ceiling; two runs
    # ordered the raid onto them and pulled the Spire's upper ring down into the room.
    error, killed = fight(harness, members, [NPC_INCARCERATOR, NPC_EMBERSEER],
                          ROOM_RADIUS, "Emberseer", timeout=BOSS_TIMEOUT, watch=watch)
    print(f"  altar: {len(joined)} creatures from outside the room joined")
    if error:
        return error
    if joined:
        return f"altar: {len(joined)} creatures from outside the room joined the encounter"
    print(f"  Emberseer: {killed} killed")
    rest(harness, members, "Emberseer")
    if live(harness, [NPC_EMBERSEER], ROOM_RADIUS):
        return "altar: the fight ended with Pyroguard Emberseer still alive"
    return None


def stage_rookery(harness, members):
    """Father Flame, the waves and Solakar, scored by eggs hatched."""
    go(harness, ROOKERY_ENTRANCE)
    time.sleep(3.0)
    if instance_data(harness, TYPE_SOLAKAR) == DONE:
        return "rookery: Solakar is already done in this instance; run with --fresh"

    away = wait_gathered(harness, members, ROOKERY_ENTRANCE, 12.0)
    if away:
        print(f"  WARN rookery: not everyone on the entrance strip: {away}")
    whelps_before = set(live(harness, [NPC_ROOKERY_WHELP], 90.0))

    # Hold the bots on the strip while the leader goes to light Father Flame, which is the one
    # place in the room the leader has to stand among the eggs.
    harness.execute(LEADER, "partybot hold")
    go(harness, FATHER_FLAME_SPOT)
    time.sleep(3.0)
    harness.run(f"harness gobject {LEADER} {GO_FATHER_FLAME} 10 use")
    go(harness, ROOKERY_ENTRANCE)
    time.sleep(2.0)
    harness.execute(LEADER, "partybot release")

    start = time.time()
    while time.time() - start < 15.0:
        if instance_data(harness, TYPE_SOLAKAR) in (IN_PROGRESS, DONE):
            break
        time.sleep(1.0)
    else:
        return "rookery: Father Flame did not start the event"

    hatched = set()

    def watch():
        for guid in live(harness, [NPC_ROOKERY_WHELP], 90.0):
            if guid not in whelps_before:
                hatched.add(guid)

    start = time.time()
    while time.time() - start < EVENT_TIMEOUT:
        # The room's own creatures only: a hostile search from the entrance strip reaches the
        # altar hall's idle Incarcerators and Emberseer through the wall.
        error, _ = fight(harness, members, ROOKERY_ENTRIES, ROOM_RADIUS, "rookery",
                         timeout=BOSS_TIMEOUT, watch=watch)
        if error:
            return f"{error} ({len(hatched)} whelps hatched)"
        watch()
        if instance_data(harness, TYPE_SOLAKAR) == DONE and \
                not live(harness, [NPC_SOLAKAR], 90.0):
            print(f"  rookery: Solakar down, {len(hatched)} whelps hatched")
            rest(harness, members, "rookery")
            return None
        time.sleep(POLL)
    return f"rookery: event not finished inside {EVENT_TIMEOUT:.0f}s ({len(hatched)} whelps hatched)"


def stage_stadium(harness, members):
    """Rend's arena from the trigger to Rend, failing on any FAIL of the encounter."""
    go(harness, STADIUM_CENTRE)
    time.sleep(3.0)
    if instance_data(harness, TYPE_STADIUM) == DONE:
        return "stadium: already done in this instance; run with --fresh"

    away = wait_gathered(harness, members, STADIUM_CENTRE, 30.0)
    if away:
        return f"stadium: not everyone on the arena floor before the trigger: {away}"

    harness.execute(LEADER, f"instance setdata {TYPE_STADIUM} {IN_PROGRESS}")
    start = time.time()
    while time.time() - start < EVENT_TIMEOUT:
        state = instance_data(harness, TYPE_STADIUM)
        if state == FAIL:
            return f"stadium: the event FAILED {time.time() - start:.0f}s in (something evaded)"
        if state == DONE:
            print(f"  stadium: done in {time.time() - start:.0f}s")
            rest(harness, members, "stadium")
            return None
        if not standing(harness, members):
            return f"stadium: the party wiped {time.time() - start:.0f}s in"
        if harness.select(LEADER, ANY_HOSTILE, ROOM_RADIUS) is not None:
            harness.execute(LEADER, "partybot attackstart")
        time.sleep(POLL)
    return f"stadium: event not finished inside {EVENT_TIMEOUT:.0f}s"


def stage_boss(harness, members, label, entry, position, trash_first, adds=(), stage=None,
               pull_boss=False):
    if stage:
        go(harness, stage)
        time.sleep(3.0)
        away = wait_gathered(harness, members, stage, 12.0)
        if away:
            print(f"  WARN: not everyone reached the staging point: {away}")
        alive = live(harness, [entry], ROOM_RADIUS + STAGE_BACK)
    else:
        alive = stage_at(harness, members, entry, position)
    if not alive:
        return f"{label}: boss not found alive near {position[:2]}"
    if pull_boss:
        tank = main_tank(harness, members)
        guid, row = next(iter(alive.items()))
        if tank:
            pull(harness, tank, entry, guid, ROOM_RADIUS + STAGE_BACK, label,
                 row.get("name", str(entry)))
    if trash_first:
        # The hall, measured from the boss: Drakkisath's has an Elite and an Assassin twenty six
        # yards from him, a Captain patrolling at thirty and two more packs out to fifty six, none
        # of them within a pack's reach of the staging point, and the patrol walked into the
        # first attempt.
        error, killed = fight(harness, members, [ANY_HOSTILE], HALL_RADIUS, f"{label} trash",
                              skip={entry, *adds}, floor_z=position[2], centre=position,
                              reach=HALL_RADIUS + STAGE_BACK,
                              pull_tank=main_tank(harness, members))
        print(f"  {label}: {killed} trash killed first")
        if error:
            return error
        rest(harness, members, f"{label} trash")
    # The leader stays on the staging point, a pull's length back, and the tanks move the boss
    # about; Drakkisath was dragged to forty eight yards from it and dropped out of a room-sized
    # search at 87 percent.
    error, killed = fight(harness, members, [entry, *adds], ROOM_RADIUS + STAGE_BACK, label,
                          timeout=BOSS_TIMEOUT, floor_z=position[2])
    if error:
        return error
    if live(harness, [entry], ROOM_RADIUS + STAGE_BACK):
        return f"{label}: the boss is still alive after the fight"
    print(f"  {label}: down, {len(standing(harness, members))}/{len(members)} standing")
    rest(harness, members, label)
    return None


def auras_of(harness, member):
    """Aura names on a member, by `.list auras` run as the member, which reads its own selection
    and so its own auras out of combat."""
    text = harness.run(f"harness exec {member} list auras", allow_failure=True)
    return set(re.findall(r"\|h\[([^\]]+)\]\|h", text))


def missing_buffs(harness, members):
    """{member: [buff, ...]} for everyone not yet carrying the raid's group buffs."""
    missing = {}
    for m in members:
        info = harness.info(m)
        if not info or int(info["deathstate"]) != 0:
            continue
        names = auras_of(harness, m)
        want = [BUFF_FORTITUDE]
        if int(info.get("powertype", 0)) == 0 and float(info.get("maxpower", 0)) > 0:
            want.append(BUFF_INTELLECT)
        lacking = [w[0] for w in want if not any(any(n.startswith(b) for n in names) for b in w)]
        if lacking:
            missing[m] = lacking
    return missing


def wait_ready(harness, members, label):
    """Out of combat, rested to full, then the group buffs on everyone.

    Never returns into a fight: a buff wait that ran out while the group was still fighting a
    patrol handed the next pull a raid at half health and no buffs, and it wiped on it.
    """
    start = time.time()
    while in_combat(harness):
        if not standing(harness, members):
            return "wiped"
        if time.time() - start > EVENT_TIMEOUT:
            print(f"  WARN {label}: still in combat after {EVENT_TIMEOUT:.0f}s")
            break
        time.sleep(3.0)
    rest(harness, members, label)
    start = time.time()
    missing = {}
    while time.time() - start < BUFF_TIMEOUT:
        missing = missing_buffs(harness, members)
        if not missing:
            print(f"  {label}: buffed in {time.time() - start:.0f}s")
            rest(harness, members, f"{label} buffs")
            return None
        time.sleep(5.0)
    print(f"  WARN {label}: still unbuffed after {BUFF_TIMEOUT:.0f}s: {missing}")
    return missing


def stage_drakkisath(harness, members):
    """General Drakkisath and his two guards, fought in his hall with the rest of it dead.

    Boss only: main() has despawned every pack and patrol of the hall and its corridor and formed
    the raid in the hall, thirty eight yards from him. The main tank pulls him to the raid, the
    off-tank takes both guards, and the damage dealers kill one guard, then the other, then him.
    The kill order is re-issued every poll, and the boss's tank is the one bot expected to ignore
    it.
    """
    label = "Drakkisath"
    tank = main_tank(harness, members)
    if not tank:
        return f"{label}: no tank in the raid"

    go(harness, DRAKKISATH_HALL)
    time.sleep(3.0)
    away = wait_gathered(harness, members, DRAKKISATH_HALL, 12.0)
    if away:
        print(f"  WARN: not everyone reached the hall: {away}")

    search = 100.0
    left = {}
    for guid, row in live(harness, [ANY_HOSTILE], DRAKKISATH_HALL_RADIUS + 60.0).items():
        if abs(float(row["z"]) - DRAKKISATH[2]) > FLOOR_TOLERANCE:
            continue
        if math.hypot(float(row["x"]) - DRAKKISATH_HALL_CENTRE[0],
                      float(row["y"]) - DRAKKISATH_HALL_CENTRE[1]) > DRAKKISATH_HALL_RADIUS:
            continue
        left[row.get("name", row["entry"])] = left.get(row.get("name", row["entry"]), 0) + 1
    print(f"  {label}: alive in the hall: {left}")
    if left != {"General Drakkisath": 1, "Chromatic Elite Guard": 2}:
        return f"{label}: the hall is not down to him and his guards: {left}"

    if wait_ready(harness, members, label) == "wiped":
        return f"{label}: the party wiped before the pull"
    unbuffed = [m for m, lacking in missing_buffs(harness, members).items() if BUFF_FORTITUDE[0] in lacking]
    print(f"  {label}: Fortitude on {len(members) - len(unbuffed)}/{len(members)} before the pull;"
          f" without: {unbuffed}")

    boss = live(harness, [NPC_DRAKKISATH], search)
    guards = live(harness, [NPC_CHROMATIC_ELITE_GUARD], search)
    boss_guid, boss_row = next(iter(boss.items()))
    print(f"  {label}: {len(guards)} guards up, {float(boss_row['dist']):.0f}y out; {tank} pulls")
    pull(harness, tank, NPC_DRAKKISATH, boss_guid, search, label, boss_row.get("name", "Drakkisath"))

    start = time.time()
    last_snapshot = 0.0
    target = None
    deaths = {}
    joined = {}
    westmost = 999.0
    while time.time() - start < DRAKKISATH_TIMEOUT:
        now = time.time() - start
        boss = live(harness, [NPC_DRAKKISATH], search)
        guards = live(harness, [NPC_CHROMATIC_ELITE_GUARD], search)
        if not boss:
            break

        for m in members:
            if m not in deaths and int((harness.info(m) or {"deathstate": 1})["deathstate"]) != 0:
                deaths[m] = now
                print(f"  {label}: {m} died at {now:.0f}s")
        if not standing(harness, members):
            return f"{label}: the party wiped {now:.0f}s in, {len(guards)} guards left"

        for guid, row in live(harness, DRAKKISATH_HALL_TRASH, 90.0).items():
            if int(row.get("incombat", 0)) and guid not in joined:
                joined[guid] = row
                print(f"  {label}: {row.get('name')} joined at {now:.0f}s from "
                      f"({float(row['x']):.0f}, {float(row['y']):.0f}) on {row.get('victim')}")

        brow = next(iter(boss.values()))
        westmost = min(westmost, float(brow["x"]))
        if now > 20.0 and not int(brow.get("incombat", 0)):
            return (f"{label}: he reset {now:.0f}s in at {float(brow['percent']):.0f}% with "
                    f"{len(standing(harness, members))}/{len(members)} standing")

        # One guard at a time, the weaker first, held until it dies; then him.
        if target is None or (target[1] not in guards and target[0] == NPC_CHROMATIC_ELITE_GUARD):
            if guards:
                g = min(guards.items(), key=lambda kv: float(kv[1]["percent"]))
                target = (NPC_CHROMATIC_ELITE_GUARD, g[0])
            else:
                target = (NPC_DRAKKISATH, next(iter(boss)))
        if harness.select(LEADER, target[0], search, guid=target[1]) is not None:
            harness.execute(LEADER, "partybot attackstart")

        if now - last_snapshot >= SNAPSHOT_EVERY:
            last_snapshot = now
            parts = [f"boss {float(brow['percent']):.0f}% on {brow.get('victim')} at "
                     f"({float(brow['x']):.0f},{float(brow['y']):.0f})"]
            for g, row in sorted(guards.items()):
                parts.append(f"guard {float(row['percent']):.0f}% on {row.get('victim')}")
            low = []
            for m in members:
                info = harness.info(m)
                if info and int(info["deathstate"]) == 0:
                    hp = 100.0 * float(info["health"]) / float(info["maxhealth"])
                    if hp < 50.0:
                        low.append(f"{m} {hp:.0f}%")
            if low:
                parts.append("low: " + ", ".join(low))
            print(f"  {label} {now:4.0f}s: " + "; ".join(parts))
        time.sleep(POLL)
    else:
        return f"{label}: not dead inside {DRAKKISATH_TIMEOUT:.0f}s"

    took = time.time() - start
    print(f"  {label}: down in {took:.0f}s, {len(standing(harness, members))}/{len(members)} "
          f"standing, deaths {deaths or 'none'}, westmost x {westmost:.0f}, "
          f"{len(joined)} hall mobs joined")
    rest(harness, members, label)
    return None


def describe_raid(harness, members):
    """Gear every bot by the guild manager's Gear Up pass, then print what it is and how it is
    specced, so a fight goes into the log alongside the raid that fought it."""
    # Armour cannot be changed in combat, and a bot that has just arrived can be in it for a few
    # seconds; Gear Up refuses those rather than half dressing them.
    start = time.time()
    while in_combat(harness) and time.time() - start < COMBAT_SETTLE_TIMEOUT:
        time.sleep(3.0)
    for m in members:
        outfit = ""
        for _ in range(10):
            text = harness.run(f"harness equipnew {m} outfit reset", allow_failure=True)
            outfit = next((l for l in text.splitlines() if l.startswith("outfit ")), text.strip())
            if outfit.startswith("outfit "):
                break
            time.sleep(3.0)
        info = harness.info(m) or {}
        talents = harness.run(f"harness talents {m}", allow_failure=True)
        summary = dict(re.findall(r"(\w+)=(\S+)", next(
            (l for l in talents.splitlines() if l.startswith("talents ")), "")))
        tabs = [dict(re.findall(r"(\w+)=(\S+)", l)) for l in talents.splitlines()
                if l.startswith("tab ")]
        tabs.sort(key=lambda t: int(t.get("page", 0)))
        build = "/".join(t.get("spent", "?") for t in tabs)
        items = harness.run(f"harness items {m}", allow_failure=True)
        ranged = "equipped slot=17 " in items
        print(f"  {m}: role {info.get('role', '?')} spec {info.get('spec', '?')} {build} "
              f"free={summary.get('free', '?')} illegal={summary.get('illegal', '?')} "
              f"ranged={int(ranged)}; {outfit}")


STAGES = {
    "summoners": stage_summoners,
    "altar": stage_altar,
    "rookery": stage_rookery,
    "stadium": stage_stadium,
    "beast": lambda h, m: stage_boss(h, m, "The Beast", NPC_THE_BEAST, BEAST, False),
    # Fought where he stands, with no trash cleared. His hall's packs are on the far side of him
    # from the way in, and the pull command lifts the puller's aggro rule for the trip, so
    # fetching them walks the puller past him. Pulling him east instead needs a ranged puller:
    # a warrior with no bow body-pulled him and both guards and died on the walk home.
    "drakkisath": stage_drakkisath,
}


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--only", default="", help="comma separated stages: " + ",".join(STAGES))
    parser.add_argument("--level", type=int, default=LEVEL)
    parser.add_argument("--fresh", action="store_true", help="unbind and start a new instance")
    parser.add_argument("--keep", action="store_true", help="leave the raid in the world afterwards")
    args = parser.parse_args()

    wanted = [s for s in args.only.split(",") if s] or list(STAGES)
    unknown = [s for s in wanted if s not in STAGES]
    if unknown:
        print(f"unknown stages: {unknown}")
        return 2

    global LEADER

    # Two copies share a leader, so a second one quietly merges both raids into one instance and
    # reports on a fight neither of them set up.
    lock = open("/tmp/test_ubrs.lock", "w")
    try:
        fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
    except BlockingIOError:
        print("another test_ubrs.py is running; refusing to share its leader")
        return 2

    harness = Harness.from_env()

    # A leader of its own, so a suite that logs Harnessbot in mid-run cannot take this raid's
    # leader out of the world. The second-to-last name in the corpse run pool, because
    # test_wipe_recovery's --own-leader takes the last.
    import test_corpse_runs_live as pool
    index = len(pool.LEADER_NAMES) - 2
    LEADER = pool.LEADER_NAMES[index]
    account = f"{pool.LEADER_ACCOUNT_PREFIX}{index}"
    harness.run(f"account create {account} {pool.LEADER_PASSWORD}", allow_failure=True)
    harness.run(f"account set gmlevel {account} 6", allow_failure=True)
    if harness.info(LEADER) is None:
        harness.run(f"harness createchar {account} {LEADER} "
                    f"{pool.LEADER_RACE} {pool.LEADER_CLASS} 0", allow_failure=True)
    harness.login(LEADER)
    harness.run(f"harness exec {LEADER} character level {LEADER} {args.level}", allow_failure=True)
    for _ in range(20):
        if harness.info(LEADER):
            break
        time.sleep(1.0)
        try:
            harness.login(LEADER)
        except Exception:
            pass
    harness.run(f"harness exec {LEADER} revive", allow_failure=True)
    dismiss(harness)

    if args.fresh:
        harness.execute(LEADER, "go xyz %f %f %f %d" % OUTSIDE)
        time.sleep(3.0)
        harness.execute(LEADER, "instance unbind all")
        time.sleep(2.0)

    # A Drakkisath run starts the raid outside his room, as a group would arrive there. Formed
    # on Blackrock Mountain instead, the bots are added among its hostiles, come out in combat
    # and cannot be dressed, and one was left fighting outside when the leader went in.
    if wanted == ["drakkisath"]:
        # Boss only: the hall and corridor as a group leaves them, every pack and patrol dead.
        # Only trash entries are named, so the despawn cannot reach him or his guards.
        trash = sorted(set(DRAKKISATH_HALL_TRASH) | set(DRAKKISATH_CORRIDOR_ENTRIES))
        for spot, radius in ((DRAKKISATH_HALL_CENTRE, DRAKKISATH_HALL_RADIUS + 15.0),
                             (DRAKKISATH_CORRIDOR, DRAKKISATH_CORRIDOR_RADIUS)):
            go(harness, spot)
            time.sleep(4.0)
            for entry in trash:
                harness.run(f"harness despawn {LEADER} {entry} {radius:.0f}", allow_failure=True)
        go(harness, DRAKKISATH_HALL)
        time.sleep(5.0)

    print(f"forming: {', '.join(COMPOSITION)} at level {args.level}")
    for spec in COMPOSITION:
        harness.execute(LEADER, f"partybot add {spec} {args.level}")
        time.sleep(1.5)
    time.sleep(4.0)
    members = party(harness)
    if len(members) != len(COMPOSITION):
        print(f"FAIL setup: expected {len(COMPOSITION)} bots, got {sorted(members)}")
        dismiss(harness)
        return 1
    print(f"raid: {sorted(members)}")
    describe_raid(harness, members)

    results = []
    for name in wanted:
        print(f"stage {name}")
        try:
            error = STAGES[name](harness, members)
        except Exception as exc:
            error = f"{name}: harness error {exc}"
        results.append((name, error))
        print(f"  {'FAIL ' + error if error else 'PASS'}")
        for m in members:
            harness.run(f"harness exec {m} revive", allow_failure=True)

    print("summary:")
    for name, error in results:
        print(f"  {name:11} {'FAIL ' + error if error else 'PASS'}")

    if not args.keep:
        dismiss(harness)
    return 1 if any(error for _, error in results) else 0


if __name__ == "__main__":
    sys.exit(main())
