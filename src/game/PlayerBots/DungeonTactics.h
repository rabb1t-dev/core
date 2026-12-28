/*
* This program is free software; you can redistribute it and/or modify
* it under the terms of the GNU General Public License as published by
* the Free Software Foundation; either version 2 of the License, or
* (at your option) any later version.
*
* This program is distributed in the hope that it will be useful,
* but WITHOUT ANY WARRANTY; without even the implied warranty of
* MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
* GNU General Public License for more details.
*
* You should have received a copy of the GNU General Public License
* along with this program; if not, write to the Free Software
* Foundation, Inc., 59 Temple Place, Suite 330, Boston, MA  02111-1307  USA
*/

#ifndef MANGOS_DUNGEONTACTICS_H
#define MANGOS_DUNGEONTACTICS_H

#include "Platform/Define.h"
#include <vector>

class Creature;
class WorldObject;

// Totems a fight wants a shaman to give a slot to, beyond Tremor. A mask, because one fight can
// want several and each lives in a different slot: Fire Resistance is a water totem, Frost
// Resistance a fire totem, Nature Resistance and Grounding air totems (SPELL_EFFECT_SUMMON_TOTEM
// slots 3, 1 and 4 in spell_template). One shaman has one totem of each element, and a totem
// reaches that shaman's own party only, so a resist named here is chosen instead of Mana Spring
// or Searing for the parties the flag says, not stacked on top of them.
enum DungeonTotemWant : uint8
{
    DT_TOTEM_FIRE_RESISTANCE    = 0x01,
    DT_TOTEM_FROST_RESISTANCE   = 0x02,
    DT_TOTEM_NATURE_RESISTANCE  = 0x04,
    DT_TOTEM_GROUNDING          = 0x08,
};

// What a party bot is told about the instance it is standing in.
//
// Everything here is a judgement that cannot be reached from the creature's own data. A bot can see
// that a mob is casting, that it is elite, and how far away it is; it cannot see that this
// particular mob heals itself back to full unless the group stops it, that the room it is in is a
// series of blind corners, or that the pull it is about to take arrives in waves. Those are facts
// about a dungeon, they differ from one dungeon to the next, and they are the ones worth writing
// down per map rather than trying to infer.
//
// Kept deliberately small. Each field earns its place by changing a decision the shared AI already
// makes, so that an instance with no entry here behaves exactly as it did before this existed, and
// adding a dungeon is a table entry rather than a branch in the rotations.

// ZG Venoxis: begin
// One of the places a creature is tanked in turn. See DungeonCreatureTactic::dragSpots.
struct DungeonDragSpot
{
    float x;
    float y;
    float z;
};
// ZG Venoxis: end

// A creature the group has to stand somewhere particular for, rather than one it merely has to
// out-damage.
struct DungeonCreatureTactic
{
    uint32 creatureEntry;
    // How far a ranged bot or a healer keeps off this creature, overriding the standoff the caster
    // chase would otherwise pick. Zero leaves that choice alone.
    //
    // Only ever used to push a bot further out, never to pull one in: a standoff shorter than the
    // default would be a bot walking towards something, and nothing in this table is worth that.
    float rangedStandoff;

    // One spell of this creature's that a bot aimed at is better off stepping out of sight of than
    // eating. Zero, which is every creature without an entry here, leaves the bot standing still.
    //
    // Has to be named rather than inferred, because the three things that qualify a spell are not
    // in its own data. It must be aimed at a single unit, since one bot moving cannot take a party
    // wide spell away from the party. It must have enough cast time left to notice it, walk out of
    // sight and be back before the next one. And the fight has to be one where walking out of the
    // caster's sight is possible at all, which is a fact about the room and not about the spell.
    uint32 breakSightSpellId;

    // Where melee stands to fight this creature, and how far off it they may drift.
    //
    // For creatures that move the group rather than damage it. Gahz'rilla's Slam is a knockback
    // centred on himself on a three second repeat, so a melee bot spends the fight being thrown
    // and then walking back in from wherever it landed -- and the walk back is the whole cost,
    // because it is time not spent swinging and ground not chosen. The answer players reached for
    // in this fight is to put a wall at their back so the throw goes nowhere, and that is a fact
    // about one particular patch of floor: it cannot be derived from the creature, only measured
    // and written down.
    //
    // A radius of zero, which is every creature without an entry, leaves positioning alone.
    float anchorX;
    float anchorY;
    float anchorZ;
    float anchorRadius;

    // The summons this creature calls in, and the point in its own health bar past which killing
    // them stops being worth the time.
    //
    // The usual rule -- adds first, always -- is written for bosses that cannot undo the delay.
    // A boss that heals itself can. Antu'sul sends one Servant at seventy five percent, when he
    // has no heal available and the pause is free, and two more at twenty five, by which point
    // Healing Wave of Antu'sul is on a twelve second repeat and every second spent off him is
    // healing that has to be done again. Turning to kill both adds there can hand back more
    // health than the adds would ever have dealt in damage.
    //
    // Only the summons listed here are suspended. A healing totem is never on this list, because
    // killing one does not cost time, it gives time back.
    float burnBelowPercent;
    std::vector<uint32> summonEntries;

    // The share of its own health below which this creature starts healing itself, and so the
    // point from which a bot holding an interrupt should stop spending its global cooldown on
    // filler and keep the tick free.
    //
    // A fact about one creature's script and nothing else. Antu'sul opens Flash Heal at sixty
    // percent and Healing Wave of Antu'sul at thirty; a boss with no heal at all has no such
    // point, and a boss that heals from the pull has it at a hundred. There is no global number
    // that is right for all three, which is exactly why this stopped being a global: the shared
    // constant was set to sixty five because that suited Antu'sul, which made every other
    // encounter in the game hold its rotation from sixty five percent for no reason.
    //
    // Zero, which is every creature without an entry, means the reserve never engages for it.
    float healsBelowPercent;

