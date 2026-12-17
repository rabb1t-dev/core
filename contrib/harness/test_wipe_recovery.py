#!/usr/bin/env python3
"""Check that party bots recover from death on their own.

Two cases matter and they fail in opposite directions. A partial wipe should be
recovered by the surviving healer, with nobody releasing. A full wipe leaves nobody
to cast anything, so bots have to release and get themselves back on their feet,
which is the case that used to leave the whole group on the floor permanently.

A third case is the one a player actually lives through: the leader dies with the group and
releases. The bots should then stay ghosts, walk back behind the leader's ghost at the same
ghost speed, and stand up at their own bodies once the leader has, rather than rising on their
own and being fetched back to the graveyard alive.

Run on the server host, with VMANGOS_SOAP_USER and VMANGOS_SOAP_PASSWORD set to a
GM account: python3 test_wipe_recovery.py
"""

import sys
import time

from vmangos_harness import Harness

LEADER = "Harnessbot"

# Player::DeathState, as reported by .harness info.
ALIVE = 0
CORPSE = 2
GHOST = 3

CLASS_PRIEST = 5

# Open ground in the Barrens, a short walk from its graveyard. Recovery now costs a corpse
# run, so where the group dies decides how long the test takes: left to inherit whatever
# position the leader was last driven to, this suite once attempted a seventeen hundred yard
# run across Silithus and timed out while the bots were still walking, correctly.
HOME = (-600, -2515, 92, 1)

# Must exceed PartyBot.DeathRecoveryTimeout plus a margin for the ten second cast.
RECOVERY_TIMEOUT = 180.0

# Where the leader-led wipe happens: two hundred yards of clean mesh from the Crossroads
# graveyard that HOME sits beside, which is far enough that a bot going its own way and a bot
# following the leader end up in different places.
WIPE_SPOT = (-800.0, -2550.0, 95.0, 1)

# Death.Ghost.RunSpeed.World on the dev server, as a rate against normal running.
GHOST_SPEED = 3.0

# How near the leader a following ghost has to be to count as with them. Bots stand four yards
# back; the slack is for the half second it takes them to notice the leader moved.
WITH_LEADER = 25.0

# The step the leader's ghost is moved in. Well inside the eighty yards a bot will trail before
# giving up on the leader, so the walk tests following and not the fallback.
LEG = 25.0


def bots(harness):
    """Group members other than the leader, keyed by name."""
    info = harness.info(LEADER)
    if not info:
        return {}
    return {m["name"]: m for m in info["members_detail"] if m["name"] != LEADER}


def wait_until(harness, predicate, timeout, description, interval=2.0):
    """Poll the roster until predicate holds. Returns an error string, or None."""
    deadline = time.time() + timeout
    members = {}
    while time.time() < deadline:
        members = bots(harness)
        if members and predicate(members):
            return None
        time.sleep(interval)

    states = {n: m["deathstate"] for n, m in sorted(members.items())}
    return f"timed out waiting for {description}; deathstates were {states}"


def states(members):
    return [int(m["deathstate"]) for m in members.values()]


def reset(harness):
    """Clear the roster.

    partybot remove only removes the selected player, and a character with nothing
    selected counts as selecting itself, so each bot has to be told individually.
    """
    deadline = time.time() + 90.0
    while time.time() < deadline:
        current = bots(harness)
        if not current:
            return None
        for name in current:
            harness.run(f"harness exec {name} partybot remove", allow_failure=True)
        time.sleep(3.0)
    return f"roster would not clear; {sorted(bots(harness))} remain"


def setup(harness, composition):
    # The leader is an ordinary headless character with no recovery of its own, so a
    # previous full wipe would otherwise leave it dead for every later run.
    harness.execute(LEADER, "revive")
    harness.execute(LEADER, "go xyz %d %d %d %d" % HOME)
    time.sleep(2.0)

    error = reset(harness)
    if error:
        return {}, error

    for role in composition:
        harness.execute(LEADER, f"partybot add {role}")
        time.sleep(1.0)

    expected = len(composition)
    error = wait_until(
        harness,
        lambda m: len(m) == expected and all(s == ALIVE for s in states(m)),
        90.0,
        f"{expected} live bots",
    )
    return bots(harness), error


