#!/usr/bin/env python3
"""Send a thirty-nine bot roster at Onyxia and require a kill with no deaths.

The verdict is KILLED, WIPED or STALEMATE, as in the Molten Core suite, but a kill is not a pass
on its own: the goal for this encounter is a clean kill, so every death is counted and a kill with
deaths is reported as KILLED_WITH_DEATHS and fails.

Phase is read from outside, without asking the script: above 65 percent on the ground is phase
one, off the ground (z more than four yards above her spawn) is phase two, and on the ground at or
below 40 percent is phase three. A death is recorded with the phase it happened in, because the
fix for a phase two death (deep breath, fireball splash, whelps) has nothing in common with the
fix for a phase three one (fear, fissures, tail).

Run on the server host, with VMANGOS_SOAP_USER and VMANGOS_SOAP_PASSWORD set to a GM account:
  . ~/.vmangos-harness.env
  python3 contrib/harness/test_onyxia.py
  python3 contrib/harness/test_onyxia.py --pulls 3
"""

import argparse
import collections
import sys
import time

from vmangos_harness import Harness, CommandError

LEADER = "Harnessbot"

ONY_MAP = 249
ONYXIA = 10184
WHELP = 11262
SPAWN_Z = -86.71

# Inside the room on its south-west side, seventy yards from her spawn: past the fifty eight yard
# zone pull, clear of the south pit's eggs (x at or below minus eighty six, trap radius ten) and
# inside the x of minus ninety five that she treats as a leash.
STAGING = (-70.0, -215.0, -84.5)

RAID_SIZE = 39
POLL = 2.0
SUMMON_TIMEOUT = 300.0
REST_TIMEOUT = 300.0
FIGHT_TIMEOUT = 900.0

REST_MANA = 90.0
REST_HEALTH = 95.0

_harness = None


def fatal(message):
    print(f"FAIL {message}")
    if _harness is not None:
        _harness.run("raidguild dismiss", allow_failure=True)
    sys.exit(1)


def info(harness, who):
    try:
        return harness.info(who)
    except CommandError:
        return None


def members(harness):
    current = info(harness, LEADER)
    if not current:
        return {}
    return {m["name"]: m for m in current.get("members_detail", []) if m["name"] != LEADER}


def wait_for(harness, predicate, timeout, what):
    deadline = time.time() + timeout
    last = None
    while time.time() < deadline:
        last = members(harness)
        ok, detail = predicate(last)
        if ok:
            return last, None
        time.sleep(POLL)
    return last, f"{what}: {detail}"


def summon_raid(harness):
    harness.run("raidguild reload")
    harness.run(f"raidguild summon {LEADER}")

    def seated(current):
        on_map = [m for m in current.values() if int(m.get("map", 0)) == ONY_MAP]
        return (len(on_map) >= RAID_SIZE,
                f"{len(on_map)} of {RAID_SIZE} on map {ONY_MAP} ({len(current)} in the raid)")

    return wait_for(harness, seated, SUMMON_TIMEOUT, "the roster never assembled")


def find_tank(harness, names):
    """The main tank, chosen the way the bots choose it: the lowest guid among tanks."""
    tanks = []
    for name in names:
        detail = info(harness, name)
        if detail and int(detail.get("role", 0)) == 3:
            tanks.append((int(detail["guid"]), name))
    tanks.sort()
    return (tanks[0][1] if tanks else None), [t[1] for t in tanks]


def revive_all(harness, names):
    for name in names:
        detail = info(harness, name)
        if detail and not int(detail.get("alive", 1)):
            harness.execute(LEADER, f"revive {name}")


def rest(harness, names):
    def rested(current):
        waiting = []
        for name in names:
            detail = info(harness, name)
            if not detail:
                continue
            if int(detail.get("incombat", 0)):
                waiting.append(f"{name} in combat")
                continue
            if not int(detail.get("alive", 0)):
                waiting.append(f"{name} dead")
                continue
            health = 100.0 * int(detail["health"]) / max(1, int(detail["maxhealth"]))
            if health < REST_HEALTH:
                waiting.append(f"{name} {health:.0f}% hp")
            if int(detail.get("powertype", 0)) == 0:
                mana = 100.0 * int(detail["power"]) / max(1, int(detail["maxpower"]))
                if mana < REST_MANA:
                    waiting.append(f"{name} {mana:.0f}% mana")
        return (not waiting, ", ".join(waiting[:4]) +
                (f" (+{len(waiting) - 4})" if len(waiting) > 4 else ""))

    return wait_for(harness, rested, REST_TIMEOUT, "the raid never topped up")


def phase_of(row):
    if not int(row["alive"]):
        return "dead"
    if float(row["z"]) > SPAWN_Z + 4.0:
        return "P2"
    pct = float(row["percent"])
    if pct > 65.0:
        return "P1"
    if pct <= 40.0:
        return "P3"
    return "P2"


