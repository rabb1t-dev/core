#!/bin/sh
# Per-bot cast counts against a breathing creature, from a Server.log: the fight window is the
# first to the last [BotCombat] line naming the creature. Prints one line per ranged or healer bot:
# casts, cone moves, rotation ticks lost to the cone gate, and the window length.
#   cone_casts.sh <log> <creature name>
log=$1
name=$2
grep "\[BotCombat\]" "$log" | awk -v who="$name" '
    index($0, "\x27" who "\x27") { if (!first) first = NR; last = NR }
    { line[NR] = $0 }
    END {
        for (i = first; i <= last; i++) {
            l = line[i]
            if (!match(l, /bot=\x27[^\x27]+\x27/)) continue
            b = substr(l, RSTART + 5, RLENGTH - 6)
            if (match(l, /role=[a-z]+/)) role[b] = substr(l, RSTART + 5, RLENGTH - 5)
            if (l ~ /\] cast bot=/ && l ~ /result=ok/) casts[b]++
            if (l ~ /\] cone bot=/) cone[b]++
            if (l ~ /gate=frontalcone/) gate[b]++
            if (l ~ /\] conestuck bot=/) stuck[b]++
        }
        split(line[first], a, " "); split(line[last], z, " ")
        printf "window %s .. %s\n", a[2], z[2]
        for (b in role)
            if (role[b] == "ranged" || role[b] == "healer")
                printf "%-10s %-7s casts=%d cone=%d conegate=%d conestuck=%d\n", b, role[b], casts[b], cone[b], gate[b], stuck[b]
    }'
