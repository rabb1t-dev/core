#!/usr/bin/env python3
"""Print the party bot's update loop in order, from the source as it stands.

PartyBotAI.cpp is twenty thousand lines, and most of the cost of diagnosing a bot is finding which
early exit or which movement call is responsible. This lists, for each function of the loop, every
step that can end the tick (an `if (X()) return;`, a PB_BAIL_IF gate, a dispatch) with its line, and
then every place a bot is moved, by function. It reads the source rather than a written-down map so
it cannot go stale.

  python3 contrib/tools/botloop.py                 the whole loop
  python3 contrib/tools/botloop.py UpdateInCombatAI one function
  python3 contrib/tools/botloop.py --moves          only the movement sites
"""
import os
import re
import sys

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..")
BOTS = os.path.join(ROOT, "src", "game", "PlayerBots")
FILES = ["PartyBotAI.cpp", "CombatBotBaseAI.cpp", "PartyBotOnyxia.cpp"]
LOOP = ["UpdateAI", "UpdateOutOfCombatAI", "UpdateInCombatAI"]
DEF = re.compile(r"^[A-Za-z].*?\b(\w+)::(\w+)\(")
MOVE = re.compile(r"(?:TagMove\(__func__\)|pMotion|GetMotionMaster\(\))->(Move(?:Point|Follow|Chase|Distance|Idle|Charge|Jump))\(")


def load(name):
    with open(os.path.join(BOTS, name), encoding="utf-8", errors="replace") as handle:
        return handle.read().split("\n")


def functions(lines):
    """(name, first line, last line) for each top-level member function definition."""
    out, i = [], 0
    while i < len(lines):
        m = DEF.match(lines[i])
        if m and not lines[i].rstrip().endswith(";"):
            depth, j, opened = 0, i, False
            while j < len(lines):
                code = re.sub(r"//.*", "", lines[j])
                depth += code.count("{") - code.count("}")
                opened = opened or "{" in code
                if opened and depth == 0:
                    break
                j += 1
            out.append((m.group(2), i + 1, j + 1))
            i = j + 1
        else:
            i += 1
    return out


def steps(lines, first, last):
    """The statements of one function that can end the tick or hand it on, in order."""
    out = []
    for n in range(first, last):
        line = lines[n - 1]
        code = line.split("//")[0].strip()
        if not code:
            continue
        m = re.search(r'PB_BAIL_IF\((.*),\s*"([^"]+)"\);', code)
        if m:
            out.append((n, f"gate {m.group(2)}: {m.group(1).strip()}"))
            continue
        if re.search(r"\b(UpdateInCombatAI|UpdateOutOfCombatAI|UpdateInCombatAI_\w+|UpdateOutOfCombatAI_\w+)\(\)", code) \
                and not code.startswith("void"):
            out.append((n, "dispatch " + code.rstrip(";")))
            continue
        if code in ("return;", "return true;", "return false;"):
            cond = None
            for back in range(n - 1, max(first, n - 4), -1):
                prev = lines[back - 1].split("//")[0].strip()
                if prev.startswith(("if (", "else if (")):
                    cond = prev
                    break
                if prev and prev not in ("{",):
                    break
            if cond:
                out.append((n, f"exit if {cond[cond.index('(') + 1:].rstrip(')').strip()[:110]}"))
    return out


def main():
    want = [a for a in sys.argv[1:] if not a.startswith("--")]
    moves_only = "--moves" in sys.argv
    sources = {name: load(name) for name in FILES}
    defs = {name: functions(lines) for name, lines in sources.items()}

    if not moves_only:
        lines = sources["PartyBotAI.cpp"]
        for fn in want or LOOP:
            for name, first, last in defs["PartyBotAI.cpp"]:
                if name == fn:
                    print(f"PartyBotAI::{fn}  PartyBotAI.cpp:{first}-{last}")
                    for n, text in steps(lines, first, last):
                        print(f"  {n:6}  {text}")
                    print()

    print("Movement sites (who can move a bot), by function:")
    for name, lines in sources.items():
        for fn, first, last in defs[name]:
            kinds = []
            for n in range(first, last):
                for m in MOVE.finditer(lines[n - 1].split("//")[0]):
                    if m.group(1) != "MoveIdle":
                        kinds.append(f"{m.group(1)[4:]}@{n}")
            if kinds:
                print(f"  {name}:{fn:32} {' '.join(kinds)}")


if __name__ == "__main__":
    main()