    // A creature the group must not kill but cannot leave loose, held by a warlock's voidwalker
    // and by the group's off-tank warrior. Both stop meleeing at this share of its health and keep
    // only the threat: Torment for the pet, Sunder Armor for the warrior. Moira Bronzebeard is the
    // case: she heals the Emperor, her quests need her alive, and left alone she chases whichever
    // healer has the most threat on her.
    //
    // Zero, which is every creature without an entry, leaves both on the group's target.
    float petHoldFloorPercent;

    // A creature that must survive the fight and is left loose rather than held, so nothing else
    // stops the group's area damage from killing it. Every area spell that already stands down
    // for a sheep stands down for this too.
    bool keepAreaDamageOff;

    // Every heal this creature casts has to be stopped, not merely the ones a bot happens to be
    // standing next to. The group keeps two bots with a ready interrupt within reach of it ahead of
    // each heal, and nobody spends an interrupt elsewhere while guarding it.
    bool interruptEveryHeal;

    // rangedStandoff for the healer alone, and allowed past the thirty yards a damage dealer's
    // spells reach, because a healer only has to reach the tank, not this creature. Baron
    // Rivendare's Unholy Aura is the case: thirty yards, so a ranged damage dealer cannot clear it
    // and still cast, and a healer at forty can. Zero leaves the healer on rangedStandoff.
    float healerStandoff;

    // The anchor binds the tank alone; the melee damage dealers chase the creature as usual.
    //
    // For an anchor that is about where the creature stands rather than where melee is thrown.
    // Baron Rivendare's is the case: the tank holds him against the north wall so that the far
    // side of his room is outside his aura, and a rogue told to stand on the tank's spot would be
    // standing in front of his Cleave.
    bool anchorTankOnly;

    // Where the healer stands for this fight. All three zero, which is every creature without an
    // entry, leaves the healer on the standoff search.
    //
    // A standoff search looks eighteen yards around the healer for ground that is clear of the
    // creature and in reach of the tank, and in a room barely wider than the radius it is clearing
    // it finds nothing: Baron's healer logged "found nowhere to stand" for a whole attempt and
    // spent it inside the aura. The one spot that works is across the room, measured and named.
    // Only taken while it is still outside healerStandoff from the creature and in heal reach of
    // the tank, so a fight that has moved falls back on the search rather than walking the healer
    // somewhere useless.
    float healerSpotX;
    float healerSpotY;
    float healerSpotZ;

    // How far in front of this creature its frontal attacks reach. Everybody it is not facing --
    // which is everybody but its own victim -- keeps out of its front half inside this range.
    //
    // A breath is the reason, and nothing in the spell data a bot reads tells it where the breath
    // goes: Gyth carries three twenty yard cones on top of his melee, and a ranged bot that
    // happens to stand on the tank's side of him eats every one of them. Zero, which is every
    // creature without an entry, leaves positioning alone.
    float frontalConeRange;

    // Tremor Totem for this fight, whatever the instance as a whole wants. A dungeon with one fear
    // boss in it is not a dungeon that should give up Strength of Earth everywhere else, and the
    // map-wide flag above cannot say "only here".
    bool wantsTremorTotem;

    // A second tank builds threat on this creature even while another tank holds it, so that when
    // the holder is taken out of the fight the creature turns to a tank rather than to whoever is
    // next. General Drakkisath's Conflagration confuses his victim for ten seconds; the guides'
    // answer, and the only one the group has, is an off-tank already second on his threat list.
    bool offTankSecondOnThreat;

    // The class whose crowd control keeps one of these out of the fight while the group kills
    // another, and the group leaves the held one alone -- no single target, no area spell, no
    // cleave -- until the kill order reaches it. Zero, every creature without it, controls nothing.
    //
    // Drakkisath's two Chromatic Elite Guards are the case: tanked together beside him they are
    // two Mortal Strikes on the off-tank and two Knockdowns, which is more than three healers carry
    // through his Conflagration. A warlock's Fear holds one, Death Coil when it is already on a
    // healer. Both are fearable; he is not.
    uint8 spareControlClass;

    // DungeonTotemWant bits for this fight alone, the per-creature twin of the map's mask in the
    // same way wantsTremorTotem above is. Swapped in over whatever stands in the slot while this
    // creature is fighting nearby, and swapped back out once it is not.
    //
    // A bit with no matching bit in tankPartyTotems is a raid mechanic: every party's shaman
    // drops it, because the thing it answers reaches the whole room. A bit set in both is the
    // main tank's subgroup's job, and any other party that is standing in the same mechanic.
    uint8 wantedTotems;

    // Subset of wantedTotems that exists to keep the tank alive rather than the raid. Zero, the
    // default, means every wanted totem is for every party.
    uint8 tankPartyTotems;

    // wantsTremorTotem for the tank's party only. False, the default, means the fear reaches
    // every party and every shaman drops Tremor. A ten yard roar on the melee is the true case;
    // a roar that fills the room stays false.
    bool tremorForTankParty;

    // A raid-wide interrupt on a timer (Shazzrah's Counterspell): when the first comes after the
    // pull and how far apart the rest are, in milliseconds, from the boss script. Nonzero makes the
    // healers within lockoutRadius keep casts with a cast time out of the predicted window, so the
    // interrupt finds them casting instants or nothing. Zero, the default, means no such spell.
    uint32 lockoutFirstMinMs;
    uint32 lockoutFirstMaxMs;
    uint32 lockoutRepeatMinMs;
    uint32 lockoutRepeatMaxMs;
    float lockoutRadius;

    // While this creature is in the fight, ranged and healers keep this far from each other: a
    // splash on a random player (Sulfuron's Flame Spear) then finds one or two of them, not a
    // clump. Zero, the default, leaves them where they stand.
    float allySpreadRadius;

