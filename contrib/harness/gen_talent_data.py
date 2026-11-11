#!/usr/bin/env python3
"""Write the talent trees of every class as a Lua file for the GuildManager addon.

The 1.12 client only answers GetTalentInfo for the logged in character's own class, so an addon
that authors builds for a warrior from a mage has to carry the other eight trees itself. This
reads them from the same Talent.dbc and TalentTab.dbc the server validates against, takes each
rank's name, icon and tooltip text from SpellIcon.dbc and the world database, and fills in the
tooltip's $s1-style tokens the way the client would.

Run on the server host, where the DBC files and the world database are:

    python3 contrib/harness/gen_talent_data.py > contrib/addons/GuildManager/TalentData.lua
"""

import os
import re
import struct
import subprocess
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import talent_dbc  # noqa: E402

DBC_DIR = talent_dbc.DEFAULT_DBC_DIR
CONF = os.path.expanduser("~/server/etc/mangosd.conf")
BUILD = 5875


def read_dbc_with_strings(name):
    with open(os.path.join(DBC_DIR, name), "rb") as handle:
        blob = handle.read()
    _, count, fields, record_size, string_size = struct.unpack_from("<4sIIII", blob, 0)
    records = []
    for index in range(count):
        offset = 20 + index * record_size
        records.append(blob[offset:offset + record_size])
    strings = blob[20 + count * record_size:]
    return records, fields, strings


def dbc_string(strings, offset):
    end = strings.index(b"\0", offset)
    return strings[offset:end].decode("utf-8", "replace")


def load_icons():
    records, _, strings = read_dbc_with_strings("SpellIcon.dbc")
    icons = {}
    for record in records:
        icon_id, path_offset = struct.unpack_from("<II", record, 0)
        icons[icon_id] = dbc_string(strings, path_offset)
    return icons


def load_backgrounds():
    records, _, strings = read_dbc_with_strings("TalentTab.dbc")
    backgrounds = {}
    for record in records:
        tab_id = struct.unpack_from("<I", record, 0)[0]
        background_offset = struct.unpack_from("<I", record, 14 * 4)[0]
        backgrounds[tab_id] = dbc_string(strings, background_offset)
    return backgrounds


def load_durations():
    records, _, _ = read_dbc_with_strings("SpellDuration.dbc")
    durations = {}
    for record in records:
        duration_id, base, _per_level, _maximum = struct.unpack_from("<Iiii", record, 0)
        durations[duration_id] = base
    return durations


def load_radii():
    records, _, _ = read_dbc_with_strings("SpellRadius.dbc")
    radii = {}
    for record in records:
        radius_id = struct.unpack_from("<I", record, 0)[0]
        radius = struct.unpack_from("<f", record, 4)[0]
        radii[radius_id] = radius
    return radii


def world_query(sql):
    info = None
    with open(CONF) as handle:
        for line in handle:
            if line.startswith("WorldDatabase.Info"):
                info = line.split('"')[1]
    host, port, user, password, database = info.split(";")
    env = dict(os.environ, MYSQL_PWD=password)
    output = subprocess.check_output(
        ["mysql", "-h", host, "-P", port, "-u", user, "-N", "-B", database, "-e", sql],
        env=env, stderr=subprocess.DEVNULL).decode("utf-8", "replace")
    # Split on newlines only. mysql escapes the ones inside a field, but not a carriage return,
    # and a few descriptions carry one, which splitlines() would treat as the end of a row.
    rows = []
    for line in output.split("\n"):
        if not line:
            continue
        rows.append([field.replace("\\n", "\n").replace("\\t", "\t").replace("\\\\", "\\")
                     for field in line.split("\t")])
    return rows