def watch(harness, tank):
    started = time.time()
    deadline = started + FIGHT_TIMEOUT
    deaths = []
    alive_before = None
    phase_time = collections.Counter()
    last_phase = None
    engaged = False
    max_phase = "P1"

    while time.time() < deadline:
        mobs = harness.enemies(LEADER, ONYXIA, 300.0)
        if not mobs:
            time.sleep(POLL)
            continue
        guid, row = next(iter(mobs.items()))
        phase = phase_of(row)
        whelps = [w for w in harness.enemies(LEADER, WHELP, 300.0).values() if int(w["alive"])]

        current = members(harness)
        alive_now = {n for n, m in current.items() if int(m.get("alive", 0))}
        if alive_before is not None:
            for name in sorted(alive_before - alive_now):
                deaths.append((round(time.time() - started, 1), name, phase))
                print(f"  DEATH {name} in {phase} at {row['percent']}%")
        alive_before = alive_now

        in_combat = int(row["incombat"])
        engaged = engaged or in_combat
        t = round(time.time() - started, 1)
        if phase != last_phase:
            print(f"  t={t:6.1f} phase -> {phase}")
            last_phase = phase
        if phase in ("P2", "P3") and phase > max_phase:
            max_phase = phase
        phase_time[phase] += POLL

        print(f"  t={t:6.1f} {phase} hp={float(row['percent']):5.1f}% "
              f"pos=({float(row['x']):.0f},{float(row['y']):.0f},{float(row['z']):.0f}) "
              f"victim={row.get('victim', '-')[:12]:12} whelps={len(whelps):2} "
              f"alive={len(alive_now):2}/{len(current)}")

        if phase == "dead":
            return "KILLED", deaths, max_phase
        if not alive_now:
            return "WIPED", deaths, max_phase
        if engaged and not in_combat:
            # Combat dropped with her alive: an evade (leash or a wipe the raid did not notice).
            return "EVADED", deaths, max_phase
        if not engaged and t > 45.0:
            return "NEVER_PULLED", deaths, max_phase

        time.sleep(POLL)

    return "STALEMATE", deaths, max_phase


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--pulls", type=int, default=1)
    parser.add_argument("--keep", action="store_true",
                        help="leave the raid in the world afterwards")
    args = parser.parse_args()

    global _harness
    harness = Harness.from_env()
    _harness = harness
    harness.login(LEADER)
    harness.execute(LEADER, "gm on")
    harness.execute(LEADER, "gm visible off")
    harness.teleport(LEADER, *STAGING, ONY_MAP)
    time.sleep(3.0)

    current, error = summon_raid(harness)
    if error:
        fatal(error)
    names = sorted(current)
    print(f"raid assembled: {len(names)} members on map {ONY_MAP}")

    tank, tanks = find_tank(harness, names)
    if not tank:
        fatal("no member has the tank role")
    print(f"main tank {tank}, off-tanks {', '.join(t for t in tanks if t != tank) or 'none'}")

    results = []
    for pull in range(1, args.pulls + 1):
        print()
        print(f"pull {pull} of {args.pulls}")
        harness.teleport(LEADER, *STAGING, ONY_MAP)
        time.sleep(6.0)
        revive_all(harness, names)
        _, error = rest(harness, names)
        if error:
            print(f"  warning {error}")

        reset = harness.respawn(LEADER, ONYXIA, 300.0)
        print(f"  onyxia reset: found {reset['found']}, raised {reset['raised']}, "
              f"healed {reset['reset']}")
        time.sleep(3.0)

        chosen = harness.select(LEADER, ONYXIA, 120.0)
        if not chosen:
            fatal("no live Onyxia within 120 yards of the staging point")
        print("  " + harness.execute(LEADER, f"partybot pull {tank}").strip().replace("\n", " | "))

        verdict, deaths, max_phase = watch(harness, tank)
        if verdict == "KILLED" and deaths:
            verdict = "KILLED_WITH_DEATHS"
        by_phase = collections.Counter(p for _, _, p in deaths)
        print()
        print(f"verdict {verdict}   furthest phase {max_phase}   deaths {len(deaths)} "
              + " ".join(f"{p}={c}" for p, c in sorted(by_phase.items())))
        for t, name, phase in deaths[:12]:
            print(f"  t={t:6.1f} {phase} {name}")
        results.append(verdict)

        if verdict not in ("KILLED", "KILLED_WITH_DEATHS"):
            break

    print()
    print("pulls: " + ", ".join(results))
    if not args.keep:
        harness.run("raidguild dismiss", allow_failure=True)
    if all(r == "KILLED" for r in results):
        print("PASS")
        return
    fatal("the raid did not kill Onyxia cleanly")


if __name__ == "__main__":
    main()