    // The full width, in radians, of the front a bot other than the victim keeps out of, in place
    // of the cone walk's own arcs. Zero, the default, keeps those. Lord Kazzak's Cleave is a chain
    // on this server, not a cone: everyone within melee range of his victim is a target, whichever
    // side of him they stand (Spell.cpp, TARGET_UNIT_ENEMY with chain targets). Melee at his
    // flank at sixty degrees are five yards from the tank and were cleaved every nine seconds.
    float frontalConeArc;

    // ZG Venoxis: begin
    // Where the tank holding this creature stands with it, first spot first, and where it takes it
    // when the ground it is on goes bad: the nearest spot of the list clear of every ground hazard.
    // Empty, every creature without it, leaves the tank on the ordinary hazard step.
    //
    // For a creature that lays its hazard under itself. The ordinary step takes the tank just out
    // of the patch, so the creature stops at its edge and the melee behind it are still inside; and
    // it goes straight away from the patch each time, which over a few patches walks the fight out
    // of the room. Named spots keep the fight on ground that has been checked.
    std::vector<DungeonDragSpot> dragSpots;
    // ZG Venoxis: end
};

// An aura that hurts whoever stands near the person carrying it. Everybody else keeps this far
// from a carrier.
struct DungeonSpreadAura
{
    uint32 spellId;
    float radius;
    // Zero: the aura is dangerous for as long as it is there. Otherwise only while its carrier has
    // less mana than this. Mark of Kazzak goes off when its leech finds the carrier empty, so the
    // carrier is no danger to anyone until its mana is nearly gone, and walking out at once would
    // cost a cast every ten seconds for an explosion that a decurse usually prevents.
    uint32 belowMana;
};

// A patch of ground worth holding, and the bounds of it.
struct DungeonHoldLine
{
    // The spot being held: where the group stands to fight the event.
    float x;
    float y;
    float z;

    // How far from it a bot may take a fight. Generous enough to cover the whole of the landing
    // the group is standing on, since the point is to stop a bot leaving the ground, not to keep
    // it on one flagstone.
    float radius;

    // And never below this height, whatever the radius allows. The radius alone cannot describe a
    // staircase: the foot of Zul'Farrak's is well within any radius that covers the top of it, and
    // it is thirty yards further down.
    float minZ;

    // How far outside the zone a bot that has been pushed out of it will walk back from.
    //
    // Refusing to walk off held ground is only half the rule, and the missing half is the one
    // Zul'Farrak punishes. Shadowpriest Sezz'ziz arrives in the third wave with Psychic Scream,
    // and a fear at the top of those stairs throws bots *down* them -- at which point they are
    // outside every hold line, the refusal stops applying to them by design, and they fight out
    // the rest of the event at the bottom among the trolls that have not been released. The same
    // goes for a knockback, or for a bot that was following the leader when the fight started.
    //
    // Generous, because the distance a fear covers is not small and the ground it lands on is the
    // worst in the instance. Zero, which is any zone without one, leaves a bot that has left the
    // zone alone -- the rule then binds only what is already standing on the spot.
    float recoverRadius;

    // Bring a bot that is outside the zone to the leader once the leader is fighting inside it.
    //
    // For an event that shuts the group in when it starts. Blackrock Spire's stadium closes its
    // gate behind whoever triggers it, so a bot still drinking in the corridor at that moment is
    // on the wrong side of a door for the whole of the event, and no walking rule gets it back.
    bool gatherStragglers;

    // And never above this height, where non-zero. Blackrock Spire stacks floors: the Hall of
    // Blackhand runs over the Rookery, so a zone drawn on the Rookery floor would otherwise pen
    // in a bot fighting twenty yards overhead.
    float maxZ;
};

struct DungeonTactics
{
    uint32 mapId;
    char const* name;

    // Whether the group's sleeps, fears and charms are frequent enough that a shaman should give up
    // its earth totem slot to Tremor Totem for the whole instance.
    //
    // Tremor is otherwise last in the earth list, behind Strength of Earth and Stoneskin, and
    // correctly so: it does nothing at all in a dungeon that never crowd-controls anybody, and the
    // two ahead of it always do something. This flips that ordering where the opposite is true.
    bool wantsTremorTotem;

    // An escort the group has to keep alive, and how far from it the bots treat an attack on it as
    // an attack on the party.
    //
    // A bot's threat rules are all built around the group: it defends party members, and an escort
    // NPC is not one. Left alone the group watches the thing it is supposed to be protecting get
    // eaten by adds that never touched a player.
    //
    // A list rather than one entry, because an escort is not always one NPC. Zul'Farrak hands
    // the group five at once -- Bly and his four -- and they fight alongside it for the whole of
    // the pyramid event; one of them, Weegli, is the only thing that opens the end door.
    // **The order is significant**, and is the order the healer prefers them in when more than
    // one is hurt at once. Zul'Farrak is why: the group is handed five at once and they are not
    // interchangeable. Weegli Blastfuse is the only one that opens the end door, so his death is
    // the one that stops the instance being finished at all, and a flat list left him to it --
    // one measured run spent twenty nine of its forty six escort heals on Oro Eyegouge and
    // reached Weegli twice, at fourteen and nineteen percent health, because the selector only
    // ever looked at whoever was lowest that instant.
    //
    // A tie-break and not an override. See CB_ESCORT_RANK_BONUS: being first on this list is
    // worth a fixed number of health percentage points, so a scratched Weegli still loses to an
    // Oro who is actually dying.
    std::vector<uint32> escortNpcEntries;
    float escortGuardRadius;

    // Creature entries worth killing ahead of whatever else is standing next to them, when the
    // group's own target selection is otherwise free to pick either.
    //
    // This is not a taunt list and not a crowd-control list. It only breaks ties: a bot with no
    // marked focus and no attacker of its own prefers one of these to an arbitrary member of the
    // pack.
    //
    // **The order is significant**, and is the kill order within the list. Two entries standing in
    // the same room is the normal case rather than the exception -- Zul'Farrak's third pyramid
    // wave arrives as Nekrum Gutchewer and Shadowpriest Sezz'ziz together, and its last fight is
    // Bly with Oro and Murta beside him -- and a flat list left the group to pick between them on
    // health and guid, which is to say at random. Earlier in the list wins.
    //
    // Only ever compared between two entries that are both on the list. A creature that is not on
    // it has no rank and is not ordered against one that has.
    std::vector<uint32> focusFirst;