def kill(harness, names):
    """Kill the named bots and confirm they actually went down.

    Without the confirmation a failure to land the kill would look identical to a
    perfect recovery.
    """
    for name in names:
        harness.execute(name, "die")

    return wait_until(
        harness,
        lambda m: all(int(m[n]["deathstate"]) != ALIVE for n in names if n in m),
        30.0,
        "the kills to land",
        interval=0.5,
    )


def test_partial_wipe(harness):
    """A surviving healer should resurrect the dead, so nobody releases."""
    # A priest rather than "healer", which also rolls druids, whose only resurrection
    # is Rebirth on a thirty minute cooldown.
    members, error = setup(harness, ["priest", "dps", "dps"])
    if error:
        return [f"partial wipe setup: {error}"]

    healer = next(n for n, m in members.items() if m["class"] == str(CLASS_PRIEST))
    victims = [n for n in members if n != healer]

    error = kill(harness, victims)
    if error:
        return [f"partial wipe: {error}"]

    released = set()

    def recovered(current):
        released.update(
            n for n in victims if int(current[n]["deathstate"]) == GHOST
        )
        return all(int(current[n]["deathstate"]) == ALIVE for n in victims)

    error = wait_until(harness, recovered, RECOVERY_TIMEOUT, "a healer resurrection")

    failures = []
    if error:
        failures.append(f"partial wipe: {error}")
    if released:
        failures.append(
            f"partial wipe: {sorted(released)} released despite a live healer in range"
        )
    return failures


def test_full_wipe(harness):
    """With nobody left standing, bots must release and recover unaided.

    Either route counts. Walking back to the corpse is the good one and the spirit
    healer is the deadlock breaker behind it; what matters is that nobody is left on
    the floor.
    """
    members, error = setup(harness, ["priest", "dps", "dps"])
    if error:
        return [f"full wipe setup: {error}"]

    error = kill(harness, list(members))
    if error:
        return [f"full wipe: {error}"]
    harness.execute(LEADER, "die")

    # Releasing is the part that never used to happen, so assert it on the way through
    # rather than only checking that everyone ended up alive somehow.
    released = set()

    def all_released(current):
        released.update(n for n in current if int(current[n]["deathstate"]) == GHOST)
        return released >= set(members)

    error = wait_until(harness, all_released, 90.0, "every bot to release", interval=1.0)
    failures = []
    if error:
        failures.append(f"full wipe: {error}")
        return failures

    error = wait_until(
        harness,
        lambda m: all(s == ALIVE for s in states(m)),
        RECOVERY_TIMEOUT,
        "every bot to get back on its feet",
    )
    if error:
        failures.append(f"full wipe: {error}")
    return failures


def position(info):
    return float(info["x"]), float(info["y"]), float(info["z"])


def distance(a, b):
    return sum((p - q) ** 2 for p, q in zip(a, b)) ** 0.5


def ghosts(harness, names):
    """Fresh info for each bot, keyed by name. A bot mid teleport reads as missing."""
    return {n: i for n in names if (i := harness.info(n))}


def check_ghost_speed(info, who):
    speed = float(info.get("runspeed", "nan"))
    if abs(speed - GHOST_SPEED) > 0.01:
        return f"{who} runs at {speed:.2f} as a ghost, expected {GHOST_SPEED:.2f}"
    return None


def kill_and_release_leader(harness):
    """Kill the leader and press release for it. Returns an error string, or None.

    A death is JUST_DIED until the next world update turns it into a corpse, and release is
    refused before then, exactly as it is for a client.
    """
    harness.execute(LEADER, "die")
    deadline = time.time() + 10.0
    while time.time() < deadline:
        if int(harness.info(LEADER)["deathstate"]) == CORPSE:
            harness.execute(LEADER, "release")
            return None
        time.sleep(0.2)
    return "the leader never became a corpse to release"


