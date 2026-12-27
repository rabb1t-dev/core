### The Edge of Madness

One of four bosses, summoned at the Brazier of Madness. The calendar decides which one you get. None
of the four has been pulled with the bots yet. The full research is in
[docs/encounters/zg-edge-of-madness.md](../../encounters/zg-edge-of-madness.md).

| Boss | Next up (server time, 14 days each) |
|---|---|
| Renataki | now, until 28 December 2026 at 19:00; again from 8 February 2027 |
| Wushoolay | from 28 December 2026 at 19:00 |
| Gri'lek | from 12 January 2027 |
| Hazza'rah | from 25 January 2027 |

`.event list` shows which one is active.

**Before the pull**

- **Bring one Gurubashi Mojo Madness.** The brazier does not open without it. It is made by an
  alchemist who has read the Tablet of Madness in the same room, and no bot can make it today. A GM
  can add one with `.additem 19931`.
- Take three tanks, six healers (three priests, three shamans) and eleven damage dealers, mostly
  ranged. Seat a shaman in the main tank's party.
- Give every healer a mana potion and a Demonic Rune. Renataki and Wushoolay last longer than the
  healers' mana does without them.
- Clear the room. Two Hakkari Blood Priests and nine Mad Servants stand within 25 yards of the
  brazier.
- Get everyone to full mana (`.raidguild status ready`) before you touch the brazier.

**The pull.** Use the brazier (-11887, -1890) and walk back to the raid. The boss appears 19 seconds
later at (-11901, -1907), about 20 yards from it. Wait with the raid at least 30 yards from that
spot, then target him and type `.partybot pull Grav`, with your main tank's name. After a wipe he
stays for 15 minutes out of combat; the brazier itself comes back after two hours and takes another
Mojo.

#### Gri'lek

- About every 25 seconds he grows and does six times his damage for 15 seconds, at a quarter of his
  speed. Tanks and melee walk out to about 25 yards and wait. Casters keep shooting, up to a limit,
  and whoever he follows steps away again as he closes.
- Priests dispel Entangling Roots at once while he is grown.
- He cannot be taunted. When he shrinks, the raid stops until a tank has him back, for up to 12
  seconds.
- **You are not moved for him.** If he comes for you, walk away. Stay 25 yards out, and stop casting
  when he shrinks.

#### Hazza'rah

- Every 20 to 25 seconds he summons three Nightmare Illusions about 20 yards out. Any hit kills one,
  and one hit from them kills a cloth wearer. The damage dealers divide them up. **Help with instant
  casts:** this is the part most likely to go wrong.
- He puts most of the raid to sleep for 6 seconds. It cannot be dispelled. Shamans keep Tremor Totem
  down, which wakes their own party.
- Casters stand 20 yards out, away from Chain Burn.

#### Renataki

- About 30 seconds in he vanishes for 20 seconds, then appears behind a random player with an Ambush.
  While he is gone the raid gathers on the main tank, so that a tank can taunt him straight away.
  **Stand on the main tank too.**
- Nobody but the tanks touches him until a tank has him back.
- He keeps cutting his target's threat, so a second tank stays high on his list.
- Below 30 percent he attacks 60 percent faster. Save the tank's cooldowns for it.

#### Wushoolay

- Forked Lightning hits everyone in front of him, at any range. Everyone but the tank stays out of
  his front. **Do the same.**
- The bots step out of the Lightning Cloud he leaves on the ground.
- They spread 11 yards apart against Chain Lightning, and shamans drop Nature Resistance Totem.
- He cannot be interrupted.

**What to watch for**

- Someone running into the next pack as they back away from Gri'lek. Clear widely first.
- Healers under a fifth of their mana with the boss still above a third.
- After a wipe, `~/cdb fights` on the Pi, then the `fightsum` lines. The tactic lines for these fights
  are `pulsewait`, `splitadd` and `vanishgather`.
