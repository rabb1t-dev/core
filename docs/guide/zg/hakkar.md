### Hakkar

Hakkar stands on the platform at the top of the temple in the middle of Zul'Gurub. He has 720,000 health
and every 90 seconds he casts **Blood Siphon**: for eight seconds the whole raid is stunned, and each
person heals him for 8,000 unless they are carrying **Poisonous Blood**, in which case they damage him
instead. The poison comes from standing beside a Son of Hakkar when it dies. The full research is in
[docs/encounters/zg-hakkar.md](../../encounters/zg-hakkar.md).

**Before the pull**

- **Kill all five high priests first:** Jeklik, Venoxis, Mar'li, Thekal and Arlokk. Each one left alive
  gives him 10% more health, 20% more damage and one of its own spells. Jin'do, Mandokir and Gahz'ranka
  make no difference to him.
- **Bring three tanks.** He cannot be taunted, and he charms his tank for ten seconds every twenty or so.
  Two tanks share him and the third fetches the Sons.
- Bring six healers, and ranged rather than melee for the rest. Healer mana is what will run short: have a
  potion and a rune on each.
- Clear the whole platform, and clear **both ledges** just below it, east and west. Each ledge has a
  Soulflayer with two Sons, and one more Son walking alone. The lone ones come back a minute after they
  die, and they are the ones the fight uses: leave them or kill them, it does not matter. **A Soulflayer
  pack left alive costs you the lone Son beside it**, and one ledge alone is too slow for a Son a siphon.
- Everyone at full mana. `.raidguild status ready` says when they are.

**The pull.** Bring the raid up to the south side of the platform, target him and type
`.partybot pull Grav`, with your main tank's name. The tank walks him to the open floor south of his
stairs and keeps him there. He resets if he is taken down off the platform.

**What the bots do**

- Ranged and healers keep 11 yards apart, so Corrupted Blood finds one of them at a time.
- All three tanks build threat on him, and the damage dealers stay under the second of them. When one is
  charmed he goes to the next. Bots do not attack the charmed one.
- About a minute before each siphon the spare tank runs down for one Son, brings it back and holds it
  beside Hakkar. A healer goes with them. Nobody else touches it.
- Fifteen to thirty seconds before the siphon everybody walks in to the Son, kills it together, stands in
  its blood until nearly all have the poison (three to ten seconds) and spreads out again.
- Nobody cures the poison, and shamans do not drop a Poison Cleansing Totem.
- Hunters and warlocks dismiss their pets. **Do not bring one yourself:** it heals him like a person does.

**What you do**

- **Go in with them.** When the raid runs to the Son, stand on it until it has died and you have the
  poison. Leave the poison on.
- **Watch your threat.** The bots hold back for the second tank; nothing holds you back. Go easy for the
  first 30 seconds.
- Leave the Son alone until the others hit it.

**What to watch.** After each siphon, look at his health. If it went up, some of the raid were not in the
blood; five carriers are cancelled by one person without it.