    std::vector<DungeonCreatureTactic> creatures;

    // Ground a bot will not fight its way off.
    //
    // The rule every gauntlet event in the game is built on and the one thing a bot cannot work
    // out for itself: that the fight happens *here*, at a choke, and that following a target off
    // the spot loses the event however well the chase itself goes. Zul'Farrak's pyramid is the
    // clearest case -- fifty five trolls spawn at the foot of the stairs and are released up them
    // a handful at a time, so a bot that walks down to meet one arrives among the forty that have
    // not been released yet.
    //
    // Self-activating by position rather than driven by the instance script's event state: a bot
    // standing inside the zone holds it, a bot outside is unaffected. That keeps the table free of
    // script enums, and means the rule switches itself off the moment the leader walks the group
    // out -- because this constrains combat movement only, never the follow.
    std::vector<DungeonHoldLine> holdLines;

    // Creatures the group is to leave alone: not fetched off a caster, not shouted onto the tank,
    // not chased. Deliberately separate from focusFirst, which only breaks ties between things the
    // group was going to fight anyway -- this says do not engage at all.
    //
    // Zul'Farrak's Sul'lithuz Broodlings are the case it exists for. They are standing in Antu'sul's
    // room before the pull rather than summoned by him, they are three levels under the group, and
    // the player handles them. Left in the tank's peel list they cost the whole encounter: one
    // attempt has the tank open the fight forty six yards from the boss, spend five seconds
    // fetching a Broodling off the healer and an AoE taunt collecting the rest, and arrive at
    // Antu'sul with fourteen threat -- by which time the healer, already healing, is top of the
    // table at five hundred and four and stays there. The boss then spends the next sixty seconds
    // parked on the priest.
    std::vector<uint32> ignoreEntries;

    // Ground that hurts whatever is standing on it, named by the spell that laid it down.
    //
    // The one thing in a dungeon a bot has no way at all to see. A persistent area aura is a
    // DynamicObject sitting on the floor with a radius, and from inside the bot it is
    // indistinguishable from being damaged by something invisible: there is no attacker, no cast
    // to interrupt, no threat entry, and every positioning rule in the AI is written against a
    // creature. So the bot stands in it and dies, and the log says only that its health went
    // down.
    //
    // Maraudon is the instance that forced this. Noxious Cloud (21070) is five yards across and
    // deals a hundred and fifty nature damage a second for twenty seconds -- three thousand
    // health, against a level forty seven clothie's sixteen hundred -- and there are ninety nine
    // spawns between them of the two things that drop it: Noxious Slime leaves one behind when it
    // dies, which is to say directly under whoever killed it, and Creeping Sludge drops one every
    // twenty two to twenty six seconds during the fight.
    //
    // Named per instance rather than inferred from the spell, because "damaging area aura" also
    // describes a Blizzard the party's own mage is standing in and every consecration and every
    // totem pulse. The thing that makes a cloud worth walking out of is the arithmetic above,
    // which is a fact about one spell, so it is written down for the one spell.
    //
    // The radius is read off the DynamicObject itself and not stored here: the object knows how
    // big it is, and a second copy of that number in this table is a second thing to get wrong.
    std::vector<uint32> groundHazardSpellIds;

    // Creatures the group attacks the moment one is in sight, as though the player had ordered it.
    //
    // focusFirst cannot express this. It only ranks what the group is already fighting, and the
    // case that needs this is a creature that never fights anybody: it walks to a point and does
    // something there that loses the encounter. Sunken Temple's Nightmare Suppressor walks from a
    // door to the Shade of Hakkar and casts Suppression on arrival, a permanent aura that killing
    // it afterwards does not remove, and the third one fails the event. Being top of focusFirst,
    // it was still ignored until the player pointed at it: one run lost the event to three
    // Suppressors, the first of which was standing nine yards from a mage before anything hit it.
    //
    // Listed last so that entries which have no use for it can leave it out.
    std::vector<uint32> interceptEntries;

    // Whether the tank stays on what it is holding when an intercept goes out, rather than going
    // with everybody else.
    //
    // The tank goes by default because a Suppressor is big enough that damage dealers will not
    // open on it until somebody with threat has. That stops being true of an intercept small
    // enough to fall outside the opening ramp, and an intercept that arrives every few seconds
    // while a boss is up turns "the tank goes too" into a boss with nobody on it.
    bool interceptSparesTank;

    // Creatures no bot is to crowd control, whoever else says it is a good idea. For an add whose
    // being alive is the threat rather than its damage: Baron Rivendare heals from every Mindless
    // Skeleton still standing, so a shackled one is worse than one left loose.
    std::vector<uint32> neverControlEntries;

    // Gameobject traps a bot must not walk into, by entry. The radius is read off the trap itself.
    //
    // Blackrock Spire's Rookery Eggs are the case: two hundred and seventy one of them, each a
    // three yard proximity trap that hatches whelps on any player who steps near it, laid across
    // the Rookery floor and the stadium's dragon pens. A follow or a chase routed straight across
    // that floor hatches a dozen at a time.
    std::vector<uint32> trapEntries;

    // Auras the group spreads out from. See DungeonSpreadAura.
    std::vector<DungeonSpreadAura> spreadAuras;

    // Creatures that stand in stealth until they strike, worth revealing before the pull.
    std::vector<uint32> stealthedEntries;

    // Creatures whose evading fails the encounter. While one is fighting the group, nobody may
    // drop its threat altogether -- no Feign Death, no Vanish -- because a mob with nobody left on
    // its threat list evades, and in the Blackrock stadium any one of the event's summons evading
    // ends the event.
    std::vector<uint32> evadeFailEntries;

