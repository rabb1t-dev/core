#!/usr/bin/env python3
"""Raid buffs reach every member while a member lies dead who will never accept a resurrection.

Forms the UBRS composition in the Valley of Strength in Orgrimmar, kills the headless
leader, and waits for Power Word: Fortitude and Arcane Intellect on every live member. The leader
is the member who never answers: before the fix both priests spent the whole buff window
recasting Resurrection on him and no Fortitude went out at all.
"""

import fcntl
import sys
import time

import test_ubrs as t
from vmangos_harness import Harness

BUFF_WAIT = 150.0
# The Valley of Strength: the leader is an Orc, and nothing there is hostile to him.
SAFE_SPOT = (1629.0, -4373.0, 31.3, 1)
POLL = 5.0


def main():
    lock = open("/tmp/test_ubrs.lock", "w")
    try:
        fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
    except BlockingIOError:
        print("a test_ubrs run holds the leader; refusing to share it")
        return 2

    harness = Harness.from_env()

    import test_corpse_runs_live as pool
    t.LEADER = pool.LEADER_NAMES[len(pool.LEADER_NAMES) - 2]
    leader = t.LEADER
    # A fresh session, so the leader has nothing selected and .die lands on him. Before the raid
    # forms, because the bots leave with a leader who logs out.
    harness.run(f"kick {leader}", allow_failure=True)
    time.sleep(3.0)
    harness.login(leader)
    harness.run(f"harness exec {leader} revive", allow_failure=True)
    t.dismiss(harness)

    harness.execute(leader, "go xyz %f %f %f %d" % SAFE_SPOT)
    time.sleep(5.0)

    hostile = t.live(harness, [t.ANY_HOSTILE], 60.0)
    if hostile:
        print(f"FAIL setup: {len(hostile)} hostiles within 60y of the safe spot")
        return 1

    for spec in t.COMPOSITION:
        harness.execute(leader, f"partybot add {spec} {t.LEVEL}")
        time.sleep(1.5)
    time.sleep(4.0)
    members = t.party(harness)
    if len(members) != len(t.COMPOSITION):
        print(f"FAIL setup: expected {len(t.COMPOSITION)} bots, got {sorted(members)}")
        t.dismiss(harness)
        return 1
    print(f"raid: {sorted(members)}")

    harness.execute(leader, "die")
    time.sleep(2.0)
    print(f"raid after the kill: {len(t.standing(harness, members))}/{len(members)} bots standing")
    state = int((harness.info(leader) or {"deathstate": 0})["deathstate"])
    print(f"leader {leader} deathstate={state}")
    if state == 0:
        print("FAIL setup: the leader is still alive")
        t.dismiss(harness)
        return 1

    start = time.time()
    missing = t.missing_buffs(harness, members)
    while missing and time.time() - start < BUFF_WAIT:
        time.sleep(POLL)
        missing = t.missing_buffs(harness, members)

    took = time.time() - start
    live_members = t.standing(harness, members)
    leader_state = int((harness.info(leader) or {"deathstate": 0})["deathstate"])
    print(f"buff wait {took:.0f}s: {len(live_members) - len(missing)}/{len(live_members)} "
          f"live members carry every wanted buff; leader deathstate={leader_state}")
    for m, lacking in sorted(missing.items()):
        print(f"  missing {m}: {lacking}")

    t.dismiss(harness)
    harness.run(f"harness exec {leader} revive", allow_failure=True)
    print("PASS" if not missing else "FAIL")
    return 0 if not missing else 1


if __name__ == "__main__":
    sys.exit(main())
