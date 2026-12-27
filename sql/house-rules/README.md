# House rules

Optional world database changes that depart from 1.12 on purpose. They suit a realm where one
player leads a raid of bots, and they are **not** applied by `sql/migrations`. Apply the ones you
want, in filename order, to the world database:

```bash
mysql -u <user> -p <world database> < sql/house-rules/20261224000000_world.sql
```

Each file records itself in the `migrations` table like any other migration, so the server will
log it under "extra migrations" at startup. That is a warning, not an error.

| File | Change | Real 1.12 |
|---|---|---|
| `20261001024500_world.sql` | Moderator accounts can use the `.partybot` commands | Administrator only, which also carries bans and server shutdown |
| `20261011120000_world.sql` | Argent Dawn reputation from kills that gave +5 gives +15 | +5 |
| `20261011130000_world.sql` | Argent Dawn reputation from repeatable turn-ins doubled (cauldrons, Healthy Dragon Scale, Craftsman's Writs, Armaments and Guard turn-ins) | Normal |
| `20261119030000_world.sql` | Scourgestone turn-ins tripled: 25 to 75, Dispelling Evil 50 to 150. Supersedes the doubling above for these quests | 25 and 50 |
| `20261127201100_world.sql` | General Drakkisath gains a frontal Flame Breath, Gyth's 16390, on a 10 to 20 second timer | No breath in any sniff-derived source; Classic-era guides describe one |
| `20261205084019_world.sql` | Argent Dawn Valor Token gives 75 reputation | 25 |
| `20261224000000_world.sql` | Head of Onyxia turn-ins are repeatable, so every kill gives the trinket or ring choice and Rallying Cry of the Dragonslayer | Once per character |
| `20261224010000_world.sql` | Eternal Quintessence (Douse Rune) on a five minute cooldown | One hour |
| `20261227000000_world.sql` | Zandalar Tribe reputation tripled from every source: Zul'Gurub kills, coin, bijou and other quest turn-ins, and spells | Normal |

Each file's header comment says what it changes and why.