    // DungeonTotemWant bits for the whole instance. Weaker than a creature's: a map-wide
    // resistance totem only takes the slot from the defaults that have nobody to benefit them, so
    // a caster group keeps Mana Spring on trash and gives it up for the boss that names it.
    uint8 wantedTotems;

    // Creatures that are the business of whoever they are hitting and of nobody else. The rest of
    // the group never goes to that member's aid against one -- no peel, no assist, no focus -- and
    // the member they are hitting kills them ahead of the group's target.
    //
    // Darkmaster Gandling is the case. His Shadow Portal drops a random member into one of six
    // rooms, shuts its door and summons three or four Risen Guardians on them, and the door opens
    // again only once every Guardian is dead. They are non-elite at a third of a normal health bar,
    // so the member can kill them alone, and has to: a tank answering the defend rule walks off
    // Gandling towards a room it cannot enter, and a damage dealer left on the group's target walks
    // back towards Gandling with the Guardians on its back and the door still shut.
    std::vector<uint32> selfDefenceOnlyEntries;

    // ZG Venoxis: begin
    // The tank's spots for this creature, or nullptr for one without any.
    std::vector<DungeonDragSpot> const* GetDragSpots(uint32 creatureEntry) const;
    // ZG Venoxis: end

    float GetFrontalConeRange(uint32 creatureEntry) const;
    float GetFrontalConeArc(uint32 creatureEntry) const;
    bool WantsTremorFor(uint32 creatureEntry) const;
    uint8 GetWantedTotemsFor(uint32 creatureEntry) const;
    // The subset of GetWantedTotemsFor that the main tank's party drops, and that another party
    // drops only while it is standing in the same mechanic. See tankPartyTotems.
    uint8 GetTankPartyTotemsFor(uint32 creatureEntry) const;
    bool TremorForTankParty(uint32 creatureEntry) const;
    bool IsSecondOnThreatWanted(uint32 creatureEntry) const;
    // The class that holds a spare one of these, or zero. See spareControlClass.
    uint8 GetSpareControlClass(uint32 creatureEntry) const;
    bool IsTrapEntry(uint32 goEntry) const;
    // The spread radius for this aura, or zero when it is not one to spread from.
    float GetSpreadRadius(uint32 spellId) const;
    bool IsStealthedEntry(uint32 creatureEntry) const;
    bool IsEvadeFailEntry(uint32 creatureEntry) const;

    float GetRangedStandoff(uint32 creatureEntry) const;
    float GetHealerStandoff(uint32 creatureEntry) const;
    bool IsNeverControlled(uint32 creatureEntry) const;

    // The anchor for this creature, if it has one. False leaves the caller's positioning alone.
    bool GetFightAnchor(uint32 creatureEntry, float& x, float& y, float& z, float& radius) const;
    bool IsAnchorTankOnly(uint32 creatureEntry) const;

    // The healer's spot for this creature, if it has one.
    bool GetHealerSpot(uint32 creatureEntry, float& x, float& y, float& z) const;
    bool IsInterceptEntry(uint32 creatureEntry) const;
    bool IsFocusFirst(uint32 creatureEntry) const;

    // This creature's place in the kill order, counting from one, or zero for one that is not on
    // the focusFirst list at all. Lower is killed first.
    uint32 GetFocusRank(uint32 creatureEntry) const;

    uint32 GetBreakSightSpell(uint32 creatureEntry) const;
    bool IsEscortNpc(uint32 creatureEntry) const;

    // This escort's place in the order above, counting from one, or zero for a creature that is
    // not an escort here.
    uint32 GetEscortRank(uint32 creatureEntry) const;
    uint32 GetBurnGateFor(uint32 summonEntry, float& belowPercent) const;

    // The health share below which this creature's heals switch on, or zero for one that has
    // none worth reserving a global cooldown against.
    float GetHealWatchPercent(uint32 creatureEntry) const;
    bool IsSummonedAdd(uint32 creatureEntry) const;
    bool IsIgnoredByParty(uint32 creatureEntry) const;
    bool IsSelfDefenceOnly(uint32 creatureEntry) const;
    bool IsKeptFromAreaDamage(uint32 creatureEntry) const;
    bool MustInterruptEveryHeal(uint32 creatureEntry) const;
    bool HasHealerToInterrupt() const;

    // Whether a patch of ground laid down by this spell is one to walk out of.
    bool IsGroundHazard(uint32 spellId) const;

    // The zone this position is inside, or nullptr if it is in none of them.
    DungeonHoldLine const* GetHoldLineAt(float x, float y, float z) const;

    // The zone this position is near enough to have been pushed out of, or nullptr. Answers
    // nullptr for a position that is already inside a zone, so the caller never walks a bot that
    // is where it should be.
    DungeonHoldLine const* GetHoldLineToRecover(float x, float y, float z) const;
};

// The tactics for a map, or nullptr for the great majority of maps that have none. Callers are
// expected to hold the answer for as long as they stay on the map: the table is static data and the
// pointers into it outlive any bot.
DungeonTactics const* GetDungeonTactics(uint32 mapId);

// The tactics a shaman's totem choice reads: GetDungeonTactics, or failing that an entry that
// carries totem wants and nothing else. Those are kept out of GetDungeonTactics because the mere
// presence of an entry switches on rules elsewhere -- IsWorthALongCooldownCC saves every long
// crowd control for a listed summon -- and a raid written down for its resistances alone has
// not had that policy decided for it.
DungeonTactics const* GetTotemTactics(uint32 mapId);

// Trash that is meant to be killed with area damage whoever it is hitting: a pack too many and too
// loose for a tank to hold, cheap enough that a caster taking a few hits from it costs nothing. The
// area spell threat check is waived for these, so the casters' area spells go out at once rather
// than waiting for a hold that never comes.
bool IsFreeAreaDamageTarget(uint32 mapId, uint32 creatureEntry);