SPELL_COLUMNS = [
    "entry", "name", "description", "spellIconId", "durationIndex", "procChance", "procCharges",
    "stackAmount",
    "effectBasePoints1", "effectBasePoints2", "effectBasePoints3",
    "effectDieSides1", "effectDieSides2", "effectDieSides3",
    "effectAmplitude1", "effectAmplitude2", "effectAmplitude3",
    "effectRadiusIndex1", "effectRadiusIndex2", "effectRadiusIndex3",
    "effectChainTarget1", "effectChainTarget2", "effectChainTarget3",
]


def load_spells(spell_ids):
    """The newest row at or below this build for each spell, which is how the server picks."""
    spells = {}
    pending = set(spell_ids)
    while pending:
        id_list = ",".join(str(spell) for spell in sorted(pending))
        rows = world_query(
            "SELECT %s FROM spell_template s"
            " JOIN (SELECT entry AS e, MAX(build) AS b FROM spell_template"
            "       WHERE build <= %u AND entry IN (%s) GROUP BY entry) newest"
            "   ON newest.e = s.entry AND newest.b = s.build"
            % (", ".join("s." + column for column in SPELL_COLUMNS), BUILD, id_list))
        found = set()
        referenced = set()
        for row in rows:
            spell = dict(zip(SPELL_COLUMNS, row))
            for key in SPELL_COLUMNS:
                if key not in ("name", "description"):
                    spell[key] = int(spell[key])
            spells[spell["entry"]] = spell
            found.add(spell["entry"])
            # A tooltip can quote another spell's values ("$12345s1"), so those are fetched too.
            for match in re.finditer(r"(?:\$|\$[/*]-?[\d.]+;)(\d+)[a-zA-Z]", spell["description"]):
                referenced.add(int(match.group(1)))
        pending = (referenced - set(spells)) - found
        pending.discard(0)
    return spells


def number(value):
    if abs(value - round(value)) < 0.001:
        return str(int(round(value)))
    return ("%.1f" % value).rstrip("0").rstrip(".")