def test_wipe_with_leader(harness):
    """The leader dies too and releases: the group goes back as ghosts, together.

    The leader here is headless and cannot press release, so .harness exec release stands in
    for the button. Its ghost is walked back in short legs, and at every leg every bot has to be
    a ghost beside it; then the leader is stood up at its body and every bot has to rise at its
    own, not at the graveyard.
    """
    members, error = setup(harness, ["priest", "dps", "dps"])
    if error:
        return [f"leader wipe setup: {error}"]
    names = sorted(members)

    # A near teleport lands on the next world update rather than inside the command, so the
    # leader's position is read on every poll and never taken straight after the order.
    harness.teleport(LEADER, *WIPE_SPOT)

    def gathered(current):
        spot = position(harness.info(LEADER))
        if distance(spot, WIPE_SPOT[:3]) > 10.0:
            return False
        infos = ghosts(harness, current)
        return len(infos) == len(names) and all(
            distance(position(i), spot) < 30.0 for i in infos.values())

    error = wait_until(harness, gathered, 60.0, "the bots to join the leader at the wipe spot")
    if error:
        return [f"leader wipe: {error}"]

    corpses = {n: position(i) for n, i in ghosts(harness, names).items()}

    error = kill(harness, names)
    if error:
        return [f"leader wipe: {error}"]
    error = kill_and_release_leader(harness)
    if error:
        return [f"leader wipe: {error}"]

    failures = []
    leader = harness.info(LEADER)
    if int(leader["deathstate"]) != GHOST:
        return [f"leader wipe: the leader did not release, deathstate {leader['deathstate']}"]
    error = check_ghost_speed(leader, "the leader")
    if error:
        failures.append(f"leader wipe: {error}")

    risen_early = set()

    def watch(infos):
        risen_early.update(n for n, i in infos.items() if int(i["deathstate"]) == ALIVE)

    def all_beside_leader(_current):
        here = position(harness.info(LEADER))
        infos = ghosts(harness, names)
        watch(infos)
        return len(infos) == len(names) and all(
            int(i["deathstate"]) == GHOST and int(i["map"]) == WIPE_SPOT[3] and
            distance(position(i), here) < WITH_LEADER for i in infos.values())

    error = wait_until(harness, all_beside_leader, 30.0,
                       "every bot to release and stand beside the leader's ghost", interval=1.0)
    if error:
        return failures + [f"leader wipe: {error}"]

    for name, info in ghosts(harness, names).items():
        error = check_ghost_speed(info, name)
        if error:
            failures.append(f"leader wipe: {error}")

    # A leader standing still at the graveyard is a group standing still at the graveyard. The
    # old behaviour was to walk off and stand up at the bodies, so give that the time it took.
    hold_until = time.time() + 15.0
    while time.time() < hold_until:
        if not all_beside_leader(None):
            here = position(harness.info(LEADER))
            where = {n: (i["deathstate"], round(distance(position(i), here)))
                     for n, i in ghosts(harness, names).items()}
            return failures + [f"leader wipe: bots left a stationary leader's ghost: {where}"]
        time.sleep(1.0)

    route = harness.path(LEADER, *WIPE_SPOT[:3])
    if route["type"] != "NORMAL":
        return failures + [f"leader wipe: no route back from the graveyard, {route['type']}"]

    legs = []
    walked = 0.0
    for a, b in zip(route["points"], route["points"][1:]):
        walked += distance(a, b)
        if walked >= LEG:
            legs.append(b)
            walked = 0.0
    legs.append(route["points"][-1])

    # Near the end each bot hands over to its own run and stops anywhere inside its reclaim
    # radius, which can leave it further from the leader than a follower stands. That is a bot
    # that has arrived, and still has to be a ghost.
    def keeping_up(_current):
        here = position(harness.info(LEADER))
        infos = ghosts(harness, names)
        watch(infos)
        return len(infos) == len(names) and all(
            int(i["deathstate"]) == GHOST and int(i["map"]) == WIPE_SPOT[3] and
            (distance(position(i), here) < WITH_LEADER or
             distance(position(i), corpses[n]) < 42.0) for n, i in infos.items())

    for i, (x, y, z) in enumerate(legs):
        harness.teleport(LEADER, x, y, z, WIPE_SPOT[3])
        error = wait_until(harness, keeping_up, 20.0,
                           f"every bot to keep up with the leader at leg {i + 1} of {len(legs)}",
                           interval=0.5)
        if error:
            return failures + [f"leader wipe: {error}"]

    if risen_early:
        failures.append(f"leader wipe: {sorted(risen_early)} rose before the leader did")

    # At the bodies, still a group of ghosts. Every one is inside its reclaim radius by now and
    # would stand up if it were deciding for itself.
    time.sleep(5.0)
    infos = ghosts(harness, names)
    watch(infos)
    if risen_early:
        failures.append(f"leader wipe: {sorted(risen_early)} rose while the leader was a ghost")

    harness.execute(LEADER, "revive")

    def all_risen_at_bodies(_current):
        infos = ghosts(harness, names)
        return len(infos) == len(names) and all(
            int(i["deathstate"]) == ALIVE for i in infos.values())

    # The reclaim delay starts at release and is thirty seconds for a first death, usually spent
    # by the end of the walk; it doubles for each recent death, up to two minutes.
    error = wait_until(harness, all_risen_at_bodies, 150.0, "every bot to rise once the leader had",
                       interval=1.0)
    if error:
        return failures + [f"leader wipe: {error}"]

    for name, info in ghosts(harness, names).items():
        off = distance(position(info), corpses[name])
        if off > 45.0:
            failures.append(f"leader wipe: {name} rose {off:.0f} yards from its body, "
                            f"which is a spirit healer rather than a corpse run")
        speed = float(info.get("runspeed", "nan"))
        if abs(speed - 1.0) > 0.01:
            failures.append(f"leader wipe: {name} kept a run speed of {speed:.2f} after rising")

    # Twice over, because a rate that compounds on each release would only show on the second.
    leader = harness.info(LEADER)
    if abs(float(leader["runspeed"]) - 1.0) > 0.01:
        failures.append(f"leader wipe: the leader kept a run speed of {leader['runspeed']} after rising")
    error = kill_and_release_leader(harness) or check_ghost_speed(
        harness.info(LEADER), "the leader on a second release")
    if error:
        failures.append(f"leader wipe: {error}")
    harness.execute(LEADER, "revive")

    return failures