// ZG Arlokk: begin
// Weak adds that arrive in a stream for as long as the boss is fought and that no tank can hold,
// so they are killed where they reach the raid: the ranged damage dealers take them ahead of the
// boss, area damage on them asks nobody's threat, nobody taunts, fetches, fears or backs away from
// one, and the melee and the tanks stay on the boss. High Priestess Arlokk's Zulian Prowlers.
bool IsStreamedAdd(uint32 mapId, uint32 creatureEntry);
// Whether a map has any, which is the cheap test in front of a search for them.
bool HasStreamedAdds(uint32 mapId);
// A boss that takes most of its victim's threat away in the middle of the fight, so that whichever
// tank is holding it, rather than the main tank by name, is who the damage dealers stay under.
bool IsThreatCutBoss(uint32 mapId, uint32 creatureEntry);
// ZG Arlokk: end

// A pack whose members revive unless they all die close together, so the group spreads its damage
// across the pack instead of finishing one at a time. Molten Core's Core Hounds: one brought to
// zero lies at one health point for ten seconds and stands up at full if any hound within a
// hundred yards is still fighting (mob_core_hound in molten_core.cpp).
bool IsKilledTogetherPack(uint32 mapId, uint32 creatureEntry);

// ZG Thekal: begin
// Creatures that die ahead of a killed-together pack while it is fighting beside them, and are
// ordinary creatures anywhere else: the tigers beside Thekal and the ones he summons.
bool IsKilledBeforePack(uint32 mapId, uint32 creatureEntry);
// ZG Thekal: end

// Adds that every warrior takes one of, a holder per add, so threat is concentrated instead of
// spread across the pack. PILE walks each to the main tank (Core Hounds, which the area damage is
// meant to hit together). SPREAD is a boss's adds (Garr's Firesworn): only tanks hold them, never
// the main tank, who holds the boss; warlocks banish what no tank holds, and loose ones die first.
// The name is historical. They are piled on the main tank too, since spreading them cost the raid
// its fight in walking under Magma Shackles.
enum DungeonAddHold : uint8
{
    DT_ADD_HOLD_NONE   = 0,
    DT_ADD_HOLD_PILE   = 1,
    DT_ADD_HOLD_SPREAD = 2,
    // A boss's adds that are never killed and must be kept off the boss (Golemagg's Core Ragers):
    // tanks hold one each as for SPREAD, but walk it out of the boss's reach instead of piling it,
    // and nobody banishes or damages it.
    DT_ADD_HOLD_AWAY   = 3,
    // A trash pack: the main tank keeps whatever the group is killing and every other tank, or a
    // damage warrior carrying a shield, takes one of the rest and keeps it there. Nobody else.
    DT_ADD_HOLD_TANKS  = 4,
};
DungeonAddHold GetAddHoldStyle(uint32 mapId, uint32 creatureEntry);
// The boss a SPREAD pack belongs to, which the main tank holds while others take the adds (Garr).
uint32 GetAddHoldBoss(uint32 mapId, uint32 creatureEntry);
// The boss whose adds all die before it, held or not: an attack order on that boss gives way to
// them while one is up (Sulfuron's Flamewaker Priests, which heal him). 0 for anything else.
uint32 GetKillFirstAddBoss(uint32 mapId, uint32 creatureEntry);
// The add an instance keeps polymorphed, all but one of them at a time: mages hold the rest while
// the group kills the lowest guid alive (Majordomo's Flamewaker Healers). 0 for none.
uint32 GetSheepAddEntry(uint32 mapId);
// Which of a boss's fixed summons this is, from where it was summoned: 0 to count-1, or -1.
int GetAddSpawnIndex(uint32 mapId, uint32 creatureEntry, float summonX, float summonY, uint32* pCount);
// A fixed spot a holder keeps this add on, by its summon point (Majordomo's Elites).
bool GetAddHoldSpot(uint32 mapId, uint32 creatureEntry, float summonX, float summonY, float& x, float& y, float& z);
// Ground a tank keeps the creature it holds out of, because the casters cannot see into it
// (Majordomo's coal pit). False for none.
bool GetHoldKeepOut(uint32 mapId, uint32 creatureEntry, float& x, float& y, float& radius);
// For an AWAY add: how far from its boss it is held (outside) and how far it may go (inside).
bool GetAddHoldAwayBand(uint32 mapId, uint32 creatureEntry, float& clear, float& keepWithin);

// The radius of the burst a creature lets off as it dies, or 0. Everyone but its holder steps out
// of it as it nears death.
float GetDeathBurstRadius(uint32 mapId, uint32 creatureEntry);

// An aura a boss puts on itself that hurts everyone within a radius of it for as long as it lasts,
// and how far that radius reaches from the boss's centre. Everyone inside walks out and waits
// there until it is gone, the tank included. Baron Geddon's Inferno and Armageddon.
struct DungeonPulseAura
{
    uint32 spellId;
    float radius;
    // ZG Edge of Madness: begin
    // The danger ends with the aura, so nobody waits out the linger that Geddon's last pulse needs.
    bool noLinger = false;
    // ZG Edge of Madness: end
    // ZG Mandokir: begin
    // One hit as the aura ends rather than a tick for as long as it lasts: whoever the boss is
    // attacking stays and takes it, and nobody waits outside once the aura is gone.
    bool singleHit = false;
    // ZG Mandokir: end
};
std::vector<DungeonPulseAura> const& GetBossPulseAuras(uint32 mapId);
// ZG trash: begin
// The same circle, for a burst that is a cast rather than an aura: everyone walks out while the
// creature is casting it, and the radius is where it lands. The Bat Rider's Unstable Concoction.
std::vector<DungeonPulseAura> const& GetBurstCasts(uint32 mapId);
// ZG trash: end