def duration_text(milliseconds):
    if milliseconds <= 0:
        return "until cancelled"
    seconds = milliseconds / 1000.0
    if seconds >= 60 and seconds % 60 == 0:
        minutes = int(seconds // 60)
        return "%u min" % minutes
    return "%s sec" % number(seconds)


class Describer(object):
    def __init__(self, spells, durations, radii):
        self.spells = spells
        self.durations = durations
        self.radii = radii

    def value(self, spell, token, index):
        if spell is None:
            return None
        i = index - 1 if index else 0
        base = spell["effectBasePoints%u" % (i + 1)]
        sides = spell["effectDieSides%u" % (i + 1)]
        duration = self.durations.get(spell["durationIndex"], 0)
        amplitude = spell["effectAmplitude%u" % (i + 1)]
        low = base + 1
        high = base + max(sides, 1)

        if token in ("s", "m"):
            if token == "s" and high != low:
                return (abs(low), abs(high))
            return abs(low)
        if token == "o":
            ticks = duration // amplitude if amplitude else 1
            return abs(low) * max(ticks, 1)
        if token == "t":
            return amplitude / 1000.0
        if token == "d":
            return duration_text(duration)
        if token == "h":
            return spell["procChance"]
        if token == "n":
            return spell["procCharges"]
        if token == "u":
            return spell["stackAmount"]
        if token == "a":
            return self.radii.get(spell["effectRadiusIndex%u" % (i + 1)], 0)
        if token == "x":
            return spell["effectChainTarget%u" % (i + 1)]
        return None

    def render(self, spell, token, index, scale=None):
        value = self.value(spell, token, index)
        if value is None:
            return None
        if isinstance(value, str):
            return value
        if isinstance(value, tuple):
            low, high = value
            if scale:
                low, high = scale(low), scale(high)
            return "%s to %s" % (number(low), number(high))
        if scale:
            value = scale(value)
        return number(value)

    def describe(self, spell):
        text = spell["description"]

        # "$lsingular:plural;" and "$gmale:female;": the plural and the first form read right in
        # a tooltip that is describing a rank rather than talking to anyone in particular.
        text = re.sub(r"\$[lL]([^:;]*):([^;]*);", r"\2", text)
        text = re.sub(r"\$[gG]([^:;]*):([^;]*);", r"\1", text)

        def scaled(match):
            operator, amount, ref, token, index = match.groups()
            amount = float(amount)
            if operator == "/":
                scale = lambda v: v / amount
            else:
                scale = lambda v: v * amount
            target = self.spells.get(int(ref)) if ref else spell
            out = self.render(target, token.lower(), int(index) if index else 0, scale)
            return out if out is not None else match.group(0)

        text = re.sub(r"\$([/*])(-?[\d.]+);(\d*)([a-zA-Z])(\d?)", scaled, text)

        def plain(match):
            ref, token, index = match.groups()
            target = self.spells.get(int(ref)) if ref else spell
            out = self.render(target, token.lower(), int(index) if index else 0)
            return out if out is not None else match.group(0)

        text = re.sub(r"\$(\d*)([sSmMoOtTdDhHnNuUaAxX])(\d?)", plain, text)
        return text


def lua_string(text):
    return '"%s"' % (text.replace("\\", "\\\\").replace('"', '\\"').replace("\r", "")
                     .replace("\n", "\\n"))


def main():
    icons = load_icons()
    backgrounds = load_backgrounds()
    describer_spells_needed = set()

    per_class = {}
    for class_name in talent_dbc.CLASS_IDS:
        talents = talent_dbc.talents_for_class(class_name)
        per_class[class_name] = talents
        for _, talent in talents:
            describer_spells_needed.update(talent.ranks)

    spells = load_spells(describer_spells_needed)
    describer = Describer(spells, load_durations(), load_radii())

    out = []
    out.append("-- Generated by contrib/harness/gen_talent_data.py from Talent.dbc, TalentTab.dbc,")
    out.append("-- SpellIcon.dbc and spell_template. Do not edit by hand; regenerate instead.")
    out.append("--")
    out.append("-- Talents are listed per tree by row then column. req is the talent id that must be")
    out.append("-- taken to reqRank first. desc holds one tooltip line per rank.")
    out.append("GuildManagerTalents = {}")

    for class_name, class_id in sorted(talent_dbc.CLASS_IDS.items(), key=lambda item: item[1]):
        talents = per_class[class_name]
        out.append("GuildManagerTalents[%u] = {" % class_id)
        for tab_id in talent_dbc.CLASS_TABS[class_name]:
            out.append("  { id = %u, name = %s, bg = %s, talents = {"
                       % (tab_id, lua_string(talent_dbc.TAB_NAMES[tab_id]),
                          lua_string(backgrounds.get(tab_id, ""))))
            for talent_tab, talent in talents:
                if talent_tab != tab_id:
                    continue
                first = spells.get(talent.ranks[0])
                name = first["name"] if first else "Talent %u" % talent.talent_id
                icon = icons.get(first["spellIconId"], "") if first else ""
                descriptions = []
                for spell_id in talent.ranks:
                    spell = spells.get(spell_id)
                    descriptions.append(lua_string(describer.describe(spell) if spell else ""))
                fields = [
                    "id = %u" % talent.talent_id,
                    "row = %u" % talent.row,
                    "col = %u" % talent.col,
                    "ranks = %u" % talent.max_rank,
                    "name = %s" % lua_string(name),
                    "icon = %s" % lua_string(icon),
                ]
                if talent.depends_on:
                    fields.append("req = %u" % talent.depends_on)
                    fields.append("reqRank = %u" % (talent.depends_on_rank + 1))
                fields.append("desc = { %s }" % ", ".join(descriptions))
                out.append("    { %s }," % ", ".join(fields))
            out.append("  } },")
        out.append("}")

    sys.stdout.write("\n".join(out) + "\n")


if __name__ == "__main__":
    main()