def main():
    global LEADER
    harness = Harness.from_env()

    # --own-leader runs under a leader of its own, so this suite can share the server with one
    # that holds Harnessbot. It is the last name in the corpse run suite's pool, on that pool's
    # account for it: the first name in the pool is Harnessbot itself, and provisioning it means
    # a level command that briefly takes another suite's leader out of the world.
    args = sys.argv[1:]
    if "--own-leader" in args:
        args.remove("--own-leader")
        import test_corpse_runs_live as pool
        index = len(pool.LEADER_NAMES) - 1
        LEADER = pool.LEADER_NAMES[index]
        account = f"{pool.LEADER_ACCOUNT_PREFIX}{index}"
        harness.run(f"account create {account} {pool.LEADER_PASSWORD}", allow_failure=True)
        harness.run(f"account set gmlevel {account} 6", allow_failure=True)
        if harness.info(LEADER) is None:
            harness.run(f"character erase {LEADER}", allow_failure=True)
            harness.run(f"harness createchar {account} {LEADER} "
                        f"{pool.LEADER_RACE} {pool.LEADER_CLASS} 0", allow_failure=True)

    harness.login(LEADER)
    harness.execute(LEADER, f"character level {LEADER} 60")
    # Changing level takes the character out of the world for a moment, and on a fresh login
    # the first revive lands in that gap and finds nobody.
    deadline = time.time() + 30.0
    while harness.info(LEADER) is None and time.time() < deadline:
        time.sleep(1.0)

    only = args
    failures = []
    for test in (test_partial_wipe, test_full_wipe, test_wipe_with_leader):
        if only and test.__name__ not in only:
            continue
        print(f"running {test.__name__}")
        results = test(harness)
        print(f"  {'ok' if not results else 'failed'}")
        failures.extend(results)

    reset(harness)
    harness.execute(LEADER, "revive")

    for failure in failures:
        print(f"FAIL: {failure}")
    print("PASS" if not failures else "FAILED")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