// A spread aura whose carrier walks out of the raid rather than waiting for the raid to step away
// from it, unless the carrier is holding an enemy. Baron Geddon's Living Bomb.
bool IsRunOutAura(uint32 mapId, uint32 spellId);
// A boss whose own area spell goes off round it on a timer for the whole fight, with no aura to
// see it by: ranged and healers keep outside the radius (centre to centre), melee and tanks do not.
// healerRadius, where it is not zero, is the ring healers keep instead: Azuregos's own spells reach
// further than a healer can stand from his tank.
// abovePercent ends the ring once the boss's health is under it, for a boss that only does this in
// its first phase. Zero keeps the ring for the whole fight.
//
// Everything after those is for a boss fought on ground that does not reach all the way round him
// (Gahz'ranka), and is zero for one fought in an open room.
struct DungeonBossRing
{
    uint32 creatureEntry;
    float radius;
    float healerRadius = 0.0f;
    float abovePercent = 0.0f;
    // Bots walk out of the ring to dry ground only, and are not spread round the whole of it.
    bool dryGround = false;
    // How far up or down from itself a bot looks for that ground. Zero is the usual five yards.
    float maxClimb = 0.0f;
    // Where he is held, how far off it he may drift before his tank takes him back, and the spot
    // the tank walks to so that he follows. A radius of zero leaves the tank alone.
    float homeRadius = 0.0f;
    float homeX = 0.0f, homeY = 0.0f;
    float leadX = 0.0f, leadY = 0.0f, leadZ = 0.0f;
    // The bearing from him, in radians, that the ranged and healers stand on.
    float raidAngle = 0.0f;
};
std::vector<DungeonBossRing> const& GetBossRings(uint32 mapId);
// A boss that wipes its own threat list mid-fight. Nobody but a tank adds threat to it until a
// tank holds it again.
bool HoldsForTankAfterThreatWipe(uint32 mapId, uint32 creatureEntry);
// ZG Jeklik: begin
// An instant area fear on a timer that a spare tank can walk out of beforehand, so that one tank
// is on its feet when it lands. Seconds are from the pull; clearRange is centre to centre; the rule
// stops below abovePercent health. nullptr for every other creature.
struct DungeonTimedFear
{
    uint32 mapId;
    uint32 creatureEntry;
    uint32 spellId;
    uint32 firstSeconds;
    uint32 repeatSeconds;
    float clearRange;
    float abovePercent;
};
DungeonTimedFear const* GetTimedFear(uint32 mapId, uint32 creatureEntry);
// A channelled spell worth an interrupt though it neither heals nor controls: it damages several
// raid members for as long as it runs.
bool IsChannelToInterrupt(uint32 spellId);
// A short fear dispelled off a tank ahead of any heal, and off nobody else.
bool IsTankOnlyDispelAura(uint32 spellId);
// ZG Jeklik: end
// Azuregos: the raid's threat is measured against whichever tank holds it rather than the main
// tank, because two tanks trade it after every threat wipe.
bool MeasuresThreatAgainstHolder(uint32 mapId, uint32 creatureEntry);
// Azuregos: creatures near which nobody is brought back to life while they are fighting, because
// whoever has died to them is stunned for the rest of the fight.
std::vector<uint32> const& GetNoCombatResurrectionEntries(uint32 mapId);

// ZG Edge of Madness: begin
// While a boss that wiped its threat carries its pulse aura no tank can stand on it, so there is no
// tank threat for anybody to stay under. Damage dealers go on up to this much threat each, which is
// what the tank then has to climb over. 0 for every other boss. Gri'lek's Avatar.
float GetPulseThreatCap(uint32 mapId, uint32 creatureEntry);
// Summons that die to one hit and kill in one: the damage dealers divide them up and each takes its
// share ahead of the group's target. Hazza'rah's Nightmare Illusions.
bool IsSplitKillAdd(uint32 mapId, uint32 creatureEntry);
bool HasSplitKillAdds(uint32 mapId);
// Bosses that vanish mid-fight and come back on a random player with their threat wiped. The raid
// waits on the main tank while one is gone. Renataki.
std::vector<uint32> const& GetVanishingBosses(uint32 mapId);
// For a dispellable debuff that is urgent only while the boss that cast it carries another aura:
// that aura, or 0. Gri'lek's Entangling Roots are a nuisance on a tank and a death under Avatar.
uint32 GetUrgentDispelCasterAura(uint32 spellId);
// ZG Edge of Madness: end

// A boss that never moves, fought from a fixed plan: where each bot stands, by role, measured on
// the floor of the room. Ragnaros is the case. He is rooted in his pool, knocks everyone within
// eighteen yards of his centre away with Wrath of Ragnaros, reaches twenty two and a half with his
// own melee, throws everyone within twenty yards of a random mana user twenty three yards with
// Intense Heat, and erupts Lava Bursts at nine fixed points. Each of those is a fact about one
// patch of floor, and the plan is the answer to all of them at once.
struct DungeonFormationSpot { float x, y, z; };
struct DungeonBossFormation
{
    uint32 mapId;
    uint32 bossEntry;
    char const* name;                   // what .raidguild start takes
    float bossX, bossY, bossZ;          // where the boss stands, for when he is not there yet
    float meleeRadius;                  // centre to centre, where melee stand
    float meleeMinRadius;               // walk out when closer than this
    float meleeMaxRadius;               // walk in when further than this
    float meleeWaitRadius;              // before the fight, outside his aggro radius
    std::vector<float> meleeAngles;     // degrees, main tank first, then the other tanks, then melee
    std::vector<DungeonFormationSpot> healerSpots;
    std::vector<DungeonFormationSpot> rangedSpots;
    float repullClearRadius;            // out of combat and attackable: every path stays this far out
    std::vector<DungeonFormationSpot> stagingSpots; // where the raid waits for the re-pull
    DungeonFormationSpot tankTotemSpot;             // the main tank's party shaman: totems reach him
    std::vector<DungeonFormationSpot> waypoints;    // lava-free ground to route through
    std::vector<float> rearAngles;                  // degrees, melee damage dealers: behind him
};
DungeonBossFormation const* GetBossFormation(uint32 mapId, uint32 bossEntry);
DungeonBossFormation const* FindBossFormationByName(char const* name);
// A buff a boss puts on itself that a shaman should Purge whenever it is up.
bool IsPurgeableBossBuff(uint32 mapId, uint32 spellId);
// A curse a melee bot should walk out to a decurser for, when none is in reach of it.
bool IsSeekDecurseAura(uint32 mapId, uint32 spellId);

// Bosses that must not be standing near this one when it is pulled, and how far is near. Baron
// Geddon patrols past Shazzrah and Golemagg, and a raid that gathers on Geddon beside either of
// them pulls both.
float GetPullClearance(uint32 mapId, uint32 creatureEntry, std::vector<uint32>& keepClearOf);

// Roles a resistance set is wanted for. The tactics header stays free of the bot headers, so these
// are its own bits rather than CombatBotRoles.
enum DungeonResistRole : uint8
{
    DT_RESIST_TANK      = 0x01,
    DT_RESIST_HEALER    = 0x02,
    DT_RESIST_MELEE     = 0x04,
    DT_RESIST_RANGED    = 0x08,
};

// A boss a resistance set is worn for: the school, who wears one, and how much resistance from
// gear each is after. Armour cannot be changed in combat, so the set goes on while the boss is
// near and nobody is fighting, which is when players changed too.
struct DungeonResistGearWant
{
    uint32 mapId;
    uint32 creatureEntry;
    uint8 school;               // SpellSchools: 2 fire, 3 nature, 4 frost
    uint8 roles;                // DungeonResistRole mask
    uint16 tankTarget;          // resistance from gear a tank wears the set up to
    uint16 otherTarget;         // the same for every other role in the mask
    char const* note;
};

// Every resistance set want there is, for the loot rolls, which ask whether a drop belongs in a
// set the bot will wear somewhere, and for the swap, which looks for the boss on the current map.
std::vector<DungeonResistGearWant> const& GetResistGearWants();

// Whether a creature on a focusFirst list is stationary support -- a totem or a ward -- that a bot
// may walk up to without pulling anything, rather than a pack member that merely has kill priority.
// The approach-anyway exemptions in the movement checks apply only to these.
bool IsPassiveSupportCreature(Creature const* pCreature);

// A creature that is healed by every unit a player owns that it kills -- a pet, a totem -- so that
// near it shamans put no totems down and recall the ones they have, and hunters and warlocks
// dismiss their pets and leave them dismissed. Lord Kazzak's Capture Soul is the case.
bool IsMinionKillHealer(uint32 creatureEntry);
// How far from such a creature a pet or totem is in reach of what kills it.
float GetMinionKillHealerRange();
// Every such creature, to be searched for by entry.
std::vector<uint32> const& GetMinionKillHealerEntries();

// ZG Mandokir: begin
// A spell that kills the player it names for doing anything at all before its aura ends: that bot
// stops, and nobody leaves a damage over time spell on the boss, whose ticks count as doing
// something. Bloodlord Mandokir's Threatening Gaze. Null on a map with none.
struct DungeonWatchSpell
{
    uint32 creatureEntry;
    uint32 spellId;
};
DungeonWatchSpell const* GetWatchSpell(uint32 mapId);
// An AWAY add the group leaves alone while its boss lives and kills afterwards (Ohgan).
bool IsKilledAfterBoss(uint32 mapId, uint32 creatureEntry);
// The stacking debuff an add puts on its holder, and the stacks at which a rested tank takes the
// add over (Ohgan's Sunder Armor). False for none.
bool GetHolderSwapAura(uint32 mapId, uint32 creatureEntry, uint32& spellId, uint32& stacks);
// ZG Mandokir: end

// A debuff a healer removes ahead of every heal, the emergency ones included, because each second
// it stays is the boss healing. Kazzak's Twisted Reflection.
bool IsUrgentDispelAura(uint32 spellId);
// A dispellable debuff from this creature that is never worth a dispel in a fight, though the rule
// that takes every dispellable debuff a world boss casts would otherwise take it.
bool IsNeverDispelAura(uint32 casterEntry, uint32 spellId);
// A debuff its carrier needs, so nothing of the same dispel type is removed from them either.
bool IsKeptDebuff(uint32 spellId);

// The school a priest's resistance buff is put on the group for before fighting this creature, or
// SPELL_SCHOOL_NORMAL for none: the per-encounter field the "No Shadow Protection here" note in
// PartyBotAI asks for, as a lookup.
uint8 GetResistBuffSchool(uint32 creatureEntry);
// Every creature with a resistance buff want, to be searched for by entry.
std::vector<uint32> const& GetResistBuffEntries();

// The armed traps around a point, as spheres a route must stay out of.
//
// Here rather than in the bot AI because three places plan routes and all three need it: the
// chase and follow generators, which hold the finished path, and the bot's own reachability test,
// which every spot search goes through.
struct DungeonTrapField
{
    struct Trap
    {
        float x;
        float y;
        float z;
        float radius;
    };

    std::vector<Trap> traps;

    // Every armed trap the map's tactics name, within range of the centre. Empty on any map
    // without trap entries, which costs one table lookup.
    void Collect(WorldObject const* pCenter, float range);
    bool Empty() const { return traps.empty(); }

    // Whether walking straight from a to b brings the walker inside a trap's radius plus margin.
    //
    // A trap the walker started out nearer to than that is only refused for getting nearer
    // still, judged from (startX, startY, startZ), so a route away from one is always allowed.
    bool LegTouches(float startX, float startY, float startZ,
                    float ax, float ay, float az, float bx, float by, float bz,
                    float margin, float* pHitX = nullptr, float* pHitY = nullptr) const;
};

#endif
