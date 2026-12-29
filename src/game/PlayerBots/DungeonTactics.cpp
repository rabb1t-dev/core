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

#include "DungeonTactics.h"
#include "Creature.h"
#include "GameObject.h"
#include "Maps/GridNotifiers.h"
#include "Maps/GridNotifiersImpl.h"
#include "Maps/CellImpl.h"
#include "SharedDefines.h"
#include <algorithm>
#include <cmath>
#include <list>
#include <string>

namespace
{

// Wailing Caverns.
//
// The instance is a DPS check against healing and a positioning check against blind corners, and
// the bots failed both. From one logged run: of roughly eleven hundred refused damage casts, eight
// hundred and twenty six were SPELL_FAILED_LINE_OF_SIGHT, and the fight that ended the run has a
// Druid of the Fang healing itself uninterrupted while the group's only shaman, being the healer,
// was forbidden from touching Earth Shock at all.
//
// Entries are the ones the instance script already names where it names them - 3671 Anacondra, 3673
// Serpentis, 3653 Kresh, 3654 Mutanus, 3840 Druid of the Fang, 3678 Disciple of Naralex - and the
// remaining Fanglords in the same block.
enum WailingCavernsCreatures
{
    NPC_KRESH                   = 3653,
    NPC_MUTANUS_THE_DEVOURER    = 3654,
    NPC_LORD_COBRAHN            = 3669,
    NPC_LORD_PYTHAS             = 3670,
    NPC_LADY_ANACONDRA          = 3671,
    NPC_LORD_SERPENTIS          = 3673,
    NPC_SKUM                    = 3674,
    NPC_DISCIPLE_OF_NARALEX     = 3678,
    NPC_DRUID_OF_THE_FANG       = 3840,
    NPC_VERDAN_THE_EVERLIVING   = 5775,
};

// Far enough out to sit outside Grasping Vines, which reaches ten yards and roots and stuns
// everything inside it, and outside Thunderclap and Thundercrack. Not further, because the rooms
// these are fought in are small and the extra yard buys nothing but another chance of a wall.
constexpr float WC_MELEE_AOE_STANDOFF = 14.0f;

// Shadowfang Keep.
enum ShadowfangKeepCreatures
{
    NPC_ARCHMAGE_ARUGAL         = 4275,
};

enum ShadowfangKeepSpells
{
    // Arugal's only cast worth moving for, and the only one of his three that can be moved for at
    // all. Three seconds, single target, two hundred and twenty to two hundred and fifty eight
    // shadow damage at a level where the tank has well under two thousand health, and no
    // SPELL_ATTR_EX2_IGNORE_LINE_OF_SIGHT, so the sight check at the end of the cast applies.
    //
    // The other two are instant and cannot be dodged by anybody: Arugal's Curse (7621) picks a
    // random player, and Thundershock (7803) hits everything around him.
    //
    // Frequency is the reason this matters more here than the raw damage suggests. His spell list
    // carries Void Bolt twice, once with CF_ONLY_IN_MELEE on a five to seven second timer and once
    // with CF_NOT_IN_MELEE on a one second timer. Kiting him without cover is therefore far worse
    // than standing still; kiting him into cover is the whole of the fight.
    SPELL_VOID_BOLT             = 7588,
};

// Why there is no fight position for Arugal, having measured one and tried it.
//
// The measurement said there should be. Over his whole room, terrain and vmaps: standing anywhere
// on his platform nothing breaks his sight except the eleven yard drop off its edge, which is not a
// dodge; standing on the sunken floor below it there are two dozen places within six yards that do,
// and the floor is out of sight of the platform to begin with. So the tank was made to walk him down
// the stairs, a melee length at a time, and it did -- the legs descend one fifty one, one forty
// eight, one forty five, and it arrives.
//
// Then he leaves. He carries three separate Shadow Ports, 7136 to (-85.8 2150.2 155.6), 7586 to
// (-105.9 2154.9 156.4) and 7587 to (-102.9 2124.3 155.6), on timers of twenty two, thirty four and
// forty eight seconds and again whenever a root wears off. Every one of the three is up on the
// raised level and not one is on the floor, so the drag is undone within seconds of finishing and
// the tank spends the fight walking him down a staircase he ports back up. Two attempts, five drag
// legs each, and the fight ends up further from the position than it started.
//
// Which is the mechanical version of the advice every guide to him gives: do not chase him, he
// teleports back. Nothing can hold him, so nothing here tries to.

// Razorfen Downs.
//
// The instance is here for one event: Belnistrasz channelling the idol shutdown for four minutes
// while four waves of adds arrive, which is the quest and the reason a group comes at all.
//
// He is the hardest kind of unit for a bot to keep alive. He is not in the group, so no heal
// selector can see him. He does not retaliate -- his script returns out of AttackStart for the
// whole of the ritual -- so nothing he is fighting ever becomes a bot's threat problem either. He
// stands still with combat movement switched off, does not heal himself, and holds a level 36
// caster's health pool against waves of four.
enum RazorfenDownsCreatures
{
    NPC_WITHERED_QUILGUARD      = 7329,
    NPC_WITHERED_BATTLE_BOAR    = 7333,
    NPC_DEATHS_HEAD_GEOMANCER   = 7335,
    NPC_BELNISTRASZ             = 8516,
};

// Zul'Farrak.
//
// Two things here that nothing else in the table has had to describe. The first is the pyramid
// event: fifty five trolls summoned at the foot of the stairs in three waves and released up them
// two, three, four, five at a time every ten seconds, with every wave gated on all of it being
// dead. The group holds the landing at the top; a bot that walks down to meet one arrives among
// the forty that are still waiting. The second is that the allies are plural -- Bly frees four
// others with him, and they are as much the group's problem to keep alive as Belnistrasz was.
enum ZulFarrakCreatures
{
    NPC_CHIEF_UKORZ_SANDSCALP   = 7267,
    NPC_WITCH_DOCTOR_ZUMRAH     = 7271,
    NPC_GAHZRILLA               = 7273,
    NPC_SHADOWPRIEST_SEZZZIZ    = 7275,
    NPC_ZULFARRAK_DEAD_HERO     = 7276,
    NPC_ZULFARRAK_ZOMBIE        = 7286,
    NPC_SERGEANT_BLY            = 7604,
    NPC_RAVEN                   = 7605,
    NPC_ORO_EYEGOUGE            = 7606,
    NPC_WEEGLI_BLASTFUSE        = 7607,
    NPC_MURTA_GRIMGUT           = 7608,
    NPC_EARTHGRAB_TOTEM         = 6066,
    NPC_WARD_OF_ZUMRAH          = 7785,
    NPC_SKELETON_OF_ZUMRAH      = 7786,
    NPC_HYDROMANCER_VELRATHA    = 7795,
    NPC_NEKRUM_GUTCHEWER        = 7796,
    NPC_FIRE_NOVA_TOTEM_IV      = 7844,
    NPC_ANTUSUL                 = 8127,
    NPC_SULLITHUZ_BROODLING     = 8138,
    NPC_SERVANT_OF_ANTUSUL      = 8156,
    NPC_GREATER_HEALING_WARD    = 8179,
    NPC_SANDFURY_ACOLYTE        = 8876,
};

// Maraudon.
//
// Four fights' worth of facts that no guide gets right and two that no creature carries. The
// guide to this instance says to stack the group on Tinkerer Gizlock and on Lord Vyletongue to
// deny them their ranged abilities, which is correct for players and wrong for bots, and the
// reason is in the spell data rather than in the advice -- see the entries below.
//
// The two that belong to no creature are the ground hazard and the untargetable phase:
//
//   Noxious Cloud sits on the floor of half the instance dealing a hundred and fifty a second,
//   and there is nothing in a bot's view of the world that can see it. See groundHazardSpellIds.
//
//   Noxxion spends fifteen seconds of every forty invisible, friendly-factioned and flagged
//   unselectable while his five spawns are up. Nothing here has to say so: IsValidAttackTarget
//   already refuses him and the party drops him on its own. It is written down because from
//   outside it looks exactly like a party that has stopped fighting, and a test that latches an
//   attack order on him rather than re-issuing it every poll will wait out its whole timeout.
enum MaraudonCreatures
{
    NPC_THERADRIM_SHARDLING      = 11783,
    NPC_PRINCESS_THERADRAS       = 12201,
    NPC_LANDSLIDE                = 12203,
    NPC_PRIMORDIAL_BEHEMOTH      = 12206,
    NPC_THESSALA_HYDRA           = 12207,
    NPC_BARBED_LASHER            = 12219,
    NPC_CONSTRICTOR_VINE         = 12220,
    NPC_NOXIOUS_SLIME            = 12221,
    NPC_CREEPING_SLUDGE          = 12222,
    NPC_CELEBRAS_THE_CURSED      = 12225,
    NPC_LORD_VYLETONGUE          = 12236,
    NPC_NOXXION                  = 13282,
    NPC_SUBTERRANEAN_DIEMETRADON = 13323,
    NPC_NOXXIONS_SPAWN           = 13456,
    NPC_STOLID_SNAPJAW           = 13599,
    NPC_TINKERER_GIZLOCK         = 13601,
    NPC_CORRUPT_FORCE_OF_NATURE  = 13743,
};

enum MaraudonSpells
{
    // Noxious Cloud. A persistent area aura five yards across, a hundred and fifty nature damage
    // a second for twenty seconds. Noxious Slime casts it as it dies, which puts it under
    // whoever killed it; Creeping Sludge drops one every twenty two to twenty six seconds while
    // it fights. Ninety nine of the two between them, spread across Foulspore Cavern and Poison
    // Falls, which is most of the walking in this instance.
    SPELL_NOXIOUS_CLOUD          = 21070,
    SPELL_LAVA_BOMB_CONFLAGRATION = 19428,   // Magmadar's Lava Bomb trap (gameobject 177704)
    SPELL_GEHENNAS_RAIN_OF_FIRE   = 19717,
    SPELL_INTENSE_HEAT            = 20533,   // Hot Coal (gameobject 178164), the pit in Majordomo's room
};

// Outside the ten yard band, which is the radius Earth Song Falls and Poison Falls have settled
// on and the one number that covers most of the walk to Princess Theradras. Landslide's Trample,
// the Primordial Behemoths' Trample, Thessala Hydra's Aqua Jet knockback, the Diemetradons'
// Sonic Burst silence and Tinkerer Gizlock's Goblin Dragon Gun cone are all radius index 13 -- a
// flat ten yards -- so a caster standing at twelve is outside every one of them and still well
// inside its own thirty.
//
// Twelve rather than eleven because the radius is measured from the creature's centre and these
// are large models: a Behemoth's bounding radius alone is most of the spare yard.
constexpr float MARA_TEN_YARD_AOE_STANDOFF = 12.0f;

// Outside Dust Field, which is twenty.
//
// Princess Theradras's own spell is a self-cast eight second aura that fires the real one --
// 21868, also called Dust Field -- once a second underneath her: a hundred and thirty one to a
// hundred and sixty eight nature damage and a knockback, twenty yards, eight times, every ten to
// thirty seconds. Repulsive Gaze, the fear, is only eight yards, so anything that clears the
// field clears the fear as well.
//
// This is the number the caster ladder would otherwise throw away. Twenty five is what a caster
// already wants, but CB_CASTER_CHASE_DISTANCES falls back to twenty, fifteen and ten whenever
// twenty five is judged unsafe, and every one of those three is inside the field. Writing it
// down as a floor is what stops the fallback.
constexpr float MARA_THERADRAS_STANDOFF = 25.0f;

// Sunken Temple.
//
// Read off the world database rather than the scripts, because there are no boss scripts to read:
// src/scripts/**/sunken_temple holds the instance script and Malfurion and nothing else. Every boss
// and every trash mob here is EventAI or a bare spell list, so the creatures below were enumerated
// from the creature table for map 109 and each one accounted for -- the Magmadar trap, where a search
// of the scripts finds nothing and the instance reads as harmless, applies to the whole dungeon.
//
// Three things in it that the shared AI cannot see on its own:
//
//   Totems and wards. Four of the six spell lists that summon anything summon something stationary
//   that out-produces the group: Zolo's Atal'ai Totem raises a skeleton every five seconds, Mijan's
//   Healing Ward V is the same Greater Healing Ward Antu'sul drops, and Jammal'an carries Earthgrab
//   Totem on an eight to fifteen second repeat. None of them ever appears in an attacker list.
//
//   Healers in nearly every pack. Atal'ai Witch Doctor (twenty eight spawns), Atal'ai Priest and
//   Atal'ai High Priest all heal other mobs -- castTarget 17, friendly missing health -- and the
//   High Priest does it every five to eight seconds.
//
//   The Avatar of Hakkar event, which is lost rather than wiped. Nightmare Suppressors walk in from
//   the doors and channel Suppression on the Shade of Hakkar; three hits fail the event outright.
//
// And two zone pulls that are not tactics for the bots but are the reason a run here can go wrong
// before any of the above matters. Jammal'an's aggro sets TYPE_JAMMALAN in progress, and the instance
// script then puts every DB-spawned Mummified Atal'ai, Atal'ai Deathwalker and Atal'ai High Priest
// within a hundred and fifty yards of him into combat with the zone. Shade of Eranikus does the same
// for every Nightmare Scalebane, Wyrmkin, Whelp and Wanderer within *three hundred*. Both rooms have
// to be cleared before their boss is pulled; nothing in this table can make that safe.
enum SunkenTempleCreatures
{
    NPC_ATALAI_DEATHWALKER       = 5271,
    NPC_ATALAI_HIGH_PRIEST       = 5273,
    NPC_ATALAI_WITCH_DOCTOR      = 5259,
    NPC_ATALAI_PRIEST            = 5269,
    NPC_HAKKARI_FROSTWING        = 5291,
    NPC_MORPHAZ                  = 5719,
    NPC_HAZZAS                   = 5722,
    NPC_WEAVER                   = 5720,
    NPC_DREAMSCYTHE              = 5721,
    NPC_JAMMALAN_THE_PROPHET     = 5710,
    NPC_HUKKU                    = 5715,
    NPC_MIJAN                    = 5717,
    NPC_ATALALARION              = 8580,
    NPC_DEEP_LURKER              = 8384,
    NPC_ATALAI_SKELETON          = 8324,
    NPC_ATALAI_TOTEM             = 8510,
    NPC_HAKKARI_BLOODKEEPER      = 8438,
    NPC_NIGHTMARE_SUPPRESSOR     = 8497,
    NPC_HUKKUS_VOIDWALKER        = 8656,
    NPC_HUKKUS_SUCCUBUS          = 8657,
    NPC_HUKKUS_IMP               = 8658,
};

// Outside the ten yard band, for the same reason and with the same arithmetic as Maraudon's: radius
// index 13 is a flat ten yards, and the large models need the spare yard. In this instance it is the
// green dragonkin's Acid Breath and Wing Flap cones, the Deep Lurkers' Trample and the Frostwings'
// Frost Nova.
constexpr float ST_TEN_YARD_AOE_STANDOFF = MARA_TEN_YARD_AOE_STANDOFF;

// Outside Ground Tremor, which is twenty.
//
// Atal'alarion's 6524 is a stun centred on himself -- implicit target 22, radius index 9 -- on a
// twenty to thirty two second repeat, cast with CF_INTERRUPT_PREVIOUS so nothing he is doing delays
// it. Twenty five for the reason MARA_THERADRAS_STANDOFF spells out: the caster ladder falls back to
// twenty, fifteen and ten, and all three are inside the stun.
constexpr float ST_ATALALARION_STANDOFF = 25.0f;

// Molten Core.
//
// The first raid entry in this table, and the two things in it worth writing down are both things
// a bot cannot reach from a creature's own data: one add that cannot be killed and must not be
// moved, and one trash mob that heals the pack from the moment it is pulled.
enum MoltenCoreCreatures
{
    NPC_FLAMEWAKER_PRIEST       = 11662,
    NPC_CORE_RAGER              = 11672,
    NPC_FLAME_IMP               = 11669,
    NPC_CORE_HOUND              = 11671,
    NPC_ANCIENT_CORE_HOUND      = 11673,
    NPC_MAGMADAR                = 11982,
    NPC_FLAMEWAKER              = 11661,
    NPC_FIRESWORN               = 12099,
    NPC_GOLEMAGG                = 11988,
    NPC_RAGNAROS                = 11502,
    NPC_SON_OF_FLAME            = 12143,
    NPC_BARON_GEDDON            = 12056,
    NPC_GARR                    = 12057,
    NPC_SULFURON_HARBINGER      = 12098,
    NPC_GEHENNAS                = 12259,
    NPC_SHAZZRAH                = 12264,
    NPC_FLAMEWAKER_HEALER       = 11663,
    NPC_FLAMEWAKER_ELITE        = 11664,
    NPC_MAJORDOMO_EXECUTUS      = 12018,
    // The elite trash, each read off its spell list or script (see McTrashTactic).
    NPC_MOLTEN_GIANT            = 11658,
    NPC_MOLTEN_DESTROYER        = 11659,
    NPC_LAVA_ANNIHILATOR        = 11665,
    NPC_FIREWALKER              = 11666,
    NPC_FLAMEGUARD              = 11667,
    NPC_FIRELORD                = 11668,
    NPC_LAVA_ELEMENTAL          = 12076,
    NPC_LAVA_REAVER             = 12100,
    NPC_LAVA_SURGER             = 12101,
    NPC_FLAMEWAKER_PROTECTOR    = 12119,
};

enum MoltenCoreSpells
{
    // Baron Geddon. Living Bomb (20475) triggers Explosion (20476) on its carrier after eight
    // seconds: 3200 fire and a knockback on every player within radius index 19, eighteen yards.
    // Inferno (19695) roots him for eight seconds while boss_baron_geddon.cpp pulses 19698 every
    // second for 500, 500, 1000, 1000, 2000, 2000, 3000 and 5000 fire across radius index 9,
    // twenty yards -- fifteen thousand in all, so nobody survives standing in it. Armageddon
    // (20478) at two percent health is the same shape once: 7600 fire across twenty yards after
    // eight seconds.
    SPELL_GEDDON_LIVING_BOMB    = 20475,
    SPELL_GEDDON_INFERNO        = 19695,
    SPELL_GEDDON_ARMAGEDDON     = 20478,
    SPELL_SHAZZRAH_DEADEN_MAGIC = 19714,
    SPELL_SHAZZRAH_CURSE        = 19713,
};

// Lord Kazzak, the Blasted Lands world boss. Everything below is read off creature_spells 123970
// and 123971 and creature_ai_events 1239701-1239703; he has no C++ script. See
// docs/encounters/lord-kazzak.md.
enum LordKazzakData
{
    NPC_LORD_KAZZAK             = 12397,
    // Magic, 45 seconds, on a random target, tank included: every hit its carrier takes casts
    // 21064 on whoever dealt it, 25,000 healing (UnitAuraProcHandler.cpp). Every Volley on anyone,
    // every swing on the tank.
    SPELL_TWISTED_REFLECTION    = 21063,
    // His Thunderclap: a ten yard slow and -35% attack speed on the melee every 7-12 seconds, and
    // dispel type magic.
    SPELL_KAZZAK_THUNDERCLAP    = 8078,
    // Curse, a 250 mana a second leech on a mana user; at no mana, 21058 on the carrier's allies.
    SPELL_MARK_OF_KAZZAK        = 21056,
};

// Shadow Bolt Volley (21341) is radius index 12, a hundred yards. Pets and totems inside that die
// to it, and each death is a Capture Soul. Ten more for whoever walks in from the edge.
constexpr float KAZZAK_MINION_KILL_RANGE = 110.0f;

// Cleave (16044) chains to ten targets in front of him. Twelve yards net of his size, as for
// Kirtonos, keeps everyone but his victim behind his shoulders.
constexpr float KAZZAK_CLEAVE_CONE_RANGE = 12.0f;
constexpr float KAZZAK_CLEAVE_CLEAR_ARC = 170.0f * float(M_PI) / 180.0f;

// Mark of Kazzak's explosion, 21058: radius index 18, fifteen yards. The carrier walks out with
// about four leech ticks left, which at a run is twenty five yards.
constexpr float KAZZAK_MARK_BLAST_RADIUS = 15.0f;
constexpr uint32 KAZZAK_MARK_RUN_MANA = 1000;

// The raids whose only entry so far is the totems their fights want. See GetTotemTactics.
enum RaidTotemCreatures
{
    NPC_ONYXIA                  = 10184,
    NPC_ONYXIAN_WHELP           = 11262,
    NPC_ONYXIAN_WARDER          = 12129,

    NPC_VAELASTRASZ             = 13020,
    NPC_FIREMAW                 = 11983,
    NPC_EBONROC                 = 14601,
    NPC_FLAMEGOR                = 11981,

    NPC_LORD_KRI                = 15511,
    NPC_VISCIDUS                = 15299,
    NPC_PRINCESS_HUHURAN        = 15509,
    NPC_OURO                    = 15517,

    NPC_GRAND_WIDOW_FAERLINA    = 15953,
    NPC_MAEXXNA                 = 15952,
    NPC_HEIGAN_THE_UNCLEAN      = 15936,
    NPC_GROBBULUS               = 15931,
    NPC_THADDIUS                = 15928,
    NPC_THANE_KORTHAZZ          = 16064,
    NPC_SAPPHIRON               = 15989,
    NPC_KELTHUZAD               = 15990,
};

// A creature whose whole entry is the totems its fight wants: every positioning, control and
// interrupt field left at the zero that means "leave it alone".
DungeonCreatureTactic TotemTactic(uint32 creatureEntry, uint8 wantedTotems, bool wantsTremor = false,
                                  uint8 tankPartyTotems = 0)
{
    DungeonCreatureTactic tactic = {};
    tactic.creatureEntry = creatureEntry;
    tactic.wantsTremorTotem = wantsTremor;
    tactic.wantedTotems = wantedTotems;
    tactic.tankPartyTotems = tankPartyTotems;
    return tactic;
}

// A creature whose whole entry is a frontal cone: the tank faces it away and everyone else keeps off
// its front half within range.
DungeonCreatureTactic ConeTactic(uint32 creatureEntry, float coneRange)
{
    DungeonCreatureTactic tactic = {};
    tactic.creatureEntry = creatureEntry;
    tactic.frontalConeRange = coneRange;
    return tactic;
}

// Baron Geddon. Ranged and healers stand outside Inferno and Armageddon, which reach twenty yards
// from his centre to theirs. The standoff is measured the way GetDistance measures, net of both
// bounding radii, and his is four: twenty one leaves a caster about twenty five and a half from his
// centre, and the three yard deadband in HoldTacticalStandoff never lets one settle inside twenty
// two. His combat reach is eight, so every caster's thirty yards still reaches him from there.
DungeonCreatureTactic GeddonTactic()
{
    DungeonCreatureTactic tactic = TotemTactic(NPC_BARON_GEDDON, DT_TOTEM_FIRE_RESISTANCE);
    tactic.rangedStandoff = 21.0f;
    tactic.healerStandoff = 21.0f;
    return tactic;
}

// Shazzrah. The ring in GetBossRings keeps ranged and healers outside Arcane Explosion; this is the
// chase distance that matches it. A caster chase distance is net of both combat reaches (Unit::
// GetMaxChaseDistance), his four and a half and a player's one and a half, so twenty eight lets a
// caster that walks in after him stop at most thirty four from his centre: outside the explosion's
// thirty and inside the thirty six a thirty yard spell reaches from.
DungeonCreatureTactic ShazzrahTactic()
{
    DungeonCreatureTactic tactic = {};
    tactic.creatureEntry = NPC_SHAZZRAH;
    tactic.rangedStandoff = 28.0f;
    tactic.healerStandoff = 28.0f;
    // Counterspell (19715): instant, radius index 11, forty five yards round him, and it locks the
    // school of whatever is being cast for ten seconds. boss_shazzrah.cpp casts the first 9.5 to
    // 11.5 seconds in and the rest every 15.7 to 21.1. On 2026-12-26 the first one caught both
    // priests a second into their first heals and the melee died through the ten seconds of
    // lockout that followed.
    tactic.lockoutFirstMinMs = 9500;
    tactic.lockoutFirstMaxMs = 11500;
    tactic.lockoutRepeatMinMs = 15700;
    tactic.lockoutRepeatMaxMs = 21100;
    tactic.lockoutRadius = 47.0f;
    return tactic;
}

// Sulfuron. Flame Spear (19781) is 850 to 1,150 fire in ten yards (radius index 13) round a random
// attacker every 12 to 16 seconds (boss_sulfuron_harbinger.cpp). On 2026-12-26 it hit 13 to 19 of
// the raid a cast, 162,000 in the attempt, where Era kills average 622 a kill: the ranged and
// healers stood in one clump. Eleven keeps each one out of its neighbours' splash.
DungeonCreatureTactic SulfuronTactic()
{
    DungeonCreatureTactic tactic = TotemTactic(NPC_SULFURON_HARBINGER, DT_TOTEM_FIRE_RESISTANCE);
    tactic.allySpreadRadius = 11.0f;
    return tactic;
}

// Majordomo's adds. Ranged and healers stand outside the area each one hits around itself:
// Shadow Shock (20603) from a Healer, radius index 9, twenty yards, which in Era hit about nineteen
// players a cast for ~840 shadow; Blast Wave (20229) from an Elite, radius index 13, ten yards.
// The standoff is net of both bounding radii, so twenty one keeps a caster out of the shock.
DungeonCreatureTactic MajordomoAddTactic(uint32 creatureEntry, float standoff)
{
    DungeonCreatureTactic tactic = {};
    tactic.creatureEntry = creatureEntry;
    tactic.rangedStandoff = standoff;
    tactic.healerStandoff = standoff;
    // One at a time, Healers first: an area spell spreads the raid's damage over eight adds that
    // each have to die anyway, and every one of them hit also hits whichever Healer is sheeped.
    tactic.keepAreaDamageOff = true;
    return tactic;
}

// Molten Core's elite trash: a frontal cone the tank turns away and everyone else keeps off, a
// standoff for the ranged and the healers outside an area pulse around the mob, and the fire
// resistance totem for the fire ones. Any of the three may be zero.
DungeonCreatureTactic McTrashTactic(uint32 creatureEntry, float cone, float standoff, uint8 totems)
{
    DungeonCreatureTactic tactic = TotemTactic(creatureEntry, totems);
    tactic.frontalConeRange = cone;
    tactic.rangedStandoff = standoff;
    tactic.healerStandoff = standoff;
    return tactic;
}

// A creature the casters keep their area spells off, so a pack meant to die one at a time does.
DungeonCreatureTactic NoAreaTactic(uint32 creatureEntry)
{
    DungeonCreatureTactic tactic = {};
    tactic.creatureEntry = creatureEntry;
    tactic.keepAreaDamageOff = true;
    return tactic;
}

// Garr's Firesworn: no area damage on them, and the casters outside Eruption (19497, fifteen
// yards) of any that is not banished.
DungeonCreatureTactic FireswornTactic()
{
    DungeonCreatureTactic tactic = NoAreaTactic(NPC_FIRESWORN);
    tactic.rangedStandoff = 19.0f;
    tactic.healerStandoff = 19.0f;
    return tactic;
}

// Blackrock Depths.
//
// Bosses enumerated from creature_template for map 230 rather than from the script directory, and
// the event-summoned ones added by hand because they have no spawn row: the six Ring of Law
// opponents (9027-9032), Hurley Blackbreath and Watchman Doomgrip. Of roughly forty, the ones with
// nothing here and why:
//
//   High Interrogator Gerstahn's Psychic Scream is the only fear in the instance outside the
//   optional arena challenge, so Tremor is not worth a slot for the run. Bael'Gar's Spawn are
//   non-elite level forty nines the default target rules already handle. Golem Lord Argelmach brings
//   his golems in on aggro, which is a pull rather than a mechanic. Magmus's script drives the Iron
//   Hall doors and adds War Stomp below half health, nothing more. The Ring of Law's Polymorph,
//   Anti-Magic Shield and Paralyzing Poison land on one bot at a time, and nothing in this table
//   -- a distance, a kill order -- changes whether they do. Emperor Thaurissan's CallForHelp every twenty seconds pulls the throne room, which
//   the player has to clear first; no table entry makes that safe.
enum BlackrockDepthsCreatures
{
    NPC_ANVILRAGE_MEDIC          = 8894,
    NPC_PRINCESS_MOIRA           = 8929,
    NPC_LORD_ROCCOR              = 9025,
    NPC_VILEREL                  = 9036,
    NPC_BURNING_SPIRIT           = 9178,
    NPC_COMMANDER_GORSHAK        = 9020,
};

enum BlackrockDepthsSpells
{
    // Lord Incendius. Effect two is a persistent area aura dealing a hundred fire damage every
    // three seconds where it lands, on an eleven to fourteen second repeat. Thirty three a second
    // is nearly three times Jammal'an's Flamestrike, which Sunken Temple leaves alone.
    SPELL_FIRE_STORM             = 13899,
};

// Lord Roccor casts the same Ground Tremor (6524) as Atal'alarion, on a nine to fourteen second
// repeat, so the same distance clears it.
constexpr float BRD_GROUND_TREMOR_STANDOFF = ST_ATALALARION_STANDOFF;

// Stratholme.
//
// Bosses enumerated from creature_template for map 329 and the event summons added by hand, since
// half of them have no spawn row: Ramstein, Timmy, Balnazzar, The Unforgiven, the Black Guard
// Sentries, Postmaster Malown, the Crimson Riflemen and the cadaver and scarab summons. Baron
// Rivendare, Hearthsinger Forresten, Archivist Galford, Malor, Skul and Stonespine have no C++ at
// all -- EventAI and spell lists only -- so a search of the script directory misses every one.
//
// Facts here read off the data rather than the guides:
//
//   Baron Rivendare carries Unholy Aura (17467) from spawn: 17466 every two seconds, a hundred and
//   fifty shadow to everyone within radius index 10, thirty yards. That is seventy five a second
//   on each member standing in it, and most of what drains a healer in this fight. Melee and a
//   thirty yard caster cannot avoid it; a healer, at forty, can.
//
//   His Raise Dead (17473) is a twelve second periodic Death Pact (17471), a health leech of ten
//   at multiplier two hundred whose only spell_script_target is Mindless Skeleton (11197): about
//   two thousand health back per living skeleton, and the skeleton kills itself (EventAI
//   1119701). Raise Dead is also what summons them: creature_spells_scripts 17473 casts 17475 to
//   17480, one Mindless Skeleton at each of six fixed points round the wall of his room, on the
//   fifteen second repeat of his spell list (104400). At health multiplier 0.11 they die to almost
//   anything, and a shackled one is a skeleton kept alive to heal him, so they are intercepted by
//   the damage dealers the moment they appear and never controlled. His Shadow
//   Bolt lands on a random target and cannot be interrupted: his mechanic_immune_mask carries
//   MECHANIC_INTERRUPT.
//
//   Crypt Scarabs (10577) despawn themselves on reaching five yards of their victim -- EventAI
//   1057701, a repeatable range event with no condition. Nerub'enkan's four to eight at a time
//   are a distraction that does no damage, which is why they are ignored below.
//
//   Grand Crusader Dathrohan becomes Balnazzar through UpdateEntry at forty percent, so the
//   creature changes entry mid-fight, 10812 to 10813, with a full heal. Anything keyed to the boss
//   needs both entries, and the two halves want different distances.
//
// What cannot go in this table, so the player has to drive it: the forty five minute Baron run
// starts on the gauntlet gate; both rat traps drop their portcullises and spawn thirty plagued
// critters when anybody or any pet steps within five and a half yards of them; the first
// abomination pulled in the Slaughter Square closes the gauntlet portcullis behind the group and
// walks one more abomination to the square's entrance every thirty five to forty five seconds; and
// eleven Scarlet entries flee at fifteen percent, which nothing in the bots chases.
enum StratholmeCreatures
{
    NPC_BROKEN_CADAVER           = 10383,
    NPC_SKELETAL_GUARDIAN        = 10390,
    NPC_THUZADIN_SHADOWCASTER    = 10398,
    NPC_THUZADIN_NECROMANCER     = 10400,
    NPC_VENOM_BELCHER            = 10417,
    NPC_CRIMSON_CONJUROR         = 10419,
    NPC_CRIMSON_INITIATE         = 10420,
    NPC_CRIMSON_DEFENDER         = 10421,
    NPC_CRIMSON_SORCERER         = 10422,
    NPC_CRIMSON_PRIEST           = 10423,
    NPC_CRIMSON_BATTLE_MAGE      = 10425,
    NPC_CRIMSON_INQUISITOR       = 10426,
    NPC_MAGISTRATE_BARTHILAS     = 10435,
    NPC_BARONESS_ANASTARI        = 10436,
    NPC_RAMSTEIN_THE_GORGER      = 10439,
    NPC_BARON_RIVENDARE          = 10440,
    NPC_SHRIEKING_BANSHEE        = 10463,
    NPC_THE_UNFORGIVEN           = 10516,
    NPC_CRYPT_SCARAB             = 10577,
    NPC_ARCHIVIST_GALFORD        = 10811,
    NPC_GRAND_CRUSADER_DATHROHAN = 10812,
    NPC_BALNAZZAR                = 10813,
    NPC_CANNON_MASTER_WILLEY     = 10997,
    NPC_MALOR_THE_ZEALOUS        = 11032,
    NPC_CRIMSON_RIFLEMAN         = 11054,
    NPC_POSTMASTER_MALOWN        = 11143,
    NPC_MINDLESS_SKELETON        = 11197,
};

// Outside the ten yard band, radius index 13: Anastari's Silence, Barthilas's Crowd Pummel,
// Galford's Fire Nova, Malor's Ground Smash, The Unforgiven's Frost Nova, Malown's Wailing Dead,
// and on the trash Arcane Explosion, Blast Wave and Frost Nova.
constexpr float STRAT_TEN_YARD_AOE_STANDOFF = MARA_TEN_YARD_AOE_STANDOFF;

// Outside radius index 9, twenty yards, with the same reasoning as ST_ATALALARION_STANDOFF: the
// caster ladder falls back to twenty, fifteen and ten, all of which are inside.
constexpr float STRAT_TWENTY_YARD_AOE_STANDOFF = ST_ATALALARION_STANDOFF;

// Outside Balnazzar's Shadow Shock (17399), radius index 18, fifteen yards, every eleven seconds,
// which also clears his eight yard Psychic Scream.
constexpr float STRAT_BALNAZZAR_STANDOFF = 20.0f;

// Outside Baron Rivendare's thirty yard Unholy Aura, for the healer only. See the note above the
// enum: nobody casting thirty yard spells can stand out of it and still hit him.
constexpr float STRAT_UNHOLY_AURA_STANDOFF = 32.0f;

// Upper Blackrock Spire.
//
// The map is shared with Lower Blackrock Spire, which is why everything below is keyed to a UBRS
// entry or to a measured patch of UBRS floor: nothing here may change how the lower half plays.
// UBRS is everything above z 65 -- Dragonspire Hall at 71 to 82, Emberseer and the Rookery at 91,
// the Hall of Blackhand, the stadium, the furnace and the Spire Throne at 110 to 117.
//
// Read off this server's world database and scripts rather than a guide, per CONTRIBUTING.md. Bosses
// enumerated from creature_template first: Pyroguard Emberseer, Solakar Flamewreath, Gyth and
// Warchief Rend Blackhand, General Drakkisath and Rookery Hatchers/Guardians are EventAI driven
// from spell lists; The Beast is the only one with a script, boss_the_beast.cpp.
enum BlackrockSpireCreatures
{
    NPC_PYROGUARD_EMBERSEER       = 9816,
    NPC_BLACKHAND_DREADWEAVER     = 9817,
    NPC_BLACKHAND_SUMMONER        = 9818,
    NPC_RAGE_TALON_FLAMESCALE     = 10083,
    NPC_LORD_VICTOR_NEFARIUS      = 10162,
    NPC_SOLAKAR_FLAMEWREATH       = 10264,
    NPC_BLACKHAND_ASSASSIN        = 10318,
    NPC_GYTH                      = 10339,
    NPC_GENERAL_DRAKKISATH        = 10363,
    NPC_RAGE_TALON_CAPTAIN        = 10371,
    NPC_RAGE_TALON_FIRE_TONGUE    = 10372,
    NPC_WARCHIEF_REND_BLACKHAND   = 10429,
    NPC_THE_BEAST                 = 10430,
    NPC_CHROMATIC_WHELP           = 10442,
    NPC_CHROMATIC_DRAGONSPAWN     = 10447,
    NPC_SUMMONED_DREADWEAVER      = 10680,
    NPC_SUMMONED_VETERAN          = 10681,
    NPC_ROOKERY_HATCHER           = 10683,
    NPC_BLACKHAND_DRAGON_HANDLER  = 10742,
    NPC_CHROMATIC_ELITE_GUARD     = 10814,
};

enum BlackrockSpireSpells
{
    // Rage Talon Flamescale's and General Drakkisath's Flamestrikes. Both are a five yard patch
    // (radius index 8) laid at a random member and left burning for eight seconds.
    SPELL_UBRS_FLAMESTRIKE_FLAMESCALE  = 16102,
    SPELL_UBRS_FLAMESTRIKE_DRAKKISATH  = 16419,

    // Drakkisath's Conflagration, instant, on his victim. Three auras: a fire DoT, a ten second
    // confuse (aura 5), and a periodic trigger of 16806 -- school damage in a five yard radius
    // (index 8) around the carrier. So the confused tank wanders, and everybody it wanders into
    // burns.
    SPELL_UBRS_CONFLAGRATION           = 16805,
};

enum BlackrockSpireObjects
{
    // Rookery Egg. A gameobject trap, data2 radius 3, data3 spell 16474 (Create Rookery Spawner)
    // and one charge, on 271 spawns: 198 across the Rookery floor at z 91, the rest in the
    // stadium's two dragon pens east of the gate at z 111.
    GO_ROOKERY_EGG                     = 175124,
};

// Outside Pyroguard Emberseer's Fire Nova (16079), instant, radius index 13, every eleven
// seconds, and the Flamescale's and Fire Tongue's Fire Novas, the same ten yards.
constexpr float UBRS_TEN_YARD_AOE_STANDOFF = MARA_TEN_YARD_AOE_STANDOFF;

// Outside The Beast's Terrifying Roar (14100) and Flamebreak (16785), both radius index 13, ten
// yards, and with a margin, because he moves: a ranged bot standing exactly at eleven is feared
// by the first step he takes towards it.
constexpr float UBRS_BEAST_STANDOFF = 14.0f;

// Gyth's three breaths -- Corrosive Acid Breath 16359, Freeze 16350 and Flame Breath 16390 -- are
// all radius index 9, twenty yards, aimed down his facing. Two yards of margin for his own size.
// Drakkisath casts the same Flame Breath, so he uses this too.
constexpr float UBRS_GYTH_BREATH_RANGE = 22.0f;

// Scholomance.
//
// Read off this server's world database and scripts rather than a guide, per CONTRIBUTING.md, with the
// bosses enumerated from creature_template first. Scripted: Vectus, The Ravenian, Ras
// Frostwhisper, Lorekeeper Polkelt, Lord Alexei Barov, Jandice Barov, Instructor Malicia, Lady
// Illucia Barov and Doctor Theolen Krastinov. EventAI from spell lists, and so invisible to a
// search of the scripts: Darkmaster Gandling, Kirtonos the Herald, Rattlegore, Marduk Blackpool,
// Kormok, Death Knight Darkreaver, Lord Blackwood and the Blood Steward of Kirtonos. Every spell
// below was resolved by its effect, aura and radius in spell_template.
enum ScholomanceCreatures
{
    NPC_DARKMASTER_GANDLING          = 1853,
    NPC_SCHOLOMANCE_ADEPT            = 10469,
    NPC_SCHOLOMANCE_ACOLYTE          = 10471,
    NPC_SCHOLOMANCE_OCCULTIST        = 10472,
    NPC_SCHOLOMANCE_NECROMANCER      = 10477,
    NPC_RISEN_ABERRATION             = 10485,
    NPC_RISEN_WARRIOR                = 10486,
    NPC_DISEASED_GHOUL               = 10495,
    NPC_NECROFIEND                   = 11551,
    NPC_RISEN_CONSTRUCT              = 10488,
    NPC_RISEN_BONEWARDER             = 10491,
    NPC_SPECTRAL_TUTOR               = 10498,
    NPC_SPECTRAL_RESEARCHER          = 10499,
    NPC_SPECTRAL_TEACHER             = 10500,
    NPC_JANDICE_BAROV                = 10503,
    NPC_LORD_ALEXEI_BAROV            = 10504,
    NPC_INSTRUCTOR_MALICIA           = 10505,
    NPC_KIRTONOS_THE_HERALD          = 10506,
    NPC_THE_RAVENIAN                 = 10507,
    NPC_RAS_FROSTWHISPER             = 10508,
    NPC_LADY_ILLUCIA_BAROV           = 10502,
    NPC_LOREKEEPER_POLKELT           = 10901,
    NPC_VECTUS                       = 10432,
    NPC_MARDUK_BLACKPOOL             = 10433,
    NPC_SCHOLOMANCE_HANDLER          = 11257,
    NPC_DOCTOR_THEOLEN_KRASTINOV     = 11261,
    NPC_ILLUSION_OF_JANDICE_BAROV    = 11439,
    NPC_SCHOLOMANCE_DARK_SUMMONER    = 11582,
    NPC_RISEN_GUARDIAN               = 11598,
    NPC_RATTLEGORE                   = 11622,
    NPC_DEATH_KNIGHT_DARKREAVER      = 14516,
    NPC_KORMOK                       = 16118,
    NPC_BONE_MINION                  = 16119,
    NPC_BONE_MAGE                    = 16120,
};

enum ScholomanceSpells
{
    // Vectus's Flamestrike, a three second cast on his own position every thirty seconds that
    // leaves a five yard persistent area (effect 27, radius index 8) burning where he stood.
    SPELL_SCHOLO_FLAMESTRIKE_VECTUS    = 18399,

    // Kormok's Bone Mages lay the same five yard Flamestrike as Blackrock Spire's Flamescale.
    SPELL_SCHOLO_FLAMESTRIKE_BONE_MAGE = 16102,

    // Diseased Ghoul's Cloud of Disease, laid where it dies: a five yard persistent area of
    // nature damage. Twenty six ghouls, killed in melee, which is to say under the melee.
    SPELL_SCHOLO_CLOUD_OF_DISEASE      = 17742,

    // Lorekeeper Polkelt's Volatile Infection, on his victim every thirty two seconds from
    // thirty eight in. A disease whose periodic trigger (24929, radius index 13, targets 22 and 30)
    // deals 874 nature to every ally within ten yards of the carrier.
    SPELL_SCHOLO_VOLATILE_INFECTION    = 24928,
};

// Outside a ten yard area round the caster, radius index 13, with the same reasoning as
// STRAT_TEN_YARD_AOE_STANDOFF.
constexpr float SCHOLO_TEN_YARD_AOE_STANDOFF = MARA_TEN_YARD_AOE_STANDOFF;

// Outside a twenty yard area round the caster, radius index 9. See ST_ATALALARION_STANDOFF.
constexpr float SCHOLO_TWENTY_YARD_AOE_STANDOFF = ST_ATALALARION_STANDOFF;

// Outside a five yard area round the caster, radius index 8, with room for the caster to step.
// The same number, for the same reason, as Solakar Flamewreath's War Stomp.
constexpr float SCHOLO_FIVE_YARD_AOE_STANDOFF = 10.0f;

// Lord Alexei Barov carries Baron Rivendare's Unholy Aura (17467), thirty yards, for the healer.
constexpr float SCHOLO_UNHOLY_AURA_STANDOFF = STRAT_UNHOLY_AURA_STANDOFF;

// Kirtonos's Wing Flap (12882) is a ten yard cone knockback down his facing (implicit target 24,
// radius index 13) and his Swoop (18144) a five yard cone stun. Two yards for his size.
constexpr float SCHOLO_KIRTONOS_CONE_RANGE = 12.0f;

DungeonTactics MakeTotemOnlyTactics(uint32 mapId, char const* name,
                                    std::vector<DungeonCreatureTactic> creatures);

// The open world of map 0, for its world boss. Lord Kazzak's whole entry: his Cleave cone; a second
// tank on his threat list, because a tank death is 70,000 healing to him and his Void Bolt then
// goes to whoever is next, which is a 3,300 health caster unless another tank is there; and his
// Mark as a run-out aura once its carrier is nearly empty, since at no mana its leech becomes
// 4,000 shadow on every ally within fifteen yards (spell 21058, radius index 18).
DungeonTactics EasternKingdomsTactics()
{
    DungeonCreatureTactic kazzak = ConeTactic(NPC_LORD_KAZZAK, KAZZAK_CLEAVE_CONE_RANGE);
    kazzak.offTankSecondOnThreat = true;
    // Clear of his victim's five yards: at his melee reach of about four and three quarter yards,
    // eighty five degrees off his front is six and a half yards from the tank.
    kazzak.frontalConeArc = KAZZAK_CLEAVE_CLEAR_ARC;

    DungeonTactics tactics = MakeTotemOnlyTactics(MAP_EASTERN_KINGDOMS, "Eastern Kingdoms", { kazzak });
    tactics.spreadAuras = { { SPELL_MARK_OF_KAZZAK, KAZZAK_MARK_BLAST_RADIUS, KAZZAK_MARK_RUN_MANA } };
    return tactics;
}

// Zul'Gurub, built from one function per encounter so that each can be written, reviewed and
// merged on its own. Each function appends to the entry: its creatures, and any instance-wide
// field its fight needs (ground hazards, spread auras, focus order, ignored entries). The
// reasoning for each is in docs/encounters/zg-<slug>.md. A function left empty adds nothing, and
// the instance then behaves as it did with no entry at all.

// High Priestess Jeklik. Everything here is read off boss_jeklik.cpp; the reasoning, the Classic Era
// comparison and the timeline are in docs/encounters/zg-jeklik.md.
enum ZGJeklikData
{
    NPC_JEKLIK                      = 14517,
    // Six at forty seconds, each sent at a random raid member. Also trash in and below her room.
    NPC_JEKLIK_BLOODSEEKER_BAT      = 11368,
    // Phase one, over half health.
    SPELL_JEKLIK_SCREECH            = 6605,
    // Phase two.
    SPELL_JEKLIK_MIND_FLAY          = 23953,
    // Plus two physical damage taken, and a curse: nothing to spend a mage's global cooldown on.
    SPELL_JEKLIK_CURSE_OF_BLOOD     = 16098,
    // What trap gameobject 177764 casts, the fire her bombers leave: 750 to everyone in ten yards.
    SPELL_JEKLIK_LIQUID_FIRE_GROUND = 19628,
};

constexpr float JEKLIK_PHASE_TWO_PERCENT = 50.0f;
// Sonic Burst (23918), radius index 9: 1,750 to 2,250 and ten seconds of silence, centre to centre.
constexpr float JEKLIK_SONIC_BURST_RADIUS = 20.0f;
// Swoop (23919) is a five yard cone; three more for her size.
constexpr float JEKLIK_SWOOP_CONE_RANGE = 8.0f;
// Net of both bounding radii, so a yard or so outside the ring and inside every thirty yard spell.
constexpr float JEKLIK_STANDOFF = 22.0f;
// Screech reaches five yards. Twelve and a half is clear of it, and is also just past the ten yards
// (net) her Charge needs, which goes to the nearest target beyond that: a tank there takes it in
// plate instead of a caster in cloth.
constexpr float JEKLIK_SPARE_TANK_RANGE = 12.5f;

void AddZGJeklik(DungeonTactics& tactics)
{
    DungeonCreatureTactic jeklik = ConeTactic(NPC_JEKLIK, JEKLIK_SWOOP_CONE_RANGE);
    jeklik.rangedStandoff = JEKLIK_STANDOFF;
    jeklik.healerStandoff = JEKLIK_STANDOFF;
    // Screech fears whoever holds her, and she turns to the next name on her threat list that is
    // not afraid. That has to be a tank. Tremor for the melee parties: it reaches five yards.
    jeklik.wantsTremorTotem = true;
    jeklik.tremorForTankParty = true;
    jeklik.offTankSecondOnThreat = true;
    // Great Heal (23954): four seconds, 92,500 to 107,500, every 20 to 25 seconds below half.
    jeklik.healsBelowPercent = JEKLIK_PHASE_TWO_PERCENT;
    jeklik.interruptEveryHeal = true;
    tactics.creatures.push_back(jeklik);

    tactics.groundHazardSpellIds.push_back(SPELL_JEKLIK_LIQUID_FIRE_GROUND);

    // The bats before her. Both are listed because a target as heavy as she is gives way only to an
    // add that outranks it on this list.
    tactics.focusFirst.push_back(NPC_JEKLIK_BLOODSEEKER_BAT);
    tactics.focusFirst.push_back(NPC_JEKLIK);
}

// High Priestess Mar'li. See docs/encounters/zg-marli.md.
enum MarliTactics : uint32
{
    NPC_MARLI          = 14510,
    NPC_SPAWN_OF_MARLI = 15041,
    // Magic, +50% physical damage for a minute, cast on herself on this server.
    SPELL_MARLI_ENLARGE = 24109,
};

// Casters stand outside Poison Bolt Volley (24099), thirty yards from her centre to theirs. The
// standoff is measured net of both combat reaches (hers 2.1 in troll form, 1.5 in spider form, a
// player's 1.5), so 28 is 31 to 31.6 yards from her centre and still inside a thirty yard spell.
constexpr float MARLI_CASTER_STANDOFF = 28.0f;
// SpreadOnRing's slots are three yards outside this figure and its inner edge one yard outside it:
// slots at 32, out of the Volley and in spell range of both her forms, and a walk out from
// anywhere under 30.
constexpr float MARLI_RING_RADIUS = 29.0f;

void AddZGMarli(DungeonTactics& tactics)
{
    DungeonCreatureTactic marli = {};
    marli.creatureEntry = NPC_MARLI;
    marli.rangedStandoff = MARLI_CASTER_STANDOFF;
    marli.healerStandoff = MARLI_CASTER_STANDOFF;
    // Enveloping Webs takes her tank off the threat list. PartyBotAI::UpdateMarliStandby keeps the
    // next tank out of the Webs in spider form; this keeps one on her the rest of the time.
    marli.offTankSecondOnThreat = true;
    tactics.creatures.push_back(marli);

    // A Spawn hits a quarter harder every four seconds it lives, so it dies first. She is on the
    // list behind it because a boss in hand is only left for an entry ranked above it.
    tactics.focusFirst.push_back(NPC_SPAWN_OF_MARLI);
    tactics.focusFirst.push_back(NPC_MARLI);
}

// High Priest Venoxis (boss_venoxis.cpp), docs/encounters/zg-venoxis.md. A priest to half health and
// a snake after it.
enum ZGVenoxis
{
    NPC_ZG_VENOXIS              = 14507,
    NPC_ZG_RAZZASHI_COBRA       = 11373,    // four of them, in his creature group
    NPC_ZG_PARASITIC_SERPENT    = 14884,    // level one; its bite is 300 nature every two seconds

    // 500 nature a second for ten seconds, eight yards (radius index 14), laid as a DynamicObject on
    // his own position every seven to ten seconds of the second phase, and once more as he dies.
    SPELL_ZG_VENOXIS_POISON_CLOUD = 23861,
    // 2,200 to 2,800 holy on his victim and 125 every two seconds after, dispel type magic.
    SPELL_ZG_VENOXIS_HOLY_FIRE  = 23860,
    // 2,000 health back every three seconds for fifteen, dispel type magic.
    SPELL_ZG_VENOXIS_RENEW      = 23895,
};

// Ranged and healers this far from his centre while he is a priest. Holy Nova (23858) reaches fifteen
// yards, and Holy Wrath (23979) sets the rest: it starts on the tank and jumps to whoever is nearest
// within about eleven yards, a third harder each time, up to fifty times. The melee take it, at most
// five yards from his centre; everybody else has to be a jump clear of them, and so do the totems at
// a shaman's feet, which it jumps to as readily. In one Classic Era kill twenty people were linked
// at the pull, the late hits were 5,000 to 6,700, and six died to one cast.
constexpr float ZG_VENOXIS_RING = 19.0f;

void AddZGVenoxis(DungeonTactics& tactics)
{
    DungeonCreatureTactic venoxis = {};
    venoxis.creatureEntry = NPC_ZG_VENOXIS;
    // The lower court at the foot of his stairs, where seven of eight Era kills held him. Flat at
    // 32.4, eighteen to twenty two yards apart, eleven or more from the bonfire at (-11985, -1703),
    // with floor for eight yards round each but the first one's corner. Not the landing he spawns
    // on: the ground west of it is above z 43, and past 43 the script sends him to evade.
    venoxis.dragSpots =
    {
        { -11994.0f, -1711.0f, 32.4f },
        { -11990.0f, -1692.0f, 32.4f },
        { -11974.0f, -1702.0f, 32.4f },
    };
    tactics.creatures.push_back(venoxis);

    // The cobras die first, all four before the first Holy Wrath at thirty seconds. Held out of his
    // Holy Nova by GetAddHoldStyle and GetAddHoldAwayBand below.
    tactics.focusFirst.push_back(NPC_ZG_RAZZASHI_COBRA);
    // Killed by whoever it is biting, which takes one hit; the raid does not turn for it.
    tactics.selfDefenceOnlyEntries.push_back(NPC_ZG_PARASITIC_SERPENT);
    tactics.groundHazardSpellIds.push_back(SPELL_ZG_VENOXIS_POISON_CLOUD);
}


// ZG Thekal: begin
// High Priest Thekal, Zealot Lor'Khan, Zealot Zath. docs/encounters/zg-thekal.md.
enum ZGThekal : uint32
{
    NPC_THEKAL_HIGH_PRIEST      = 14509,
    NPC_THEKAL_LORKHAN          = 11347,
    NPC_THEKAL_ZATH             = 11348,
    // The two at his feet at the pull. The same entry walks the rest of the instance, so nothing
    // here may change how the group fights one that is not beside him.
    NPC_THEKAL_PULL_TIGER       = 11361,
    // The two he summons in his tiger form (24183).
    NPC_THEKAL_GUARDIAN         = 15068,

    SPELL_THEKAL_BLOODLUST      = 24185,
    SPELL_LORKHAN_SHIELD        = 20545,
};

bool IsThekalPack(uint32 creatureEntry)
{
    return creatureEntry == NPC_THEKAL_HIGH_PRIEST || creatureEntry == NPC_THEKAL_LORKHAN ||
           creatureEntry == NPC_THEKAL_ZATH;
}

// The kill rule is not here: it is IsKilledTogetherPack, IsKilledBeforePack and the zealots' hold in
// GetAddHoldStyle. What the entry itself has to say is Lor'Khan's Great Heal (24208): a four second
// cast for 37,000 to 43,000 on whichever of the three is lowest, ten to twenty seconds in and every
// fifteen to twenty after, at any health. That is a third of a health bar, and every logged Era kill
// kicked every one. He is immune to silence but not to interrupts or stuns.
void AddZGThekal(DungeonTactics& tactics)
{
    DungeonCreatureTactic lorkhan = {};
    lorkhan.creatureEntry = NPC_THEKAL_LORKHAN;
    lorkhan.healsBelowPercent = 100.0f;
    lorkhan.interruptEveryHeal = true;
    tactics.creatures.push_back(lorkhan);
}
// ZG Thekal: end

// ZG Gahz'ranka: begin
// Gahz'ranka (boss_gahzranka.cpp). See docs/encounters/zg-gahzranka.md.
//
// Slam (24326) was a full swing of his plus 250 on this server, some 2,800 before armour, on
// everyone within thirty yards of his centre, every twelve to twenty seconds. The ring in
// GetBossRings keeps ranged and healers outside it; this is the chase distance that agrees with it.
// His combat reach is fifteen, so a thirty yard spell reaches him from forty six and a half, and
// seventeen net of both reaches is thirty three and a half from his centre.
// Since 2026-12-28 Slam does 321 to 356 every half minute, as in Classic Era; the ring stays because it
// costs nothing.
enum ZGGahzrankaIds
{
    NPC_GAHZRANKA               = 15114,
    SPELL_GAHZRANKA_FROST_BREATH = 16099,
};
constexpr float GAHZRANKA_SLAM_RADIUS = 30.0f;
constexpr float GAHZRANKA_STANDOFF = 17.0f;

void AddZGGahzranka(DungeonTactics& tactics)
{
    DungeonCreatureTactic gahzranka = {};
    gahzranka.creatureEntry = NPC_GAHZRANKA;
    gahzranka.rangedStandoff = GAHZRANKA_STANDOFF;
    gahzranka.healerStandoff = GAHZRANKA_STANDOFF;
    // Every Massive Geyser zeroes his threat list. Whoever is first on it afterwards should be a
    // tank, and with two of them building threat it nearly always is.
    gahzranka.offTankSecondOnThreat = true;
    tactics.creatures.push_back(gahzranka);
}
// ZG Gahz'ranka: end
// ZG Jin'do: begin
enum JindoEncounter
{
    NPC_JINDO                  = 11380,
    NPC_JINDO_SHADE            = 14986,
    NPC_JINDO_HEALING_WARD     = 14987,
    NPC_JINDO_BRAIN_WASH_TOTEM = 15112,

    SPELL_JINDO_HEX            = 17172,
    SPELL_JINDO_DELUSIONS      = 24306,
};

// Jin'do the Hexxer. The ward (1,000 health, 10,000 healing on him every three seconds) and then
// the Brain Wash Totem (4,000 health, a player charmed for as long as it stands) die before
// anything else is hit, by order of whoever sees one first; the tanks stay where they are, because
// Hex takes the holder off the top of his threat list and the other tank has to be next on it. His
// shades are visible to, and can be hurt by, only a player carrying Delusions, so the group as a
// whole leaves them alone and the carriers hunt them: see PartyBotAI::SelectCursedShade.
void AddZGJindo(DungeonTactics& tactics)
{
    DungeonCreatureTactic jindo = {};
    jindo.creatureEntry = NPC_JINDO;
    jindo.offTankSecondOnThreat = true;
    tactics.creatures.push_back(jindo);

    tactics.focusFirst.push_back(NPC_JINDO_HEALING_WARD);
    tactics.focusFirst.push_back(NPC_JINDO_BRAIN_WASH_TOTEM);
    tactics.interceptEntries.push_back(NPC_JINDO_HEALING_WARD);
    tactics.interceptEntries.push_back(NPC_JINDO_BRAIN_WASH_TOTEM);
    tactics.interceptSparesTank = true;
    tactics.selfDefenceOnlyEntries.push_back(NPC_JINDO_SHADE);
}
// ZG Jin'do: end
// ZG Arlokk: begin
// High Priestess Arlokk (boss_arlokk.cpp; docs/encounters/zg-arlokk.md). Thirty five seconds as a
// troll, thirty five to fifty invisible with her whole threat list at zero, then back behind a
// random player as a panther for forty five and a troll for thirty, and round again. Two Zulian
// Prowlers arrive every five seconds throughout, and all of them go for whoever carries her Mark.
enum ZGArlokkCreatures
{
    NPC_ZG_ARLOKK               = 14515,
    NPC_ZG_ZULIAN_PROWLER       = 15101,
};

// Outside her Whirlwind (15589), radius index 14, eight yards. HoldTacticalStandoff only walks a
// bot out once it is three yards inside its band, so twelve is what keeps one from settling at
// under nine.
constexpr float ZG_ARLOKK_WHIRLWIND_STANDOFF = 12.0f;

void AddZGArlokk(DungeonTactics& tactics)
{
    DungeonCreatureTactic arlokk = {};
    arlokk.creatureEntry = NPC_ZG_ARLOKK;
    arlokk.rangedStandoff = ZG_ARLOKK_WHIRLWIND_STANDOFF;
    arlokk.healerStandoff = ZG_ARLOKK_WHIRLWIND_STANDOFF;
    // Gouge (12540) stuns her victim for four seconds and the script takes eighty percent of its
    // threat with it. She turns to whoever is next, which has to be a tank.
    arlokk.offTankSecondOnThreat = true;
    tactics.creatures.push_back(arlokk);

    // Three thousand health, dead in six seconds in Era. A polymorphed one heals to full and holds
    // every area spell within fifteen yards of it.
    tactics.neverControlEntries.push_back(NPC_ZG_ZULIAN_PROWLER);
}
// ZG Arlokk: end
// ZG Edge of Madness: begin
// Gri'lek, Hazza'rah, Renataki or Wushoolay, whichever the calendar has at the Brazier of Madness.
// Only Renataki has a C++ script; the other three are EventAI and spell lists 150820, 150830 and
// 150850. See docs/encounters/zg-edge-of-madness.md.
enum EdgeOfMadnessCreatures
{
    NPC_GRILEK                  = 15082,
    NPC_HAZZARAH                = 15083,
    NPC_RENATAKI                = 15084,
    NPC_WUSHOOLAY               = 15085,
    NPC_NIGHTMARE_ILLUSION      = 15163,
};

enum EdgeOfMadnessSpells
{
    // Gri'lek: six times the damage at a quarter of the speed for fifteen seconds, with his threat
    // list wiped as it starts (creature_ai_scripts 1508202).
    SPELL_GRILEK_AVATAR         = 24646,
    // Gri'lek: ten seconds of root on his victim, dispel type magic.
    SPELL_GRILEK_ROOTS          = 24648,
    // Wushoolay: a ten yard DynamicObject under his victim for fifteen seconds, about 1,000 nature
    // every five.
    SPELL_WUSHOOLAY_CLOUD       = 24683,
};

// Gri'lek's Ground Tremor (6524) reaches twenty yards from his centre and stuns for two seconds.
// Avatar triples his combat reach to 10.8 yards, so he then swings at 13.6. The circle everybody
// leaves during Avatar is the Tremor's rather than the swing's, because two seconds of stun inside
// it is four yards of his walk.
constexpr float GRILEK_AVATAR_RADIUS = 20.0f;
constexpr float GRILEK_AVATAR_THREAT_CAP = 1000.0f;

// Outside Chain Burn, which starts on Hazza'rah's victim and jumps ten yards to the next.
constexpr float HAZZARAH_STANDOFF = 20.0f;
// Outside Renataki's Gouge (24698), eight yards round him.
constexpr float RENATAKI_STANDOFF = 12.0f;
// Forked Lightning (24682) is a cone a hundred yards long. Past any spell's range there is no
// standing back out of it, only standing beside or behind him.
constexpr float WUSHOOLAY_CONE_RANGE = 40.0f;
// Chain Lightning (24680) jumps ten yards.
constexpr float WUSHOOLAY_SPREAD = 11.0f;

void AddZGEdgeOfMadness(DungeonTactics& tactics)
{
    // Gri'lek. Casters outside Ground Tremor. Avatar is in GetBossPulseAuras, the threat it wipes
    // in HoldsForTankAfterThreatWipe and GetPulseThreatCap, the root in GetUrgentDispelCasterAura.
    DungeonCreatureTactic grilek = {};
    grilek.creatureEntry = NPC_GRILEK;
    grilek.rangedStandoff = ST_ATALALARION_STANDOFF;
    grilek.healerStandoff = ST_ATALALARION_STANDOFF;
    tactics.creatures.push_back(grilek);

    // Hazza'rah. Tremor Totem takes his Sleep (24664, mechanic sleep) off the party: 8146 dispels
    // mechanics charm, fear and sleep. Nothing else does; the Sleep has no dispel type.
    DungeonCreatureTactic hazzarah = {};
    hazzarah.creatureEntry = NPC_HAZZARAH;
    hazzarah.rangedStandoff = HAZZARAH_STANDOFF;
    hazzarah.healerStandoff = HAZZARAH_STANDOFF;
    hazzarah.wantsTremorTotem = true;
    tactics.creatures.push_back(hazzarah);

    // An illusion is dead to any hit. One polymorphed is one that wakes up and kills somebody.
    tactics.neverControlEntries.push_back(NPC_NIGHTMARE_ILLUSION);

    // Renataki. A second tank on his list, because his script halves his victim's threat every
    // seven to twenty seconds and turns on somebody else.
    DungeonCreatureTactic renataki = {};
    renataki.creatureEntry = NPC_RENATAKI;
    renataki.rangedStandoff = RENATAKI_STANDOFF;
    renataki.healerStandoff = RENATAKI_STANDOFF;
    renataki.offTankSecondOnThreat = true;
    tactics.creatures.push_back(renataki);

    // Wushoolay. Everything he casts is nature, and he cannot be interrupted.
    DungeonCreatureTactic wushoolay = ConeTactic(NPC_WUSHOOLAY, WUSHOOLAY_CONE_RANGE);
    wushoolay.wantedTotems = DT_TOTEM_NATURE_RESISTANCE;
    wushoolay.allySpreadRadius = WUSHOOLAY_SPREAD;
    tactics.creatures.push_back(wushoolay);

    tactics.groundHazardSpellIds.push_back(SPELL_WUSHOOLAY_CLOUD);
}
// ZG Edge of Madness: end

// Every pack and patrol between the bosses. docs/encounters/zg-trash.md has the evidence for each
// number here. The adds that only a boss fight uses are that boss's.
enum ZulGurubTrash : uint32
{
    NPC_ZG_SHADOWCASTER         = 11338,
    NPC_ZG_SHADOW_HUNTER        = 11339,
    NPC_ZG_BLOOD_PRIEST         = 11340,
    NPC_ZG_AXE_THROWER          = 11350,
    NPC_ZG_HEADHUNTER           = 11351,
    NPC_ZG_BERSERKER            = 11352,
    NPC_ZG_BLOOD_DRINKER        = 11353,
    NPC_ZG_CHAMPION             = 11356,
    NPC_ZG_SON_OF_HAKKAR        = 11357,
    NPC_ZG_SOULFLAYER           = 11359,
    NPC_ZG_CUB                  = 11360,
    NPC_ZG_TIGER                = 11361,
    NPC_ZG_PANTHER              = 11365,
    NPC_ZG_BAT                  = 11368,
    NPC_ZG_BROODWIDOW           = 11370,
    NPC_ZG_SERPENT              = 11371,
    NPC_ZG_ADDER                = 11372,
    NPC_ZG_HAKKARI_PRIEST       = 11830,
    NPC_ZG_WITCH_DOCTOR         = 11831,
    NPC_ZG_VENOMBROOD           = 14532,
    NPC_ZG_BAT_RIDER            = 14750,
    NPC_ZG_RAPTOR               = 14821,
    NPC_ZG_WITHERED_MISTRESS    = 14825,
    NPC_ZG_SKITTERER            = 14880,
    NPC_ZG_ATALAI_MISTRESS      = 14882,
    NPC_ZG_VOODOO_SLAVE         = 14883,
    NPC_ZG_MAD_SERVANT          = 15111,
    NPC_ZG_MAD_VOIDWALKER       = 15146,

    SPELL_ZG_VOLLEY             = 22908,    // Shadow Hunter: 300 a second for 6 s, 8 yards
    SPELL_ZG_CONCOCTION         = 24024,    // Bat Rider: 3 s cast, then 4,375-5,625 fire
    SPELL_ZG_RAIN_OF_FIRE       = 24669,    // Voodoo Slave: 500 every 2 s for 10 s, 8 yards
};

// Blood Leech (24437) reaches twenty yards round the Drinker and heals it for every player caught:
// Era raids fed it a median of twelve players a cast. A caster at twenty one still reaches it.
constexpr float ZG_BLOOD_LEECH_STANDOFF = 21.0f;
// Outside a ten yard spell round the creature: Knock Away, Thunderclap, Whirling Trip.
constexpr float ZG_TEN_YARD_STANDOFF = 12.0f;
// Unstable Concoction, radius index 13, from the Rider's centre.
constexpr float ZG_CONCOCTION_RADIUS = 10.0f;

void AddZGTrash(DungeonTactics& tactics)
{
    // What dies first in a mixed pack. Healers of the pack, then the Drinker that heals itself off
    // the raid, then the casters and cursers, then the rest by how hard they hit. The ones that
    // leave something behind when they die (Broodwidow) go last. The bosses' entries were added
    // first and so stay ahead of all of these.
    for (uint32 entry : { NPC_ZG_HAKKARI_PRIEST, NPC_ZG_BLOOD_PRIEST, NPC_ZG_MAD_VOIDWALKER, NPC_ZG_BLOOD_DRINKER,
                          NPC_ZG_VOODOO_SLAVE, NPC_ZG_WITCH_DOCTOR, NPC_ZG_SHADOWCASTER,
                          NPC_ZG_WITHERED_MISTRESS, NPC_ZG_ATALAI_MISTRESS, NPC_ZG_SOULFLAYER,
                          NPC_ZG_SHADOW_HUNTER, NPC_ZG_HEADHUNTER, NPC_ZG_MAD_SERVANT,
                          NPC_ZG_RAPTOR, NPC_ZG_AXE_THROWER,
                          NPC_ZG_CHAMPION, NPC_ZG_ADDER, NPC_ZG_SERPENT, NPC_ZG_BAT_RIDER,
                          NPC_ZG_PANTHER, NPC_ZG_TIGER, NPC_ZG_SON_OF_HAKKAR, NPC_ZG_VENOMBROOD,
                          NPC_ZG_BROODWIDOW })
        if (!tactics.IsFocusFirst(entry))
            tactics.focusFirst.push_back(entry);

    DungeonCreatureTactic drinker = {};
    drinker.creatureEntry = NPC_ZG_BLOOD_DRINKER;
    drinker.rangedStandoff = ZG_BLOOD_LEECH_STANDOFF;
    drinker.healerStandoff = ZG_BLOOD_LEECH_STANDOFF;
    tactics.creatures.push_back(drinker);

    // Knock Away every ten seconds and Intimidating Roar at fifteen and then every twenty five to
    // thirty each zero his whole threat list (npc_gurubashi_berserker), so a second tank stays on
    // it; and the Roar fears everyone within eight yards for eight seconds, which is the melee.
    DungeonCreatureTactic berserker = TotemTactic(NPC_ZG_BERSERKER, 0, true);
    berserker.rangedStandoff = ZG_TEN_YARD_STANDOFF;
    berserker.healerStandoff = ZG_TEN_YARD_STANDOFF;
    berserker.offTankSecondOnThreat = true;
    berserker.tremorForTankParty = true;
    tactics.creatures.push_back(berserker);

    // Whirling Trip: a two second stun on everyone within ten yards, every seven or eight.
    DungeonCreatureTactic headhunter = {};
    headhunter.creatureEntry = NPC_ZG_HEADHUNTER;
    headhunter.rangedStandoff = ZG_TEN_YARD_STANDOFF;
    headhunter.healerStandoff = ZG_TEN_YARD_STANDOFF;
    tactics.creatures.push_back(headhunter);

    // Psychic Scream, eight yards; Fear on whoever is tanking it, every seven or eight seconds.
    for (uint32 entry : { NPC_ZG_HAKKARI_PRIEST, NPC_ZG_SOULFLAYER })
    {
        DungeonCreatureTactic fearer = TotemTactic(entry, 0, true);
        fearer.tremorForTankParty = true;
        tactics.creatures.push_back(fearer);
    }

    // Not the Son of Hakkar's Poisonous Cloud (24320): the Hakkar fight needs the raid poisoned
    // by it before each Blood Siphon.
    tactics.groundHazardSpellIds.push_back(SPELL_ZG_VOLLEY);
    tactics.groundHazardSpellIds.push_back(SPELL_ZG_RAIN_OF_FIRE);
}
// ZG Hakkar: begin
enum ZGHakkarIds
{
    NPC_ZG_HAKKAR               = 14834,
};

// Hakkar. The siphon cycle -- a Son of Hakkar fetched, held and killed in the middle of the raid --
// is PartyBotAI::UpdateHakkarPlan; the table carries the two things it has fields for.
//
// Cause Insanity (24327) charms his tank for ten seconds every twenty to twenty five, so a second
// tank stays on his threat list all fight. He cannot be taunted: see GetHakkarThreatReference for
// how the damage dealers are kept under that second tank.
//
// Corrupted Blood (24328) is 875 to 1,125 shadow and 200 every two seconds for ten in ten yards
// (radius index 13) round a random target, every 14 to 16 seconds, and no dispel removes it. Eleven
// yards between ranged and healers keeps each cast to one of them. The raid stands together only
// for the ten seconds round each Son's death.
//
// No Tremor Totem: it skips a charmed tank, who is its enemy for as long as the charm lasts.
void AddZGHakkar(DungeonTactics& tactics)
{
    DungeonCreatureTactic hakkar = {};
    hakkar.creatureEntry = NPC_ZG_HAKKAR;
    hakkar.offTankSecondOnThreat = true;
    hakkar.allySpreadRadius = 11.0f;
    // The open floor south of his stairs, where the raid killed him on 2026-12-28 at 04:15. On the
    // next pull a chase after three damage dealers ended with him and Grav in the railing beside the
    // stairs, at (-11773, -1653): no healer had line of sight to Grav there, one of them from a yard
    // away, and he died of it.
    hakkar.dragSpots = { { -11790.0f, -1671.0f, 52.92f } };
    tactics.creatures.push_back(hakkar);
}
// ZG Hakkar: end
// Bloodlord Mandokir and Ohgan. docs/encounters/zg-mandokir.md has the reasoning; what is not in
// this function is in the lookups further down that name these entries.
enum MandokirData : uint32
{
    NPC_MANDOKIR                = 11382,
    NPC_OHGAN                   = 14988,

    SPELL_MANDOKIR_WHIRLWIND    = 13736,    // two second aura; 15589 hits eight yards as it ends
    SPELL_MANDOKIR_GAZE         = 24314,    // two second cast, six second aura
    SPELL_OHGAN_SUNDER          = 24317,    // -1,000 armour a stack, twenty seconds
};
// Five stacks is about fifty seconds on one tank and most of a warrior's armour gone.
uint32 const OHGAN_SUNDER_SWAP_STACKS = 5;

void AddZGMandokir(DungeonTactics& tactics)
{
    // Tremor for Intimidating Shout (19134), an eight second fear on everyone within eight yards of
    // whoever he has just charged.
    tactics.creatures.push_back(TotemTactic(NPC_MANDOKIR, 0, true));
    // Ohgan is an off-tank's until Mandokir is dead: killing him first enrages Mandokir for ninety
    // seconds (+50% damage, +65% attack speed).
    tactics.ignoreEntries.push_back(NPC_OHGAN);
}

DungeonTactics ZulGurubTactics()
{
    DungeonTactics tactics = MakeTotemOnlyTactics(MAP_ZUL_GURUB, "Zul'Gurub", {});
    AddZGJeklik(tactics);
    AddZGVenoxis(tactics);
    AddZGMarli(tactics);
    AddZGMandokir(tactics);
    AddZGEdgeOfMadness(tactics);
    AddZGGahzranka(tactics);
    AddZGThekal(tactics);
    AddZGArlokk(tactics);
    AddZGJindo(tactics);
    AddZGHakkar(tactics);
    AddZGTrash(tactics);
    return tactics;
}

// Azuregos. EventAI and spell list 61090; he has no C++ script. See docs/encounters/azuregos.md.
enum AzuregosData
{
    NPC_AZUREGOS                = 6109,
    // A two second cast at a random attacker within sixty yards: a DynamicObject, eight yards
    // (radius index 14), ten seconds, about 450 frost and 580 mana every two seconds.
    SPELL_AZUREGOS_MANASTORM    = 21097,
};

// Arcane Vacuum (21147): radius index 11, forty five yards, centre to centre. Everyone inside loses
// all threat and is put at his feet, every 30 to 45 seconds. Damage dealers at range stand outside
// it: his combat reach is seventeen and a half, so a thirty yard spell reaches him from forty nine.
constexpr float AZUREGOS_VACUUM_RADIUS = 45.0f;
// Healers cannot: forty yards has to cover the tank from there. They stand outside Chill (21098,
// twenty five yards) and Frost Breath (21099, a thirty yard cone) and are vacuumed with the melee.
constexpr float AZUREGOS_HEALER_RADIUS = 30.0f;
// A chase standoff is applied from his edge (PathInfo::UpdateForCaster), one and three quarter
// yards from his centre. A yard on top of the ring leaves a caster that walks in after him at
// forty seven and three quarters: outside the ring's clearance, inside the forty nine.
constexpr float AZUREGOS_STANDOFF_PAST_RING = 1.0f;

// Off his front: Cleave (19983) chains to ten within reach of his victim every seven seconds, and
// Frost Breath stuns everyone in front of him for five. Net of his size, as for Kazzak; the melee
// stand within twenty yards of his centre and the healers' ring is outside it.
constexpr float AZUREGOS_FRONT_RANGE = 22.0f;
constexpr float AZUREGOS_FRONT_ARC = 170.0f * float(M_PI) / 180.0f;

// The open world of Kalimdor, for its world boss, in the shape of EasternKingdomsTactics. The rest
// of the fight is in the lookups: GetBossRings, HoldsForTankAfterThreatWipe,
// MeasuresThreatAgainstHolder and GetNoCombatResurrectionEntries.
void AddAzuregos(DungeonTactics& tactics)
{
    DungeonCreatureTactic azuregos = ConeTactic(NPC_AZUREGOS, AZUREGOS_FRONT_RANGE);
    azuregos.frontalConeArc = AZUREGOS_FRONT_ARC;
    azuregos.rangedStandoff = AZUREGOS_VACUUM_RADIUS + AZUREGOS_STANDOFF_PAST_RING;
    azuregos.healerStandoff = AZUREGOS_HEALER_RADIUS + AZUREGOS_STANDOFF_PAST_RING;
    // Every Vacuum empties the list of both tanks; the second one is what he turns to when the
    // first is stunned in his breath with its Taunt down.
    azuregos.offTankSecondOnThreat = true;
    // Every damaging spell he has is frost, and it lands on the melee parties as much as the tank's.
    azuregos.wantedTotems = DT_TOTEM_FROST_RESISTANCE;

    tactics.creatures.push_back(azuregos);
    tactics.groundHazardSpellIds.push_back(SPELL_AZUREGOS_MANASTORM);
}

DungeonTactics KalimdorTactics()
{
    DungeonTactics tactics = MakeTotemOnlyTactics(MAP_KALIMDOR, "Kalimdor", {});
    AddAzuregos(tactics);
    return tactics;
}

DungeonTactics const g_dungeonTactics[] =
{
    {
        MAP_SHADOWFANG_KEEP,
        "Shadowfang Keep",

        // Nothing in the instance sleeps, charms or fears often enough to cost a shaman its earth
        // totem for the whole run. The one reliable fear belongs to Sever, who is not on the way
        // to anything, and Tremor would do nothing at all for the rest of it.
        /* wantsTremorTotem */ false,

        /* escortNpcEntries */ {},
        /* escortGuardRadius */ 0.0f,

        /* focusFirst */ {},


        /* creatures */
        {
            {
                NPC_ARCHMAGE_ARUGAL,
                // No standoff of its own. Thundershock reaches whoever is near him and Void Bolt
                // reaches everybody, so there is no distance that helps, and his room is a sunken
                // floor with a raised platform where pushing the casters out means pushing them
                // off it.
                /* rangedStandoff */ 0.0f,
                /* breakSightSpellId */ SPELL_VOID_BOLT,
                /* anchor */ 0.0f, 0.0f, 0.0f, 0.0f,
            },
        },

        /* holdLines */ {},
    },

    {
        MAP_WAILING_CAVERNS,
        "Wailing Caverns",

        // Sleep on the four Fanglords, Druid's Slumber on the trash druids, and Naralex's Nightmare
        // on Mutanus. A slept healer at this level is a wipe, and Tremor Totem is the only answer a
        // Horde group has before a priest learns Dispel Magic.
        /* wantsTremorTotem */ true,

        // The Disciple has to survive the walk to Naralex and the waves that spawn once he starts
        // the ritual, and he does not defend himself well enough to be left to it.
        /* escortNpcEntries */ { NPC_DISCIPLE_OF_NARALEX },
        // Wide enough to cover the whole of the ritual chamber, where the summons come in from
        // nine scattered points rather than from one direction.
        /* escortGuardRadius */ 40.0f,

        // A Druid of the Fang standing next to anything else is the target, because it is the one
        // that undoes the group's work on the other mob.
        /* focusFirst */ { NPC_DRUID_OF_THE_FANG },


        /* creatures */
        {
            // Grasping Vines: roots and stuns everything within ten yards, and cannot be
            // interrupted. Verdan also has the largest health pool in the instance, so the fight
            // lasts long enough for a rooted healer to matter.
            { NPC_VERDAN_THE_EVERLIVING, WC_MELEE_AOE_STANDOFF, 0, 0.0f, 0.0f, 0.0f, 0.0f },
            // Thundercrack, plus a fight fought while adds are still arriving.
            { NPC_MUTANUS_THE_DEVOURER, WC_MELEE_AOE_STANDOFF, 0, 0.0f, 0.0f, 0.0f, 0.0f },
            // Thunderclap, which is the one thing separating Pythas from the other three
            // Fanglords.
            { NPC_LORD_PYTHAS, WC_MELEE_AOE_STANDOFF, 0, 0.0f, 0.0f, 0.0f, 0.0f },
        },

        /* holdLines */ {},
    },

    {
        MAP_RAZORFEN_DOWNS,
        "Razorfen Downs",

        // Nothing in here sleeps or fears often enough to be worth an earth totem slot.
        /* wantsTremorTotem */ false,

        // Belnistrasz, for the whole of the ritual. See the note above the entries.
        /* escortNpcEntries */ { NPC_BELNISTRASZ },
        // The waves arrive from three fixed spawner points scattered around the idol room, and the
        // group fights them where they land rather than on top of him, so this has to cover the
        // room rather than the few yards around him.
        /* escortGuardRadius */ 40.0f,

        // The Geomancer is the caster in a wave that is otherwise two boars and a quilguard, and
        // the one part of it that damages Belnistrasz without walking up to him.
        /* focusFirst */ { NPC_DEATHS_HEAD_GEOMANCER },


        /* creatures */
        {
        },

        // The idol room is fought across rather than held at a choke, and the waves land in it
        // from three directions, so there is no line to hold.
        /* holdLines */ {},
    },

    {
        MAP_ZUL_FARRAK,
        "Zul'Farrak",

        // Psychic Scream, on a twenty two second cooldown, on one caster -- which on frequency
        // alone would not clear the bar Shadowfang set. It earns the slot on where it lands
        // instead: Shadowpriest Sezz'ziz arrives in the third pyramid wave, and a fear at the top
        // of those stairs scatters the group *downwards*, into the twenty trolls that have not
        // been released yet. The cost of the one that lands is the event.
        /* wantsTremorTotem */ true,

        // Bly and his four. They are freed by the group, fight beside it for the whole pyramid
        // event, and are not group members, so nothing in the heal selectors could see them.
        // Weegli is the one that matters beyond the event itself: he is the only thing that opens
        // the end door, and he stands furthest forward of the five during wave three.
        // Weegli first, and it is not a close call: he is the only thing in the instance that
        // opens the end door, so the group can lose any of the other four and still finish, and
        // cannot lose him. Bly second, because the crew fight after the event is started from his
        // gossip and a dead Bly means there is no fight to have.
        /* escortNpcEntries */ { NPC_WEEGLI_BLASTFUSE, NPC_SERGEANT_BLY, NPC_MURTA_GRIMGUT,
                                 NPC_ORO_EYEGOUGE, NPC_RAVEN },
        // The five are spread across the foot of the stairs during wave three and across the
        // landing after it, so this covers the ground they hold rather than the yards around any
        // one of them.
        /* escortGuardRadius */ 50.0f,

        // Written in kill order. Two blocks of it describe a fight where more than one entry is
        // standing in front of the group at once, and in those the order is the tactic:
        //
        //   Third pyramid wave: Nekrum Gutchewer before Shadowpriest Sezz'ziz. Both are on the
        //   list and both arrive together, and the flat list left the group choosing between them
        //   on health and then on guid. Nekrum is the damage and has no answer to being focused;
        //   Sezz'ziz is dealt with by the interrupts rather than by the damage, which the group
        //   already does for any caster in range of a Kick whatever it is currently hitting. So
        //   the party kills Nekrum while the melee take the heals off Sezz'ziz, and Sezz'ziz is
        //   still ahead of the ordinary trolls for the stretch after Nekrum dies.
        //
        //   Bly's crew, after the event: Oro Eyegouge and Murta Grimgut before Sergeant Bly. Bly
        //   is deliberately absent from the list rather than placed last on it -- he is what is
        //   left when the other two are down, and nothing needs to prefer him over anything.
        /* focusFirst */
        {
            // Raises a Skeleton of Zum'rah every five seconds until it is killed, and both
            // Zum'rah and Velratha re-summon it on a fifteen and a thirteen second timer. Nothing
            // in the target selection would otherwise touch a stationary summon.
            //
            // First in the instance and first in the Zum'rah fight, which is the whole tactic
            // rather than a preference. The Ward is the source: every five seconds it raises
            // another skeleton, for as long as it stands, so a group that kills skeletons instead
            // is doing work the Ward replaces faster than the group can clear it and never gets
            // back to the boss. It is also the cheapest thing in the fight to remove -- a
            // stationary non-elite while the group is forty six -- so the ordering costs nothing
            // and ends the stream outright.
            NPC_WARD_OF_ZUMRAH,
            // The skeletons themselves, behind the Ward that makes them and ahead of Zum'rah.
            //
            // Level thirty five non-elites against a group eleven levels above them, so turning
            // for one is a couple of swings rather than a detour, and they are the reason the
            // healer runs out of room: they arrive continuously and land on whoever is nearest,
            // which in a fight with a thirty yard area nuke in it is usually the casters. Ahead
            // of the boss for that reason, not because any one of them is dangerous.
            NPC_SKELETON_OF_ZUMRAH,
            // And what comes out of the graves. Using one summons a Zul'Farrak Zombie sixty five
            // percent of the time or a Zul'Farrak Dead Hero ten percent of it -- both elite,
            // forty three to forty six, on a thirty second leash.
            //
            // Player-triggered rather than part of Zum'rah's script, which is exactly why the
            // bots need to be told: nothing about the encounter predicts them, they appear behind
            // the group while it is facing the boss, and an unheld elite on the healer is how this
            // fight is actually lost. The Dead Hero first of the two, being the higher level of
            // them and the only one with a spell list.
            //
            // Safe to rank instance wide even though it is only Zum'rah's fight these belong to.
            // All seventy one graves sit in his half of the instance, between twenty two and
            // eighty one yards of him, and the closest is two hundred and eighteen yards from the
            // pyramid -- so there is no pull anywhere else where these could outrank a wave.
            NPC_ZULFARRAK_DEAD_HERO,
            NPC_ZULFARRAK_ZOMBIE,
            // Fire Nova Totem IV. Same shape, same fix: a stationary summon nothing in the
            // ordinary target selection would ever walk over to.
            NPC_FIRE_NOVA_TOTEM_IV,

            // Antu'sul, whose whole fight is the three things below rather than his own damage.
            //
            // He alternates two summons on one eleven to twenty two second timer, and carries
            // three self heals on top of them -- Flash Heal below sixty percent, Healing Wave of
            // Antu'sul below thirty and again at twenty. The heals the interrupt logic already
            // rates top priority and needs no help with. The summons it cannot see at all, and
            // they are what makes the fight unwinnable rather than merely long:
            //
            // The Greater Healing Ward heals him and everything around him every few seconds for
            // its whole thirty second life. Left standing it out-heals a five man group's damage
            // outright, so the boss never dies no matter how the rest of the fight goes -- which
            // is the shape of a wipe that looks like a damage problem and is not one.
            NPC_GREATER_HEALING_WARD,
            // And the Earthgrab Totem roots everyone within ten yards for four seconds out of
            // every five. That is most of a melee bot's uptime gone, and worse, a rooted bot
            // cannot walk out of anything -- so the totem that kills the group is the one nobody
            // turned around to hit.
            NPC_EARTHGRAB_TOTEM,
            // The adds are elite and he sends one at seventy five percent and two more at twenty
            // five, on top of the four broodlings the area trigger hatches on the way in. Three
            // loose elites on a healer ends the attempt, and the guides are unanimous that they
            // come before the boss does.
            NPC_SERVANT_OF_ANTUSUL,
            // Sul'lithuz Broodling is deliberately absent. The four the area trigger hatches on
            // the way in are the player's to deal with, and every second the group spends turning
            // for one is a second Antu'sul is not being damaged -- which matters more than usual
            // here, because his heals are on timers rather than on his health, so a slower fight
            // is a fight with more healing in it. Leaving the entry out means nothing prefers a
            // broodling; a bot still defends itself if one attacks it.

            // The third pyramid wave, in the order it is fought. Nekrum is the whole of that
            // wave's damage -- an elite arriving on a landing the group has already been holding
            // for two waves, with nothing in his book that undoes being focused. He dies first
            // for that reason rather than because he is the more dangerous of the two in the
            // abstract.
            NPC_NEKRUM_GUTCHEWER,
            // Heal on a fourteen second timer plus Renew, and he arrives in wave three where the
            // group is already holding against everything else. Behind Nekrum, because a healer
            // the group can interrupt is not a healer the group has to kill first, and the
            // interrupt scan already reaches him whatever the party happens to be hitting -- see
            // healsBelowPercent on his entry below, which is what makes the melee hold a global
            // for it. Still ahead of everything unlisted, so he is next once Nekrum is down.
            NPC_SHADOWPRIEST_SEZZZIZ,

            // Bly's crew, once the event is over and the five of them turn on the group. The
            // order is the one every guide gives and the creature data agrees with it: Oro
            // carries the only area damage in the fight and Murta is the only thing healing any
            // of them, so both come before Bly himself.
            //
            // Oro ahead of Murta. The opposite reading -- the healer always dies first -- is what
            // the rest of this list does and is arguable here too; the difference is that Murta
            // heals one target at a time while Oro is hitting the whole party at once, and a five
            // man taking area damage for the whole fight has less time than one whose target
            // keeps being topped up.
            NPC_ORO_EYEGOUGE,
            NPC_MURTA_GRIMGUT,
            // Sergeant Bly is deliberately not on this list. He is what is left when those two are
            // down, and an entry for him would only order him against the two things that are
            // supposed to be killed before him. Raven and Weegli are absent for the same reason:
            // nothing about either is worth preferring, and Weegli leaves the fight on his own to
            // go and blow the door.

            // Healing Wave every nine seconds.
            NPC_HYDROMANCER_VELRATHA,
            // Heals himself every fifteen seconds.
            NPC_WITCH_DOCTOR_ZUMRAH,
            // Mana Burn every fifteen seconds, and there are four of them in each of the first two
            // waves. A healer burned dry partway through fifty five mobs is the run, and it is the
            // one form of damage no amount of healing answers.
            NPC_SANDFURY_ACOLYTE,
        },


        /* creatures */
        {
            {
                NPC_GAHZRILLA,

                // Outside the Slam. It is an area knockback centred on him -- implicit targets 22
                // and 15, caster source and every enemy at it -- rather than something aimed at
                // the tank, so anybody who wanders into the band is thrown with the melee. The
                // caster chase would otherwise settle at whatever distance was merely safe from
                // other packs, and in an empty pool room that is as close as it likes.
                /* rangedStandoff */ 15.0f,
                /* breakSightSpellId */ 0,

                // The north-east bank of his pool, measured with `.harness ground` at two yard
                // spacing over x 1650..1682 by y 1174..1202.
                //
                // The pool is a channel running north-west to south-east, floor flat at -2.9 and
                // twelve to fourteen yards across, with banks at +9.4 -- a twelve yard rise over
                // two yards of ground, which is a wall rather than a slope. He is summoned by
                // event 2488 into the middle of it at (1664.65, 1187.67, -2.89).
                //
                // (1670, 1185) is five and a half yards from that, on the channel floor, with the
                // bank four to six yards behind it on the bearing directly away from him. So a
                // Slam throws the melee into the bank instead of across the room, which is the
                // whole of what a player means by fighting him with their back to the wall.
                //
                // Six yards of radius, which is enough to hold a tank and two melee without them
                // standing inside one another and small enough that the bank stays behind all of
                // them.
                /* anchor */ 1670.0f, 1185.0f, -2.9f, 6.0f,
                /* burnBelowPercent */ 0.0f,
                /* summonEntries */ {},
            },
            {
                NPC_ANTUSUL,
                // Twenty five yards, and this is the entry that should have been carrying the
                // healer positioning all along.
                //
                // Every Antu'sul attempt so far has the priest logging standfast from two to four
                // yards and dying there, and each time the answer reached for was a new rule in
                // the shared AI -- a melee floor, a backout, a huddle -- when the table already
                // had a field for exactly this and it was set to zero. Antu'sul runs at eight to
                // the group's seven, so a healer that lets him close can never open the gap again;
                // the only distance that helps is the one it never gives up.
                //
                // Twenty five rather than the ten yard floor because the floor is about surviving
                // a melee swing and this is about not being reachable in the first place, with
                // the Servant and two Minions also loose in the same room.
                /* rangedStandoff */ 25.0f,
                /* breakSightSpellId */ 0,
                /* anchor */ 0.0f, 0.0f, 0.0f, 0.0f,

                // Sixty, because that is where Flash Heal becomes available to him and the cost of
                // looking away changes sign. Above it he has no heal at all, so the Servant he
                // sends at seventy five percent is free to kill and the group should. Below it
                // every pause is undone: Flash Heal on a seventeen to twenty second repeat, then
                // Healing Wave of Antu'sul every twelve seconds under thirty percent, by which
                // point two more Servants have arrived at once. A group that stops for those two
                // can watch him climb back out of range of the burn it just spent.
                //
                // Read off his own script rather than a guide, which says only "kill adds first"
                // and is right for every boss that cannot heal.
                // Eighty, not sixty. The first Servant arrives at seventy five percent, so a gate at sixty
        // let the group turn for it, and a Servant is roughly a third of the boss's health bar:
        // twenty seconds spent killing one is two Healing Waves of Antu'sul, about forty eight
        // hundred health handed back, which is more than the add would ever have dealt. Above
        // eighty there is no Servant yet, so this reads as "never leave him for one".
        /* burnBelowPercent */ 80.0f,
                /* summonEntries */ { NPC_SERVANT_OF_ANTUSUL, NPC_SULLITHUZ_BROODLING },

                // Flash Heal at sixty percent, Healing Wave of Antu'sul at thirty and again at
                // twenty. Sixty is where the group needs its interrupts ready, so this is where
                // a bot holding one stops spending the tick on filler.
                /* healsBelowPercent */ 60.0f,
            },
            {
                NPC_WITCH_DOCTOR_ZUMRAH,

                // No standoff, and the number is worth writing down because this is the one fight
                // where it looks like there should be one.
                //
                // Shadow Bolt Volley is an area nuke centred on him -- implicit target 22, caster
                // source, the same shape as Gahz'rilla's Slam, which earned a fifteen yard band on
                // this very table. The difference is the radius. Gahz'rilla's reaches far enough to
                // throw the melee and no further; Zum'rah's is radius index ten, the thirty yard
                // band Prayer of Healing and the paladin auras share, so it covers everything that
                // can see him. A caster's own spells reach thirty, so there is no distance that is
                // both outside the volley and inside its own range: pushing the casters out only
                // stops them attacking. The volley is the healer's problem and the interrupt's, and
                // there is no positioning answer to it.
                /* rangedStandoff */ 0.0f,

                // And no break-sight spell either. The volley is the only cast here worth avoiding
                // and it is party wide, which the field explicitly cannot help with -- one bot
                // walking cannot take an area spell away from the party. His Shadow Bolt is single
                // target and would qualify on shape, but it repeats every three to five seconds and
                // the pit he stands in is open ground with no corner to step behind, so a bot told
                // to break sight for it would spend the fight walking instead of casting.
                /* breakSightSpellId */ 0,
                /* anchor */ 0.0f, 0.0f, 0.0f, 0.0f,

                // Zero, which switches the gate off: the group always turns for his adds. That is
                // the opposite of what Antu'sul is told twenty lines above, so the reason matters.
                //
                // Antu'sul's gate exists because the delay is unrecoverable there -- his adds are
                // level forty eight elites worth a third of his health bar, and his heals are
                // timed, so a long pause is handed straight back as healing. Neither holds here.
                // Zum'rah's own adds are level thirty five non-elites, so the pause is a couple of
                // swings rather than twenty seconds, and his heal is a single interruptible Healing
                // Wave the party is already told to hold a global for -- see healsBelowPercent
                // below. When the answer to a boss healing himself is the interrupt, refusing to
                // kill the adds buys nothing and leaves loose elites on the healer.
                /* burnBelowPercent */ 0.0f,

                // Everything in this fight that walks, and deliberately not the Ward.
                //
                // This list does two jobs and the second is the one that matters here: an entry on
                // it is barred from being posted at by a hunter or warlock pet. The Ward is a
                // stationary non-elite and is exactly what a pet should be sent to break alone, so
                // it stays off this list and stays top of focusFirst, which together are what put
                // the pet on it -- the same arrangement Antu'sul's Greater Healing Ward and
                // Earthgrab Totem already have. The skeletons and the grave elites go on it,
                // because a pet sent at a forty six elite Dead Hero by itself is a dead pet and a
                // Ward still standing.
                /* summonEntries */ { NPC_SKELETON_OF_ZUMRAH, NPC_ZULFARRAK_ZOMBIE,
                                      NPC_ZULFARRAK_DEAD_HERO },

                // A hundred, meaning from the pull, for the same reason Sezz'ziz below has it:
                // Healing Wave is on a fifteen to twenty three second repeat off his script rather
                // than gated on his health, so there is no stretch of this fight where a held
                // interrupt is being wasted.
                //
                // This is also the field that does most of the work for the volley. Zum'rah has two
                // interruptible casts, and a bot that has spent its global on filler has an answer
                // to neither; holding the tick free from the pull means whichever of the two he
                // starts, somebody can take it away. The interrupt scan already prefers the heal
                // over the nuke on its own, which is the right way round -- the heal undoes the
                // kill, the volley only costs health the healer can put back.
                /* healsBelowPercent */ 100.0f,
            },
            {
                NPC_SHADOWPRIEST_SEZZZIZ,
                /* rangedStandoff */ 0.0f,
                /* breakSightSpellId */ 0,
                /* anchor */ 0.0f, 0.0f, 0.0f, 0.0f,
                /* burnBelowPercent */ 0.0f,
                /* summonEntries */ {},

                // A hundred, which reads as "from the pull", and is the case the field was
                // written to allow for. Antu'sul heals at a point in his health bar and so has a
                // number worth watching for; Sezz'ziz heals on a fourteen second timer from the
                // moment he arrives, so there is no stretch of the fight where holding a global
                // for the interrupt is wasted. That is the whole of what the group is asked to do
                // about him while it kills Nekrum.
                /* healsBelowPercent */ 100.0f,
            },
        },

        /* holdLines */
        {
            // The landing at the top of the pyramid stairs, measured with `.harness ground` over
            // x 1870..1898 by y 1248..1292 rather than read off the spawn table.
            //
            // The landing is flat at z 41.5 to 42.1 and runs x 1874 to 1896 by y 1262 to 1278.
            // South of it the stairway drops away fast -- 40 at y 1260, 35.5 at 1256, 31.5 at
            // 1252, 27.4 at 1248 -- and the courtyard the adds are summoned into sits at 8.88
            // from y 1230 all the way back to 1190. Thirty three yards of descent in twenty of
            // ground.
            //
            // Twenty six, and the radius rather than the floor is what keeps the party off the
            // courtyard.
            //
            // Thirty nine and a half was the first answer -- above the highest reading below the
            // top step (39.30 at the outside corner of y 1256) and below the lowest on the
            // landing (40.36) -- and it deadlocked the event against the release cap. Trolls do
            // not reliably finish the climb: a measured run has every one of three hundred
            // refusals aimed at something between z 27 and z 39, stalled on the staircase a yard
            // or two under the line. The party will not come down to them, they do not come up,
            // and the cap counts them as released and alive, so nothing further is released
            // either. Fifteen minutes of a tank at full health shouting at itself.
            //
            // The floor is therefore set below where they stall rather than above it, and the
            // courtyard is refused by distance instead: at y 1248 the stairway is 22 yards out in
            // plan and inside the zone, while the nearest ground the unreleased trolls stand on,
            // y 1230, is 40 -- well outside a radius of 25. So the party can step down the top of
            // the stairs to finish something that stopped there, and still cannot reach the forty
            // that are waiting.
            //
            // Sixty yards of recovery, which is the other half of the rule and the half the event
            // punishes. Sezz'ziz arrives in wave three carrying Psychic Scream, and a fear at the
            // top of these stairs throws bots down them -- at which point they are outside the
            // zone, the refusal to leave it stops applying to them by construction, and they
            // finish the event at the bottom among the trolls that have not been released. Sixty
            // reaches the courtyard floor from the middle of the landing, so a bot thrown the
            // whole length of the stairway still walks back up; a bot the leader has deliberately
            // walked further than that is left alone, which is what keeps this from dragging the
            // group back up the pyramid for the Bly fight at the bottom of it.
            { 1885.0f, 1270.0f, 42.0f, 25.0f, 26.0f, 60.0f },
        },

        // The player asked for these specifically, and the measurement agrees with the ask: the
        // Broodlings are level thirty nine against a level forty two group, they deal almost
        // nothing, and every second the tank spends on one is a second Antu'sul spends building a
        // threat lead on the healer that the tank never gets back.
        /* ignoreEntries */ { NPC_SULLITHUZ_BROODLING },
    },

    {
        MAP_MARAUDON,
        "Maraudon",

        // Two fears on two of the last three bosses, and one of them is close to continuous.
        //
        // Princess Theradras carries Repulsive Gaze, an eight yard fear every thirty five to
        // forty five seconds, which only reaches the melee -- the standoff below keeps everybody
        // else out of it. On its own that would not clear the bar Shadowfang set, and the ground
        // it lands on is what changes the answer: her cavern is the lip of Zaetar's, and a feared
        // melee bot runs toward the drop into Rotgrip's water with the Thessala Hydras in it.
        //
        // Tinkerer Gizlock is the one that settles it. On this server he is patch nine or later,
        // which is spell list 136011 and not 136010, and that list opens with Flash Bomb (29419):
        // a five yard fear thrown at a random player within twenty yards, ten seconds long, on a
        // seven to eight second repeat with CF_AURA_NOT_PRESENT -- meaning he re-throws it the
        // moment it falls off. That is a rolling fear on the whole party for the length of the
        // fight, and Tremor Totem pulsing every three seconds is the only answer a group at this
        // level has to it.
        /* wantsTremorTotem */ true,

        // Celebras the Redeemed walks his escort after the boss is dead and fights nothing on the
        // way. There is no escort to keep alive in this instance.
        /* escortNpcEntries */ {},
        /* escortGuardRadius */ 0.0f,

        // Written in kill order.
        /* focusFirst */
        {
            // Noxxion's Spawn, and this is the whole of that fight rather than a preference.
            //
            // Every forty seconds Noxxion interrupts himself, sets faction 35, flags himself
            // unselectable, swaps to an invisible model and spawns five of these; fifteen seconds
            // later he comes back. So for fifteen seconds out of every forty there is nothing
            // else in the room the party can legally attack, and a group that has not been told
            // to kill the spawns stands still through all of it.
            //
            // They are cheap to remove -- level forty six, non elite, health multiplier 0.40
            // against a boss at 7.00 -- so the ordering costs nothing, which is why they come
            // first outright rather than under a burn gate the way the other two summons below
            // do.
            NPC_NOXXIONS_SPAWN,

            // Barbed Lasher, ahead of everything else standing in a Foulspore Cavern pack.
            //
            // Thorn Volley is a thirty yard area nuke centred on the Lasher -- a hundred and
            // fifty nature damage and a two second stun on everything that can see it -- on a six
            // to eleven second repeat, and it is instant, so no interrupt exists for it. A pack
            // with a Lasher in it has the whole party stunned for roughly a fifth of the fight
            // and there is no position that helps: thirty yards is further than a caster's own
            // range. The only answer is to take the Lasher out of the pack first, and there are
            // seventeen of them on the way to Noxxion.
            NPC_BARBED_LASHER,

            // Constrictor Vine, behind the Lasher and ahead of the rest of the pack. Entangling
            // Roots at a random target on the threat list, fifteen seconds, every nine to
            // seventeen -- which on a healer is the pull. It is a cast rather than an instant, so
            // the interrupt scan reaches it and already rates a root top priority; this only
            // decides who dies next once the Lasher is down.
            NPC_CONSTRICTOR_VINE,

            // Lord Vyletongue ahead of his two Putridus Shadowstalker guards, which is what every
            // guide says and what his own book agrees with. He is the only one of the three that
            // can leave: Blink (21655) is a twenty yard leap on a twenty to thirty second timer,
            // and once he is at range Multi-Shot and Shoot come off a five yard minimum that
            // melee standing on him would otherwise deny. Kill the one that runs, then the two
            // that cannot.
            //
            // The guards are deliberately absent rather than placed last. Nothing needs to prefer
            // one Shadowstalker over the other, and an entry for them would only order them
            // against the boss they are supposed to die after.
            NPC_LORD_VYLETONGUE,

            // Deliberately absent from this list, and both for the same reason: they are
            // summons under a burn gate below, which is the opposite instruction. Theradrim
            // Shardling and Corrupt Force of Nature are things the party is told to walk past,
            // not things it is told to prefer.
        },

        /* creatures */
        {
            {
                NPC_NOXXION,

                // No standoff, and the number is worth writing down because the fight looks like
                // it should have one. Toxic Volley is radius index 11 -- forty five yards, the
                // widest band in the game short of a raid-wide -- so it covers the pool, the
                // bank and everything a caster could retreat to. Uppercut is a ten yard
                // knockback but it is aimed at his current victim, which is the tank, so pushing
                // the casters out buys nobody anything.
                /* rangedStandoff */ 0.0f,
                /* breakSightSpellId */ 0,
                /* anchor */ 0.0f, 0.0f, 0.0f, 0.0f,

                // Zero, which switches the gate off: the party always turns for the spawns. It
                // has to, because for the fifteen seconds they are up he is not a legal target
                // at all -- see the note on focusFirst above. This is the clearest case in the
                // table for the gate being off and it is here to say so out loud, since the two
                // entries below it are both the other way round.
                /* burnBelowPercent */ 0.0f,
                /* summonEntries */ { NPC_NOXXIONS_SPAWN },
                /* healsBelowPercent */ 0.0f,
            },
            {
                NPC_CELEBRAS_THE_CURSED,

                // Nothing a distance answers. Wrath reaches forty yards at a random attacker and
                // Entangling Roots thirty at his victim, and both are casts the interrupt scan
                // already sees -- the root scores as crowd control, which is top priority, and
                // the group holds nothing back for it because the root lands on the tank, who is
                // standing next to him anyway.
                /* rangedStandoff */ 0.0f,
                /* breakSightSpellId */ 0,
                /* anchor */ 0.0f, 0.0f, 0.0f, 0.0f,

                // A hundred, which reads as "never leave him for one", and it is the gate this
                // fight turns on.
                //
                // Corrupt Forces of Nature is instant, summons two Corrupt Force of Nature
                // within five yards, and repeats every twenty seconds for as long as he is
                // alive. There is no point at which killing them finishes: a party that turns
                // for each pair is doing work he replaces faster than it can clear it and never
                // gets back to him, which is the exact shape of a fight that stalls at eighty
                // percent with nobody dying. The summons are level forty four non-elites against
                // a party in the high forties, so ignoring them costs very little damage taken,
                // and they expire on their own after sixty seconds.
                /* burnBelowPercent */ 100.0f,
                /* summonEntries */ { NPC_CORRUPT_FORCE_OF_NATURE },

                // No heal in his book, so nothing to reserve a global cooldown against. The
                // interrupts he is worth are spent opportunistically on whichever of Wrath and
                // Roots is in progress, which is what InterruptHostileCasters already does.
                /* healsBelowPercent */ 0.0f,
            },
            {
                NPC_LANDSLIDE,

                // Outside Trample, which is a ten yard area hit centred on him every eight
                // seconds from the pull.
                //
                // Knock Away is the other half of his book and no standoff answers it: it is ten
                // yard range, single target, aimed at his victim, so it only ever throws the
                // tank. What a player does about that is put the tank's back to a wall, and that
                // is a fact about his alcove rather than about him -- see the note below on why
                // there is no anchor here yet.
                /* rangedStandoff */ MARA_TEN_YARD_AOE_STANDOFF,
                /* breakSightSpellId */ 0,

                // No fight anchor, and it is left out rather than guessed.
                //
                // His alcove wants the Gahz'rilla treatment: a spot on the floor with the rock
                // wall four to six yards behind it on the bearing away from him, so Knock Away
                // throws the tank into the wall instead of across the room. Gahz'rilla's was
                // measured with `.harness ground` at two yard spacing over his whole pool before
                // a single coordinate was written down, and the same has to happen here -- he
                // stands at (356.7, -185.5, -59.8) and nothing in this file knows what is behind
                // that. A coordinate invented from a map screenshot is worse than no anchor,
                // because the melee will walk to it every time they are thrown.
                /* anchor */ 0.0f, 0.0f, 0.0f, 0.0f,

                // A hundred: never leave him for a Shardling.
                //
                // Below fifty percent he channels Summon Shardlings for eight seconds, which
                // triggers 21809 every two seconds and puts four Theradrim Shardlings on the
                // floor, and he does it again every sixty. They are level forty six non-elites
                // whose only ability is Strike -- and they despawn the moment he dies. So every
                // second spent on one is a second spent on something that was going to remove
                // itself, against a boss with a health multiplier of seven who is making four
                // more of them a minute.
                /* burnBelowPercent */ 100.0f,
                /* summonEntries */ { NPC_THERADRIM_SHARDLING },
                /* healsBelowPercent */ 0.0f,
            },
            {
                NPC_PRINCESS_THERADRAS,

                // Twenty five, outside Dust Field. See MARA_THERADRAS_STANDOFF for the
                // arithmetic and for why the number has to be written down rather than left to
                // the caster ladder.
                //
                // This is also the entry where the guide and the data disagree and the data
                // wins in the group's favour. Boulder -- her third ability, a two second cast at
                // a random player for three hundred and ninety three to five hundred and six,
                // plus an interrupt and a two second knockdown -- has a five yard *minimum*
                // range, so a party stacked in melee would deny it outright. It is still the
                // wrong trade: Boulder is one target every ten to thirty seconds, while Dust
                // Field is the whole party, eight times, every ten to thirty. Stand out of the
                // field and eat the Boulder.
                /* rangedStandoff */ MARA_THERADRAS_STANDOFF,

                // Nothing to break sight of. Boulder is the only cast in her book long enough to
                // dodge and her cavern is open floor with nothing to step behind; the other
                // three are instant.
                /* breakSightSpellId */ 0,
                /* anchor */ 0.0f, 0.0f, 0.0f, 0.0f,

                // Zaetar's Spirit is summoned by her death rather than during the fight, so
                // there is no summon here to gate.
                /* burnBelowPercent */ 0.0f,
                /* summonEntries */ {},
                /* healsBelowPercent */ 0.0f,
            },
            {
                NPC_TINKERER_GIZLOCK,

                // Twelve, and this is the entry that contradicts the published strategy on
                // purpose.
                //
                // Every guide to him says to stack the whole group in melee so he cannot use his
                // ranged abilities, and for a player group that is right. It rests on something
                // bots cannot do: it assumes the tank has turned him away from everyone else,
                // because Goblin Dragon Gun fires 21910 once a second for eight seconds and
                // 21910 is a ten yard *cone* for a hundred and fifty seven to a hundred and
                // ninety two a tick. A bot chooses its standoff bearing from wherever it already
                // happens to be, so a caster walked into melee is inside that cone about as
                // often as not, and eight ticks of it is more than a level fifty caster's entire
                // health pool.
                //
                // What stacking actually buys is narrower than the advice suggests. Of his four
                // abilities only Bomb is denied by it -- a two second cast at a random hostile
                // with a five yard minimum range, dealing weapon damage in a five yard splash.
                // Shoot has the same minimum but is aimed at his current victim, so the tank
                // being in melee already denies it; and Flash Bomb reaches twenty yards with no
                // minimum at all, so nothing denies it. Trading eight ticks of cone for one
                // modest bomb is a bad trade, and twelve yards is outside the cone.
                /* rangedStandoff */ MARA_TEN_YARD_AOE_STANDOFF,
                /* breakSightSpellId */ 0,
                /* anchor */ 0.0f, 0.0f, 0.0f, 0.0f,
                /* burnBelowPercent */ 0.0f,
                /* summonEntries */ {},
                /* healsBelueprint */ 0.0f,
            },

            // The trash that wants the same twelve yards, for the same reason: a ten yard area
            // effect on a repeat, on something the party will fight a dozen times on the way
            // through Earth Song Falls.
            {
                // Sonic Burst: ten yards, ten seconds of silence, every ten to fourteen. They
                // come in linked groups that cannot be pulled singly, so a silenced healer here
                // is a silenced healer with three of them on the tank.
                NPC_SUBTERRANEAN_DIEMETRADON,
                MARA_TEN_YARD_AOE_STANDOFF, 0, 0.0f, 0.0f, 0.0f, 0.0f,
            },
            {
                // Aqua Jet: ten yards, damage and a knockback, every twelve to eighteen. The
                // knockback is the part that matters -- they wander loose around Earth Song
                // Falls, and being thrown here is being thrown into whatever else is wandering.
                NPC_THESSALA_HYDRA,
                MARA_TEN_YARD_AOE_STANDOFF, 0, 0.0f, 0.0f, 0.0f, 0.0f,
            },
            {
                // Trample, the same ten yard hit Landslide has, every eight to thirteen seconds.
                // Sixteen of them stand between the group and Princess Theradras, in ones and
                // then in pairs.
                NPC_PRIMORDIAL_BEHEMOTH,
                MARA_TEN_YARD_AOE_STANDOFF, 0, 0.0f, 0.0f, 0.0f, 0.0f,
            },
        },

        // No gauntlet in this instance and so no ground to hold. Every fight in it is fought
        // where the group finds it.
        /* holdLines */ {},

        // The turtles, which are the Sul'lithuz Broodlings of this instance.
        //
        // Stolid Snapjaws are faction 7 and stand around the approach to Princess Theradras
        // minding their own business; the guide's warning about them is that a stray area effect
        // turns twenty six neutral level forty six mobs into a second pull. They are not
        // something the party has to fight and there is no reason for a tank to peel one or for
        // a damage dealer to prefer one, so nothing here engages them. A bot that one of them
        // actually attacks still defends itself.
        /* ignoreEntries */ { NPC_STOLID_SNAPJAW },

        // Noxious Cloud, from Noxious Slime's death and from Creeping Sludge on a timer. See the
        // field's own comment in DungeonTactics.h for why this is the instance that needed it.
        /* groundHazardSpellIds */ { SPELL_NOXIOUS_CLOUD },
    },

    {
        MAP_SUNKEN_TEMPLE,
        "Sunken Temple",

        // Three sources, each confirmed by mechanic in spell_template rather than by name, and
        // between them most of the instance.
        //
        // Atal'ai Deathwalker casts Fear (12096, mechanic 5) every fourteen to twenty seconds and
        // there are eighteen of them, mostly on the way to and around Jammal'an -- whose zone pull
        // brings every one still standing. Nightmare Wyrmkin casts Sleep (12098, mechanic 10) every
        // twenty three to twenty seven seconds on the dragonkin floor. Hukku's Succubus casts
        // Seduction (6358, mechanic 1) and Hukku summons a fresh one every fifteen to eighteen.
        //
        // Not on the list, so nobody counts on the totem for them: Hex of Jammal'an ends in 12483,
        // a charm with no mechanic and no dispel type, and the Avatar's Cause Insanity (12888) is a
        // charm with no mechanic either. Tremor removes neither. Cause Insanity is a magic dispel,
        // which the existing dispel path already handles for a charmed party member.
        /* wantsTremorTotem */ true,

        // The Shade of Hakkar is what the Avatar event protects, but it is faction 35 and nothing
        // attacks it -- the Suppressors channel at it rather than fight it -- so the escort defence,
        // which keys off a creature's victim and attacker list, would never fire. The answer to the
        // event is the kill order below, not this field.
        /* escortNpcEntries */ {},
        /* escortGuardRadius */ 0.0f,

        // Written in kill order.
        /* focusFirst */
        {
            // The one mob in the instance whose survival loses something other than health.
            //
            // The Shade of Hakkar summons one every sixty to a hundred and ten seconds at one of the
            // two doors; it walks to its point and casts Suppression (12623) on the Shade, and three
            // of those fail the event. It is a level fifty elite with health multiplier four, so it
            // is not quick, and it arrives while the room is already full of Hakkari Minions --
            // which is exactly when the group's own target selection would pick on health and guid.
            NPC_NIGHTMARE_SUPPRESSOR,

            // Stationary summons, ahead of everything that walks. The same shape and the same reason
            // as Zul'Farrak's Ward of Zum'rah and Greater Healing Ward: each one out-produces the
            // group for as long as it stands, each one has a health multiplier of 0.01, and none of
            // them ever appears in an attacker list, so without an entry nothing turns for them.
            //
            // Mijan's Healing Ward V summons the same 8179 Greater Healing Ward Antu'sul uses, three
            // second pulse, on a fifteen to twenty second repeat.
            NPC_GREATER_HEALING_WARD,
            // Zolo's Atal'ai Totem fires 12504 every five seconds, which raises an Atal'ai Skeleton.
            // He recasts it every ten to twelve, so the totem is the source and the skeletons are
            // the symptom.
            NPC_ATALAI_TOTEM,
            // Jammal'an's, every eight to fifteen seconds. Earthgrab roots everything within ten
            // yards -- see the Zul'Farrak entry for why a rooted melee bot is worse than a slow one.
            NPC_EARTHGRAB_TOTEM,

            // The healers, in order of how often they heal.
            //
            // High Priest first and not close: Heal (12039, three second cast) on a five to eight
            // second repeat at whichever friend is most hurt, Renew on top, a skeleton every minute,
            // and Shadow Shield at thirty percent. There are two, and Jammal'an's zone pull brings
            // both of them if they are still standing.
            NPC_ATALAI_HIGH_PRIEST,
            // Heal every ten to twenty seconds and Shadow Shield on the minute.
            NPC_ATALAI_PRIEST,
            // Healing Wave every twenty five to thirty five seconds and Hex, and twenty eight of
            // them -- they are in more packs than any other caster here, which is why they are on
            // the list despite healing least often.
            NPC_ATALAI_WITCH_DOCTOR,

            // Jammal'an ahead of Ogom the Wretched, whom he is fought beside. Jammal'an heals
            // friends with a thousand health missing every three to ten seconds and himself below
            // eighty percent, and he is the source of the hex, the totem and the Flamestrike. Ogom
            // has none of that -- Shadow Bolt, Shadow Word: Pain, Curse of Weakness -- and a group
            // that starts on Ogom watches Jammal'an heal him. Ogom is left off the list so that he
            // is simply what remains.
            NPC_JAMMALAN_THE_PROPHET,

            // The Avatar event's other summon, behind the Suppressor and nothing else in it. The
            // Bloodkeeper carries the Hakkari Blood that puts out the Eternal Flames, so the event
            // cannot progress until one dies, but unlike the Suppressor it is not on a clock.
            NPC_HAKKARI_BLOODKEEPER,

            // The skeletons themselves, from Zolo's totem and from the High Priests. Level forty six
            // non-elites against a group in the fifties, so a couple of swings each, and they land
            // on whoever is nearest. Behind everything that makes them.
            NPC_ATALAI_SKELETON,

            // Deliberately absent: Hukku's three pets. They are summons under a burn gate below,
            // which is the opposite instruction.
        },

        /* creatures */
        {
            {
                NPC_ATALALARION,
                // Twenty five, outside Ground Tremor. See ST_ATALALARION_STANDOFF.
                //
                // Sweeping Slam, his other cast, is a five yard frontal cone with a knockback, which
                // only ever reaches the tank. No anchor for it: his room is unmeasured, and the
                // Landslide note in the Maraudon entry is why a guessed one is worse than none.
                /* rangedStandoff */ ST_ATALALARION_STANDOFF,
                /* breakSightSpellId */ 0,
                /* anchor */ 0.0f, 0.0f, 0.0f, 0.0f,
                /* burnBelowPercent */ 0.0f,
                /* summonEntries */ {},
                /* healsBelowPercent */ 0.0f,
            },
            {
                NPC_JAMMALAN_THE_PROPHET,

                // No standoff. Flamestrike is a three second cast at a random player and Hex of
                // Jammal'an a single target, so there is no distance that answers either.
                /* rangedStandoff */ 0.0f,
                /* breakSightSpellId */ 0,
                /* anchor */ 0.0f, 0.0f, 0.0f, 0.0f,
                /* burnBelowPercent */ 0.0f,
                /* summonEntries */ {},

                // A hundred, meaning from the pull. His friendly heal is gated on Ogom's health
                // rather than his own -- creature_ai_events 571005, any friend a thousand health
                // down, every three to ten seconds -- so there is no point in his own bar below which
                // the interrupt becomes worth holding. Healing Wave (12492) is a three second cast.
                /* healsBelowPercent */ 100.0f,
            },
            {
                NPC_MIJAN,
                // The healer of the six Protectors. Renew is a two second cast in this database and
                // Healing Wave three, on ten to twenty second repeats between them, from the pull.
                /* rangedStandoff */ 0.0f,
                /* breakSightSpellId */ 0,
                /* anchor */ 0.0f, 0.0f, 0.0f, 0.0f,
                /* burnBelowPercent */ 0.0f,
                /* summonEntries */ {},
                /* healsBelowPercent */ 100.0f,
            },
            {
                NPC_HUKKU,

                // Shadow Bolt Volley is radius index 10, thirty yards, so as with Zum'rah there is
                // no distance that is outside it and inside a caster's own range.
                /* rangedStandoff */ 0.0f,
                /* breakSightSpellId */ 0,
                /* anchor */ 0.0f, 0.0f, 0.0f, 0.0f,

                // A hundred: never leave him for a pet. This is the Celebras shape rather than the
                // Antu'sul one.
                //
                // Hukku's Guardians (12790) summons a Voidwalker, a Succubus and an Imp at once, eight
                // to ten seconds after the pull and every fifteen to eighteen after that. Being an
                // NPC caster, nothing unsummons the previous three -- EffectSummonGuardian only does
                // that for players -- so the count only goes up, and a group that turns for each set
                // is clearing three non-elites every fifteen seconds while he makes three more. The
                // number of pets the group ends up fighting is set by how long Hukku lives, so the
                // shortest fight is the one where he dies first.
                //
                // They do not vanish when he does -- a guardian whose owner is dead only despawns
                // once it is out of combat -- so the pets are still the next fight. They are just a
                // finite one.
                /* burnBelowPercent */ 100.0f,
                /* summonEntries */ { NPC_HUKKUS_VOIDWALKER, NPC_HUKKUS_SUCCUBUS, NPC_HUKKUS_IMP },
                /* healsBelowPercent */ 0.0f,
            },
            {
                NPC_ATALAI_HIGH_PRIEST,
                /* rangedStandoff */ 0.0f,
                /* breakSightSpellId */ 0,
                /* anchor */ 0.0f, 0.0f, 0.0f, 0.0f,
                /* burnBelowPercent */ 0.0f,
                /* summonEntries */ {},
                // Heal on a five to eight second repeat with no health gate: from the pull.
                /* healsBelowPercent */ 100.0f,
            },
            {
                NPC_ATALAI_PRIEST,
                /* rangedStandoff */ 0.0f,
                /* breakSightSpellId */ 0,
                /* anchor */ 0.0f, 0.0f, 0.0f, 0.0f,
                /* burnBelowPercent */ 0.0f,
                /* summonEntries */ {},
                /* healsBelowPercent */ 100.0f,
            },
            {
                NPC_ATALAI_WITCH_DOCTOR,
                /* rangedStandoff */ 0.0f,
                /* breakSightSpellId */ 0,
                /* anchor */ 0.0f, 0.0f, 0.0f, 0.0f,
                /* burnBelowPercent */ 0.0f,
                /* summonEntries */ {},
                /* healsBelowPercent */ 100.0f,
            },

            // The four green dragonkin. Morphaz and Hazzas stand guard by Eranikus; Weaver and
            // Dreamscythe are hidden until Jammal'an dies and then patrol in. All four share one
            // book: Acid Breath (12884), a ten yard frontal cone with an armor-reducing DoT, and
            // Wing Flap (12882), a ten yard cone with a knockback. Cones are the tank's problem only
            // if the tank has turned the dragon away from everyone else, and the Gizlock note in
            // the Maraudon entry is why that cannot be assumed of a bot.
            { NPC_MORPHAZ,    ST_TEN_YARD_AOE_STANDOFF, 0, 0.0f, 0.0f, 0.0f, 0.0f },
            { NPC_HAZZAS,     ST_TEN_YARD_AOE_STANDOFF, 0, 0.0f, 0.0f, 0.0f, 0.0f },
            { NPC_WEAVER,     ST_TEN_YARD_AOE_STANDOFF, 0, 0.0f, 0.0f, 0.0f, 0.0f },
            { NPC_DREAMSCYTHE, ST_TEN_YARD_AOE_STANDOFF, 0, 0.0f, 0.0f, 0.0f, 0.0f },

            // Trash with a ten yard area effect on a repeat.
            {
                // Trample, every ten to twenty four seconds. Seventeen of them in the flooded
                // central pit, which is where a group crossing between the upper ring and the lower
                // floor spends its time.
                NPC_DEEP_LURKER,
                ST_TEN_YARD_AOE_STANDOFF, 0, 0.0f, 0.0f, 0.0f, 0.0f,
            },
            {
                // Frost Nova, a ten yard root every sixteen to twenty nine seconds. Its Frostbolt
                // Volley is twenty yards and nothing short of leaving range avoids it; the nova is
                // the part a standoff buys, and a rooted healer cannot walk out of anything else.
                NPC_HAKKARI_FROSTWING,
                ST_TEN_YARD_AOE_STANDOFF, 0, 0.0f, 0.0f, 0.0f, 0.0f,
            },
        },

        // No gauntlet. The Avatar event is fought around the altar with adds arriving from both
        // doors, which is the Razorfen Downs shape -- a room fought across rather than a choke held.
        /* holdLines */ {},

        // Nothing to ignore. The non-elite Atal'ai Slaves and Slime Maggots are hostile and fight
        // back, unlike Maraudon's neutral turtles.
        //
        // The Atal'ai Deathwalker's Spirit was considered and left off. It is an elite summoned by
        // every Deathwalker's death that zone-aggroes and despawns after fifteen seconds, so damage
        // on it is wasted -- but an ignored creature is also one the tank will not peel, and a level
        // fifty elite loose on the healer for fifteen seconds is worse than the wasted damage.
        /* ignoreEntries */ {},

        // None. Jammal'an's Flamestrike is the only persistent area aura in the instance and its
        // ground effect is twenty four fire damage every two seconds for eight -- under a hundred
        // in all, against Noxious Cloud's three thousand. Walking out costs more than standing in it.
        /* groundHazardSpellIds */ {},

        // The Suppressor, which has to die before it reaches the Shade rather than merely die.
        // It is summoned at one of the two doors, forty five yards from the altar, and its cast
        // is instant on arrival, so the whole window is the walk.
        /* interceptEntries */ { NPC_NIGHTMARE_SUPPRESSOR },
    },

    {
        MAP_MOLTEN_CORE,
        "Molten Core",

        // Magmadar's Panic, and nothing else in the instance comes close to justifying it.
        //
        // Panic (19408) is an area fear -- SPELL_AURA_MOD_FEAR, confirmed off spell_template
        // rather than off its name -- on a thirty second repeat, and a feared raid in Magmadar's
        // room runs into the packs on either side of it. That is the whole case, and it is worth
        // the earth totem slot for the run even though only one fight in ten spends it.
        //
        // He is also the reason this was first written the other way round. Magmadar has no
        // script at all: he is EventAI driven from spell list 119820, so a search of
        // src/scripts/**/molten_core for a fear finds nothing and the instance looks fear-free.
        // Lucifron's Dominate Mind (20604, a charm) is cast by his Flamewaker Protectors (12119)
        // from their own spell list, not by anything in the scripts, which is why an earlier
        // reading of this comment said nothing casts it. Tremor does not break a charm;
        // FreeDominatedMember does, with Dispel Magic or Purge.
        /* wantsTremorTotem */ true,

        /* escortNpcEntries */ {},
        /* escortGuardRadius */ 0.0f,

        // The Flamewaker Priest is this instance's Druid of the Fang: a healer standing in a pack
        // of things that are not healers, and the one mob in it that undoes the group's work on
        // whatever is beside it. Read off its spell list, 116620, rather than off the boss it
        // belongs to -- boss_sulfuron_harbinger.cpp says "Adds NYI" and does not drive them at all.
        // Then the adds of the boss fights, ahead of their boss: Gehennas's two Flamewakers, and
        // Garr's eight Firesworn. The group focus holds one until it dies, so they go one at a
        // time -- for Garr that is the point, since each explodes on death (Eruption, 15 yards)
        // and a stack of them dying together is the wipe.
        //
        // Majordomo's eight adds last, Healers before Elites: the Healers' Shadow Shock is the
        // raid-wide damage (twenty yards around each, every ~18 s), and the Elites, immune to
        // stun, polymorph and interrupt, are the ones worth leaving on the tanks.
        /* focusFirst */ { NPC_FLAMEWAKER_PRIEST, NPC_FIREWALKER, NPC_FLAMEWAKER, NPC_FIRESWORN,
                           NPC_FLAMEWAKER_HEALER, NPC_FLAMEWAKER_ELITE },


        /* creatures */
        {
            {
                NPC_FLAMEWAKER_PRIEST,
                // No standoff and no sight break. Dark Mending is the cast worth stopping and it
                // is stopped by interrupting it, not by standing somewhere else.
                /* rangedStandoff */ 0.0f,
                /* breakSightSpellId */ 0,
                /* anchor */ 0.0f, 0.0f, 0.0f, 0.0f,
                /* burnBelowPercent */ 0.0f,
                /* summonEntries */ {},
                // A hundred, because it heals from the pull rather than from a threshold. Dark
                // Mending is the first slot of its list on a flat five second repeat with no
                // health gate anywhere in it, so there is no point below which the interrupt
                // reserve should switch on: it is worth holding a global from the opening cast.
                /* healsBelowPercent */ 100.0f,
            },

            // Fire Resistance for the fights that are fire from end to end, read off school 2 in
            // spell_template for each one's damage: Ragnaros's Wrath, Magma Blast and Lava
            // Shield; Geddon's Living Bomb and Ignite Mana; Garr's Immolate and his Firesworn's
            // Eruption; Golemagg's Pyroblast; Sulfuron's Flame Spear; Gehennas's Rain of Fire;
            // and Magmadar's Lava Bomb, beside the Panic that already has Tremor on the earth
            // slot. Lucifron (shadow) and Shazzrah (arcane) are left off.
            TotemTactic(NPC_RAGNAROS, DT_TOTEM_FIRE_RESISTANCE),
            // The Ancient Core Hound's Lava Breath (19272) is a fire cone of radius index 21, 35
            // yards, on whoever stands in front of it. Named so the tank turns it away from the
            // raid and everybody else keeps off its front half.
            ConeTactic(NPC_ANCIENT_CORE_HOUND, 35.0f),
            // The elite trash, from the pull of 2026-12-23 that killed seventeen: a Flameguard, a
            // Firewalker and two Lava Elementals, with Grav holding three of them facing the raid.
            // Ranges from spell_template radius indices (13 ten yards, 17 thirteen, 9 twenty);
            // standoffs net of bounding radii, a couple of yards past the pulse.
            //
            // Flameguard (spell list 116670): Cone of Fire (19630), 1,400-1,600 in a twenty yard
            // cone at its victim, every 13-16 s -- twenty players and Grav in one cast -- and Fire
            // Shield (19626), 250 every two seconds to everyone within ten, which hit eighteen to
            // twenty people for the whole fight. Melt Armor (19631) strips 1,000 armour within
            // thirty and is nobody's to avoid.
            McTrashTactic(NPC_FLAMEGUARD, 20.0f, 12.0f, DT_TOTEM_FIRE_RESISTANCE),
            // Lava Elemental (120760): Pyroclast Barrage (19641), a twenty yard cone that stuns and
            // burns, every 9-14 s; twenty four hit at once when the banished one came back.
            McTrashTactic(NPC_LAVA_ELEMENTAL, 20.0f, 0.0f, DT_TOTEM_FIRE_RESISTANCE),
            // Firewalker (mob_firewalker): Fire Blossom (19637), six hits of 2,775-3,225 fire on
            // random players in forty yards every 11-19 s, and Incite Flames (19635), minus 51 fire
            // resistance within thirty. Nothing to stand out of; it dies first (focusFirst) and the
            // totem soaks what it can.
            TotemTactic(NPC_FIREWALKER, DT_TOTEM_FIRE_RESISTANCE),
            // Molten Giant: Smash (18944), 810 within ten yards every 5-10 s. Molten Destroyer:
            // Massive Tremor (19129), 900 within thirteen and an interrupt. Melee eats them; the
            // casters and healers do not have to.
            McTrashTactic(NPC_MOLTEN_GIANT, 0.0f, 13.0f, 0),
            McTrashTactic(NPC_MOLTEN_DESTROYER, 0.0f, 16.0f, 0),
            // Flame Imp (spell list 116690): Fire Nova (20602), radius index 13, ten yards, about
            // 490 fire to everyone in it, every 7-18 s per imp. Nothing kept the casters out, so
            // the whole raid fought from six or seven yards: the seventeen imp pack on 2026-12-24
            // hit 44 players with every nova, 11-13 a cast and up to 30, and wiped the raid twice.
            // Ten imps (the 12-19 and 12-23 pulls) was survivable at that; seventeen is not. Melee
            // eats it; Blizzard reaches thirty, so the mages lose nothing standing back.
            McTrashTactic(NPC_FLAME_IMP, 0.0f, MARA_TEN_YARD_AOE_STANDOFF, DT_TOTEM_FIRE_RESISTANCE),
            // Cleave (19642, 20605), a melee cleave in front: the cone keeps the melee at the back.
            McTrashTactic(NPC_LAVA_REAVER, 8.0f, 0.0f, 0),
            McTrashTactic(NPC_FLAMEWAKER_PROTECTOR, 8.0f, 0.0f, 0),
            // Firelord: Soul Burn (19393) on its target, and Lava Spawns. Fire, nothing to avoid.
            TotemTactic(NPC_FIRELORD, DT_TOTEM_FIRE_RESISTANCE),
            // Area damage would chip the next Firesworn while the focus kills this one, and two
            // finishing together is two Eruptions on the same melee.
            //
            // And the ranged and the healers stand outside its Eruption: fifteen yards from its
            // centre, plus margin and its bounding radius. The step out at ten percent cannot do
            // it, because the raid takes a Firesworn from forty percent to dead in two seconds.
            // On the attempt of 2026-12-24 one died among the casters and hit twenty eight for
            // 54,600, a third of all healing needed in the first hundred seconds, and every
            // healer was dry by the hundredth. Banished ones are exempt (GetTacticalStandoff).
            FireswornTactic(),
            GeddonTactic(),
            ShazzrahTactic(),
            MajordomoAddTactic(NPC_FLAMEWAKER_HEALER, 21.0f),
            MajordomoAddTactic(NPC_FLAMEWAKER_ELITE, MARA_TEN_YARD_AOE_STANDOFF),
            // For the parties in his melee only. The fire is the Firesworn's Eruption and Immolate,
            // and on the kill of 2026-12-24 five ticks of it reached all eleven healers together,
            // while Fire Resistance had Mana Spring's slot in their parties and every one of them
            // was out of mana from 130 seconds of 230.
            TotemTactic(NPC_GARR, DT_TOTEM_FIRE_RESISTANCE, false, DT_TOTEM_FIRE_RESISTANCE),
            TotemTactic(NPC_GOLEMAGG, DT_TOTEM_FIRE_RESISTANCE),
            SulfuronTactic(),
            TotemTactic(NPC_GEHENNAS, DT_TOTEM_FIRE_RESISTANCE),
            TotemTactic(NPC_MAGMADAR, DT_TOTEM_FIRE_RESISTANCE, true),
        },

        // None, and this is the field it was tempting to use.
        //
        // Golemagg's Core Ragers leash him: boss_golemagg.cpp checks every three seconds whether
        // a Rager has been taken more than a hundred yards from him and sends him to evade if one
        // has, which resets the encounter. A hold line centred on his spawn at (793.2 -998.3
        // -206.8) would bound that, and it is not written here because a hold line is a measured
        // patch of floor and this one has not been measured -- an unmeasured radius in a room
        // this size pens bots against a wall or off a ledge, which costs more than it saves. The
        // ignore list below removes the only way a bot was going to move a Rager in the first
        // place, so the leash is covered until the room is walked.
        /* holdLines */ {},

        // Core Ragers, which cannot be killed and must not be dragged.
        //
        // The clearest case for this field in the game so far. boss_golemagg.cpp zeroes all
        // incoming damage on a Rager below fifty percent and heals it back to full for as long as
        // Golemagg is alive, and when he dies KillAdds despawns both of them -- so a Rager is
        // never worth a single global cooldown at any point in the encounter. A group left to its
        // own target selection parks on one: it is an elite standing next to the boss, it is
        // hitting people, and every rule the bots have for picking a target says fight it.
        //
        // The second half is worse than the wasted damage. Moving one is what resets the fight,
        // and a bot that has decided to fight a Rager is a bot that will chase it.
        /* ignoreEntries */ { NPC_CORE_RAGER },

        // Fire on the floor. Lava Bomb is a trap gameobject rather than a DynamicObject, which is
        // why the hazard scan reads both; a Magmadar wipe was the raid standing in it.
        // Hot Coal is the same kind of trap, ten yards at the centre of Majordomo's room, 642 to
        // 866 a tick in Era (logged there as environmental "Fire"); his Teleport puts his victim
        // in it, and on the first attempt the pets stood in it for 46 seconds.
        /* groundHazardSpellIds */ { SPELL_LAVA_BOMB_CONFLAGRATION, SPELL_GEHENNAS_RAIN_OF_FIRE, SPELL_INTENSE_HEAT },
        /* interceptEntries */ {},
        /* interceptSparesTank */ false,
        /* neverControlEntries */ {},
        /* trapEntries */ {},
        // Living Bomb's Explosion reaches eighteen yards from its carrier. IsRunOutAura has the
        // carrier walk out; this is the rule for everybody else, who step away only once the
        // carrier has had its chance, or at once from a tank that has to stay on Geddon.
        /* spreadAuras */ { { SPELL_GEDDON_LIVING_BOMB, 18.0f } },
        /* stealthedEntries */ {},
        /* evadeFailEntries */ {},

        // Fire Resistance for the run, because the trash is fire as much as the bosses are --
        // Firelords, Lava Surgers, Ancient Core Hounds. As a map-wide want it only displaces the
        // water totems nobody in reach benefits from, so a melee group stands in it on trash and
        // a caster group keeps Mana Spring until a boss above asks for the swap.
        /* wantedTotems */ DT_TOTEM_FIRE_RESISTANCE,
    },

    {
        MAP_BLACKROCK_DEPTHS,
        "Blackrock Depths",

        // See the note above the creature list: one fear, on a boss most runs kill in the first
        // ten minutes, and the arena challenge's, which only runs if the player starts it.
        /* wantsTremorTotem */ false,

        // Commander Gor'shak, for What Is Going On? (3982). Accepting it runs quest_start_scripts
        // 3982, which drops his passive flag and summons two waves -- two Guardsmen, a Warden and a
        // Torturer at two seconds, two more Guardsmen at thirty two -- that go for him, and the
        // quest fails if he dies. The bots defend only the party unless told otherwise.
        /* escortNpcEntries */ { NPC_COMMANDER_GORSHAK },
        // The waves spawn about thirty five yards from his cell, at (395, -203).
        /* escortGuardRadius */ 40.0f,

        // The two healers that stand beside something else.
        //
        // Anvilrage Medics arrive in pairs with General Angerforge's alarm at thirty percent,
        // alongside eight Reservists at three tenths of normal health that die to anything. The
        // Medics are elite and cast Heal and Prayer of Healing on a four to nine second repeat, so
        // left alone they undo the burn the alarm was meant to interrupt.
        //
        // Vile'rel is the Seven's healer. The Seven are released one at a time, but a slow kill
        // overlaps them, and Vile'rel is the one that makes the overlap compound.
        /* focusFirst */ { NPC_ANVILRAGE_MEDIC, NPC_VILEREL },


        /* creatures */
        {
            // Ground Tremor, a stun on everything within twenty yards of him.
            { NPC_LORD_ROCCOR, BRD_GROUND_TREMOR_STANDOFF, 0, 0.0f, 0.0f, 0.0f, 0.0f },
            {
                NPC_ANVILRAGE_MEDIC,
                /* rangedStandoff */ 0.0f,
                /* breakSightSpellId */ 0,
                /* anchor */ 0.0f, 0.0f, 0.0f, 0.0f,
                /* burnBelowPercent */ 0.0f,
                /* summonEntries */ {},
                // Heals from the pull; neither heal in spell list 88940 has a health gate.
                /* healsBelowPercent */ 100.0f,
            },
            {
                NPC_VILEREL,
                /* rangedStandoff */ 0.0f,
                /* breakSightSpellId */ 0,
                /* anchor */ 0.0f, 0.0f, 0.0f, 0.0f,
                /* burnBelowPercent */ 0.0f,
                /* summonEntries */ {},
                /* healsBelowPercent */ 100.0f,
            },
            {
                NPC_PRINCESS_MOIRA,
                /* rangedStandoff */ 0.0f,
                /* breakSightSpellId */ 0,
                /* anchor */ 0.0f, 0.0f, 0.0f, 0.0f,
                /* burnBelowPercent */ 0.0f,
                /* summonEntries */ {},
                // Heal (15586) on the Emperor every ten seconds whenever he is below full. Her book
                // is all script, spell_list_id 0, so this entry is the only record of the heal.
                /* healsBelowPercent */ 100.0f,
                // Not held. Holding her took the group's second warrior off the Emperor for the
                // whole fight, and the interrupts on her Heal are what actually beat her; the
                // fight is won by the damage that goes on him instead.
                /* petHoldFloorPercent */ 0.0f,
                // Loose beside the Emperor, so the group's area damage would otherwise finish her.
                /* keepAreaDamageOff */ true,
                // A Heal every ten seconds for as long as he is below full, and a group that only
                // interrupted what came into melee reach stopped two of about twelve.
                /* interruptEveryHeal */ true,
            },
        },

        /* holdLines */ {},

        // Princess Moira, who has to survive the Emperor.
        //
        // boss_moira_bronzebeard heals him every ten seconds whenever he is below full, and every
        // rule the bots have for choosing a target -- casting a heal, known to heal, standing in
        // the fight -- picks her ahead of him. Killing her is quicker, and it is also the end of
        // The Royal Rescue and The Fate of the Kingdom, both of which need her alive when he dies
        // so that his JustDied can turn her friendly.
        //
        // Ignored, she is still interrupted: SelectInterruptTarget does not consult this list, so a
        // bot with a kick in range stops her heal without adding her to its target. A player who
        // does want her dead says so with an attack order, which overrides this.
        /* ignoreEntries */ { NPC_PRINCESS_MOIRA },

        // Lord Incendius's Fire Storm. See SPELL_FIRE_STORM.
        /* groundHazardSpellIds */ { SPELL_FIRE_STORM },

        // Ambassador Flamelash's Burning Spirits.
        //
        // instance_blackrock_depths summons one at each of seven dwarf runes every fifteen to
        // thirty seconds for as long as he is in combat, and runs it at him; each one that arrives
        // stacks Burning Spirit (14744) on him, up to fifty. They are level thirty non-elites at
        // three quarters of walking speed, so the answer is to kill them on the walk.
        /* interceptEntries */ { NPC_BURNING_SPIRIT },

        // A spirit every three or four seconds on average across the seven runes, against one
        // Flamelash. The tank going with each one leaves him loose on the healer for most of the
        // fight, and a level thirty spirit is far below the size that makes damage dealers wait
        // for the tank's threat before opening.
        /* interceptSparesTank */ true,
    },

    {
        MAP_STRATHOLME,
        "Stratholme",

        // Balnazzar settles it alone. In his second phase he carries all three things Tremor
        // removes, each confirmed by mechanic rather than name: Psychic Scream (13704, mechanic 5)
        // every twenty seconds, Sleep (12098, mechanic 10) on a random member every fifteen, and
        // Domination (17405, mechanic 1, a charm) on whoever is second on his threat list every
        // twenty five to thirty. The charm is not dispellable, so the totem is the only answer the
        // group has to it.
        //
        // Hearthsinger Forresten's Enchanting Lullaby (16798) is another sleep, mechanic 10, and
        // the Rockwing Screecher's Terrifying Howl a fear. Baroness Anastari's Possess (17244) is
        // the exception worth knowing about: a charm with no mechanic and no dispel type, so Tremor
        // does nothing for it. Her script ends it only when the possessed player drops below
        // twenty five percent health.
        /* wantsTremorTotem */ true,

        // Ysida is caged and never fights, and Aurius is scripted. There is nobody to escort.
        /* escortNpcEntries */ {},
        /* escortGuardRadius */ 0.0f,

        // Written in kill order.
        /* focusFirst */
        {
            // A Ravaged Cadaver's death summons one (16324). It enters combat beside the corpse and
            // four to eight seconds later casts Exploding Cadaver (16141): 765 to 1035 to
            // everything within ten yards and kills itself. Health multiplier 0.1, so it dies to a
            // single swing, and thirty four Ravaged Cadavers line the Undead side. This is also
            // listed under interceptEntries below.
            NPC_BROKEN_CADAVER,

            // Each one alive at Baron Rivendare's next twelve second Death Pact tick is about two
            // thousand health back on him, and each dies to a hit or two.
            NPC_MINDLESS_SKELETON,

            // The Scarlet healers, in order of how much they undo. The Initiate heals other mobs
            // with Flash Heal and Renew on castTarget 17, friendly missing health. The Defender
            // casts Holy Light on any friend missing three thousand within forty yards, carries
            // Divine Shield and Hammer of Justice, and comes in nine spawns. The Priest heals only
            // itself, once, at fifty percent.
            NPC_CRIMSON_INITIATE,
            NPC_CRIMSON_DEFENDER,
            NPC_CRIMSON_PRIEST,

            // Mana Burn (15785) on a random target within thirty yards every nine to fourteen
            // seconds, 363 to 401 a time. Aimed at random rather than at the healer, but a healer
            // burned twice in one pull is a healer out of the next one.
            NPC_CRIMSON_INQUISITOR,

            // Polymorph (13323) on a random member every twenty one to twenty six seconds.
            NPC_CRIMSON_SORCERER,

            // Soul Tap (16430) drains health and mana together, three hundred and fifty a tick
            // every two seconds, and every necromancer brings a Skeletal Servant. Ahead of the
            // Shadowcaster, whose Shadow Bolt is the ordinary caster damage in the ghoul packs.
            NPC_THUZADIN_NECROMANCER,
            NPC_THUZADIN_SHADOWCASTER,

            // Skeletal Guardian is deliberately absent despite its Arcane Explosion. Some of its
            // spawns are idle non-elites, which IsPassiveSupportCreature reads as a ward the
            // group may walk up to, and in Stratholme that is a pull.
        },

        /* creatures */
        {
            {
                NPC_BARONESS_ANASTARI,
                // Silence (18327) and Banshee Curse (16867), both radius 13 and centred on her.
                // The silence is every thirteen to eighteen seconds, and again each time a
                // possession ends.
                /* rangedStandoff */ STRAT_TEN_YARD_AOE_STANDOFF,
                /* breakSightSpellId */ 0,
                /* anchor */ 0.0f, 0.0f, 0.0f, 0.0f,
            },
            {
                NPC_MAGISTRATE_BARTHILAS,
                // Crowd Pummel (10887), a ten yard knockback around him every fifteen seconds.
                // Furious Anger stacks on him every four seconds up to twenty five, so the fight
                // is a race and a healer thrown across the street is time lost.
                /* rangedStandoff */ STRAT_TEN_YARD_AOE_STANDOFF,
                /* breakSightSpellId */ 0,
                /* anchor */ 0.0f, 0.0f, 0.0f, 0.0f,
            },
            {
                NPC_RAMSTEIN_THE_GORGER,

                // Twenty five, which is more than Trample's ten needs. The difference is bought
                // for the threat wipe rather than the area hit.
                //
                // Knockout (17307) lands on his victim every ten seconds: three hundred damage, a
                // knockback, a stun, and modifyThreatPercent -100 with no restore. Every ten
                // seconds he turns to whoever is second, at a damage multiplier of eleven. Ten
                // yards gives the tank about a second to taunt him back before he reaches a
                // caster; twenty five gives it three.
                /* rangedStandoff */ STRAT_TWENTY_YARD_AOE_STANDOFF,
                /* breakSightSpellId */ 0,
                /* anchor */ 0.0f, 0.0f, 0.0f, 0.0f,
            },
            {
                NPC_GRAND_CRUSADER_DATHROHAN,
                // Crusader's Hammer (17286), a stun on everything within twenty yards of him,
                // eight seconds in and every twelve after.
                /* rangedStandoff */ STRAT_TWENTY_YARD_AOE_STANDOFF,
                /* breakSightSpellId */ 0,
                /* anchor */ 0.0f, 0.0f, 0.0f, 0.0f,
            },
            {
                NPC_BALNAZZAR,
                // Same fight, new entry. See STRAT_BALNAZZAR_STANDOFF. Twenty rather than
                // Dathrohan's twenty five because the hammer is gone, and the casters closing in
                // shortens how far Balnazzar walks when Domination and Sleep move his target.
                /* rangedStandoff */ STRAT_BALNAZZAR_STANDOFF,
                /* breakSightSpellId */ 0,
                /* anchor */ 0.0f, 0.0f, 0.0f, 0.0f,
            },
            {
                NPC_CANNON_MASTER_WILLEY,

                // Nothing a distance answers. Knock Away only reaches the tank, and Shoot only
                // fires while his victim is eight to twenty seven yards away.
                /* rangedStandoff */ 0.0f,
                /* breakSightSpellId */ 0,
                /* anchor */ 0.0f, 0.0f, 0.0f, 0.0f,

                // A hundred: never leave him for a rifleman. Celebras's shape, not Antu'sul's.
                //
                // Three Crimson Riflemen every ten seconds from five seconds in, each put in combat
                // with the zone and lasting two hundred and forty seconds. They are level sixty
                // non-elites at health multiplier one, which is a large share of what a five man
                // deals per second, so a group that turns for each set never gets back to him.
                // Their Shoot (17353) does eighteen to twenty four, which is cheap to ignore.
                // JustDied does not despawn them and EnterEvadeMode does. The real answer is the
                // Scarlet Cannon, which the player has to use: Cannon Fire (17278) lands ten yards
                // across on their spawn point, and EventAI 1105402 kills any rifleman it hits.
                /* burnBelowPercent */ 100.0f,
                /* summonEntries */ { NPC_CRIMSON_RIFLEMAN },
                /* healsBelowPercent */ 0.0f,
            },
            {
                NPC_BARON_RIVENDARE,
                // Nothing for ranged: the aura reaches thirty and so do their spells. The healer
                // is the one member who can stand outside it and still do the job.
                /* rangedStandoff */ 0.0f,
                /* breakSightSpellId */ 0,

                // On the floor just east of his own spawn point (4035.8, -3336.3), against the
                // north wall: pulled from the door he barely moves, and the south west rim of the
                // room ends up thirty four yards from him. Tanked mid-room, which is where the
                // 2026-11-19 attempts fought him, nowhere in the room is both outside the aura and
                // in heal reach of the tank. Measured with `.harness ground` and `.harness path`.
                /* anchor */ 4037.2f, -3335.0f, 115.1f, 2.5f,

                // The skeletons are intercepted instead. They are not gated: killing one only
                // ever takes health away from him.
                /* burnBelowPercent */ 0.0f,
                /* summonEntries */ {},
                /* healsBelowPercent */ 0.0f,
                /* petHoldFloorPercent */ 0.0f,
                /* keepAreaDamageOff */ false,
                /* interruptEveryHeal */ false,
                /* healerStandoff */ STRAT_UNHOLY_AURA_STANDOFF,
                /* anchorTankOnly */ true,

                // The south west rim, across the room from the anchor: about thirty four yards
                // from him and thirty six from the tank. A yard and a half south of it is a raised
                // lip that reads 118.8. Two of his six skeleton points are eight yards away, which
                // is what the intercept is for.
                /* healerSpot */ 4009.0f, -3358.0f, 115.1f,
            },
            {
                NPC_ARCHIVIST_GALFORD,
                // Fire Nova (17366), ten yards around him, every seven to twelve seconds.
                /* rangedStandoff */ STRAT_TEN_YARD_AOE_STANDOFF,
                /* breakSightSpellId */ 0,
                /* anchor */ 0.0f, 0.0f, 0.0f, 0.0f,
            },
            {
                NPC_MALOR_THE_ZEALOUS,
                // Ground Smash (12734), a ten yard stun, cast whenever his victim is within eight.
                // His Holy Light heals about five hundred against seven times an elite's health,
                // which is not worth holding an interrupt for, so healsBelowPercent stays off.
                /* rangedStandoff */ STRAT_TEN_YARD_AOE_STANDOFF,
                /* breakSightSpellId */ 0,
                /* anchor */ 0.0f, 0.0f, 0.0f, 0.0f,
            },
            {
                NPC_THE_UNFORGIVEN,
                // Frost Nova (14907), ten yards, every eleven to fourteen seconds, with four
                // Vengeful Phantoms Frost Shocking alongside it. A rooted healer is not a dead one,
                // but it is one that cannot step out of anything else.
                /* rangedStandoff */ STRAT_TEN_YARD_AOE_STANDOFF,
                /* breakSightSpellId */ 0,
                /* anchor */ 0.0f, 0.0f, 0.0f, 0.0f,
            },
            {
                NPC_POSTMASTER_MALOWN,
                // Wailing Dead (7713), a ten yard all-stats curse, sixty five percent of the time
                // every nineteen seconds.
                /* rangedStandoff */ STRAT_TEN_YARD_AOE_STANDOFF,
                /* breakSightSpellId */ 0,
                /* anchor */ 0.0f, 0.0f, 0.0f, 0.0f,
            },

            // Trash with an area effect on a repeat.
            {
                // Deafening Screech (3589), a silence on everything within twenty yards. It
                // carries CF_ONLY_IN_MELEE, so it fires whenever the tank is on her, which is the
                // whole fight. Nine of them.
                NPC_SHRIEKING_BANSHEE,
                STRAT_TWENTY_YARD_AOE_STANDOFF, 0, 0.0f, 0.0f, 0.0f, 0.0f,
            },
            {
                // Venom Spit (16866), cast on the victim but with targets 22 and 15 at radius 9,
                // so it lands on everything within twenty yards of the belcher. Seventy seven to
                // a hundred and three and a poison, every fifteen seconds. Nine of them in the
                // Slaughter Square, arriving one at a time.
                NPC_VENOM_BELCHER,
                STRAT_TWENTY_YARD_AOE_STANDOFF, 0, 0.0f, 0.0f, 0.0f, 0.0f,
            },
            {
                // Arcane Explosion (11975), ten yards, every fourteen to eighteen seconds. Sixty
                // spawns, plus five in each Scourge ambush the Scarlet deaths set off.
                NPC_SKELETAL_GUARDIAN,
                STRAT_TEN_YARD_AOE_STANDOFF, 0, 0.0f, 0.0f, 0.0f, 0.0f,
            },
            {
                // Blast Wave (17145) and Arcane Explosion (15253), both ten yards, whenever
                // anybody is within eight of it.
                NPC_CRIMSON_BATTLE_MAGE,
                STRAT_TEN_YARD_AOE_STANDOFF, 0, 0.0f, 0.0f, 0.0f, 0.0f,
            },
            {
                // Frost Nova (12674), ten yards, whenever anybody is within ten.
                NPC_CRIMSON_CONJUROR,
                STRAT_TEN_YARD_AOE_STANDOFF, 0, 0.0f, 0.0f, 0.0f, 0.0f,
            },
        },

        // None, and two places that want one once they have been measured.
        //
        // The Slaughter Square is the clear case. Once the first abomination is pulled the
        // instance script walks another one, at random, to (4037.2, -3473.7, 121.7) at the
        // square's gauntlet entrance every thirty five to forty five seconds. The ground to hold is
        // the entrance itself, where they arrive one at a time; a bot that chases into the square
        // meets the rest. The Mindless Undead after Ramstein follow a fixed path through
        // (3980, -3395) to (4012, -3419). Neither has been walked with `.harness ground`, and the
        // Golemagg note in the Molten Core entry is why an unmeasured radius is not written here.
        /* holdLines */ {},

        // Crypt Scarabs, which despawn on reaching their victim. See the note above the enum.
        // Nerub'enkan sends four to eight at a random member every six to ten seconds on the
        // crypt branch of Raise Undead Scarab, and Crypt Crawlers send them too; every global
        // spent on one, and every tank peel, is taken off the boss for nothing. The single Undead
        // Scarab from the other branch is a real add and is left to the ordinary rules.
        /* ignoreEntries */ { NPC_CRYPT_SCARAB },

        // None. No creature in the instance lays a persistent area aura. Patchwork Horror's
        // Disease Cloud is an aura on the Horror itself, twenty five nature every three seconds at
        // five yards, which only reaches the melee.
        /* groundHazardSpellIds */ {},

        // The Broken Cadaver, which has to die before its cast rather than merely die. The whole
        // window is four to eight seconds from the Ravaged Cadaver's death.
        //
        // And Baron's Mindless Skeletons, which have to die before his next Death Pact, twelve
        // seconds after they appear. focusFirst alone did not do it: it only breaks ties, so the
        // 2026-11-19 attempts had the melee on Baron under the player's order and the tank the
        // only one to touch a skeleton, about six times a fight.
        /* interceptEntries */ { NPC_BROKEN_CADAVER, NPC_MINDLESS_SKELETON },

        // Both are a single swing of health. The cadaver turns up beside a corpse the group is
        // already standing over, so the tank going for it would leave the rest of the pack loose
        // for no gain; a tank going for a skeleton walks Baron, and his aura, onto the healer.
        /* interceptSparesTank */ true,

        // A shackled Mindless Skeleton is one Death Pact keeps for later: Astra spent four
        // Shackle Undead casts on them in the 2026-11-16 attempt and went out of mana with him at
        // sixty percent.
        /* neverControlEntries */ { NPC_MINDLESS_SKELETON },
    },

    {
        MAP_BLACKROCK_SPIRE,
        "Blackrock Spire",

        // No: one boss fears, and he carries his own flag below.
        //
        // Every UBRS creature's spell list was walked for a fear, charm, sleep or polymorph by
        // aura and mechanic, and so was every spell EventAI casts on the map above z 60: nothing.
        // The only one anywhere is The Beast's Terrifying Roar (14100), aura 7, which is cast
        // from boss_the_beast.cpp and so is in no table. A run-wide Tremor would trade Strength of
        // Earth away for fifteen fights to cover one.
        /* wantsTremorTotem */ false,

        /* escortNpcEntries */ {},
        /* escortGuardRadius */ 0.0f,

        // Written in kill order.
        /* focusFirst */
        {
            // Rookery Hatchers, first of everything in the Rookery. Their book carries Disturb
            // Rookery Egg (15746), effect 86, which hatches an egg from a distance -- every
            // second one lives is whelps the group did not pull. They arrive two at a time in the
            // first of Solakar's five waves and in random mixes with Rookery Guardians after.
            NPC_ROOKERY_HATCHER,

            // Blackhand Summoner, ahead of the rest of the Dragonspire Hall packs. Every sixteen
            // to twenty four seconds it casts Summon Blackhand Veteran (15792) or Summon Blackhand
            // Dreadweaver (15794), a five second cast of SPELL_EFFECT_SUMMON_WILD, and each one
            // that lands is another elite in the pack.
            NPC_BLACKHAND_SUMMONER,

            // The stadium's Dragon Handler: Mend Dragon (16637) is an instant heal on a
            // dragonspawn, so it cannot be interrupted, only killed.
            NPC_BLACKHAND_DRAGON_HANDLER,

            // Drakkisath's two guards before Drakkisath. Mortal Strike and a two second stun on
            // whoever they are hitting, and immune to every control the group has except fear
            // and stun (mechanic immune mask 537601024), so they are not left loose for long.
            NPC_CHROMATIC_ELITE_GUARD,

            // Dreadweavers carry Veil of Shadow (7068), a curse that takes seventy five percent
            // off healing received, on whoever they please.
            NPC_BLACKHAND_DREADWEAVER,
            NPC_SUMMONED_DREADWEAVER,

            // Flamescale: Fireball Volley over twenty yards and a Flamestrike under the group.
            NPC_RAGE_TALON_FLAMESCALE,

            // The Assassin goes for the cloth and Backstabs it. Out of stealth it is the next
            // thing killed rather than the last.
            NPC_BLACKHAND_ASSASSIN,

            // The Chromatic Whelp is deliberately absent. Its template carries movement type
            // zero, which IsPassiveSupportCreature reads as stationary support a damage dealer may
            // walk up to, and a stadium wave is summoned at the dragon pens forty yards east of
            // the hold line, among the eggs. Its volleys are casts and are interrupted.
        },

        /* creatures */
        {
            {
                NPC_PYROGUARD_EMBERSEER,
                // Fire Nova, ten yards round him every eleven seconds, on top of a stacking Flame
                // Buffet on his victim.
                /* rangedStandoff */ UBRS_TEN_YARD_AOE_STANDOFF,
                /* breakSightSpellId */ 0,
                /* anchor */ 0.0f, 0.0f, 0.0f, 0.0f,
            },
            {
                NPC_RAGE_TALON_FLAMESCALE,
                // Fire Nova 12470, instant, ten yards.
                /* rangedStandoff */ UBRS_TEN_YARD_AOE_STANDOFF,
                /* breakSightSpellId */ 0,
                /* anchor */ 0.0f, 0.0f, 0.0f, 0.0f,
            },
            {
                NPC_RAGE_TALON_FIRE_TONGUE,
                // Fire Nova 16635, instant, ten yards, cast whenever its target is inside ten.
                /* rangedStandoff */ UBRS_TEN_YARD_AOE_STANDOFF,
                /* breakSightSpellId */ 0,
                /* anchor */ 0.0f, 0.0f, 0.0f, 0.0f,
            },
            {
                NPC_BLACKHAND_SUMMONER,
                /* rangedStandoff */ 0.0f,
                /* breakSightSpellId */ 0,
                /* anchor */ 0.0f, 0.0f, 0.0f, 0.0f,
                /* burnBelowPercent */ 0.0f,
                // What its two summons arrive as: 15792 summons 10681 and 15794 summons 10680.
                // Not gated -- there is no point in the Summoner's health past which a fresh elite
                // stops mattering.
                /* summonEntries */ { NPC_SUMMONED_VETERAN, NPC_SUMMONED_DREADWEAVER },
            },
            {
                NPC_SOLAKAR_FLAMEWREATH,
                // War Stomp (16727): a five yard stun, radius index 8, every sixteen to twenty one
                // seconds. Ten keeps the casters and the healer out of it with room for him to
                // step.
                /* rangedStandoff */ 10.0f,
                /* breakSightSpellId */ 0,
                /* anchor */ 0.0f, 0.0f, 0.0f, 0.0f,
            },
            {
                NPC_GYTH,
                /* rangedStandoff */ 0.0f,
                /* breakSightSpellId */ 0,
                /* anchor */ 0.0f, 0.0f, 0.0f, 0.0f,
                /* burnBelowPercent */ 0.0f,
                /* summonEntries */ {},
                /* healsBelowPercent */ 0.0f,
                /* petHoldFloorPercent */ 0.0f,
                /* keepAreaDamageOff */ false,
                /* interruptEveryHeal */ false,
                /* healerStandoff */ 0.0f,
                /* anchorTankOnly */ false,
                /* healerSpot */ 0.0f, 0.0f, 0.0f,
                // Three breaths down his facing, all twenty yard cones, two of them instant: Acid
                // Breath (a DoT and minus armour), Freeze (a stun) and a two second Flame Breath.
                // Nothing interrupts the instants, so the only answer is to not be in front.
                /* frontalConeRange */ UBRS_GYTH_BREATH_RANGE,
            },
            {
                NPC_WARCHIEF_REND_BLACKHAND,
                // Whirlwind, eight yards round him every eighteen seconds.
                /* rangedStandoff */ 10.0f,
                /* breakSightSpellId */ 0,
                /* anchor */ 0.0f, 0.0f, 0.0f, 0.0f,
                /* burnBelowPercent */ 0.0f,
                /* summonEntries */ {},
                /* healsBelowPercent */ 0.0f,
                /* petHoldFloorPercent */ 0.0f,
                /* keepAreaDamageOff */ false,
                /* interruptEveryHeal */ false,
                /* healerStandoff */ 0.0f,
                /* anchorTankOnly */ false,
                /* healerSpot */ 0.0f, 0.0f, 0.0f,
                // Cleave, which reaches the melee standing at his side as well as his victim.
                /* frontalConeRange */ 8.0f,
            },
            {
                NPC_THE_BEAST,
                /* rangedStandoff */ UBRS_BEAST_STANDOFF,
                /* breakSightSpellId */ 0,

                // No fight spot. There used to be one against the east wall of his bowl, (139, -563),
                // so Flamebreak's ten yard knockback would throw the melee into the wall rather
                // than across the room. It sat on the far side of him from the entrance, so the
                // tank ran past the boss to reach it and dragged him through the group on the way,
                // which is the wrong trade for a throw the casters' standoff already covers. The
                // tank holds him where he stands, as a player would.
                /* anchor */ 0.0f, 0.0f, 0.0f, 0.0f,
                /* burnBelowPercent */ 0.0f,
                /* summonEntries */ {},
                /* healsBelowPercent */ 0.0f,
                /* petHoldFloorPercent */ 0.0f,
                /* keepAreaDamageOff */ false,
                /* interruptEveryHeal */ false,
                /* healerStandoff */ 0.0f,
                /* anchorTankOnly */ false,
                /* healerSpot */ 0.0f, 0.0f, 0.0f,
                /* frontalConeRange */ 0.0f,
                // Terrifying Roar, a ten yard fear on a sixteen to eighteen second repeat,
                // thirteen seconds into the fight. The melee and the tank are inside it every
                // time, and a feared tank is a Beast loose on the casters. The casters at the
                // standoff are not, so the totem is the tank party's and any party standing in
                // the roar, not the whole raid's.
                /* wantsTremorTotem */ true,
                /* offTankSecondOnThreat */ false,
                /* spareControlClass */ 0,
                /* wantedTotems */ 0,
                /* tankPartyTotems */ 0,
                /* tremorForTankParty */ true,
            },
            {
                NPC_GENERAL_DRAKKISATH,
                // Thunderclap (15588), ten yards, cast only with somebody in melee.
                /* rangedStandoff */ UBRS_TEN_YARD_AOE_STANDOFF,
                /* breakSightSpellId */ 0,
                /* anchor */ 0.0f, 0.0f, 0.0f, 0.0f,
                /* burnBelowPercent */ 0.0f,
                /* summonEntries */ {},
                /* healsBelowPercent */ 0.0f,
                /* petHoldFloorPercent */ 0.0f,
                /* keepAreaDamageOff */ false,
                /* interruptEveryHeal */ false,
                /* healerStandoff */ 0.0f,
                /* anchorTankOnly */ false,
                /* healerSpot */ 0.0f, 0.0f, 0.0f,
                // Cleave (15284) on whatever stands beside his victim, and Flame Breath (16390),
                // now on his spell list: a two second cast at his victim hitting a twenty yard
                // cone (implicit target 24, radius index 9) on a ten to twenty second repeat.
                /* frontalConeRange */ UBRS_GYTH_BREATH_RANGE,
                /* wantsTremorTotem */ false,
                // Conflagration on his victim every so often is a ten second confuse, during
                // which he turns to whoever is second. See offTankSecondOnThreat.
                /* offTankSecondOnThreat */ true,
            },
            {
                NPC_CHROMATIC_ELITE_GUARD,
                /* rangedStandoff */ 0.0f,
                /* breakSightSpellId */ 0,
                /* anchor */ 0.0f, 0.0f, 0.0f, 0.0f,
                /* burnBelowPercent */ 0.0f,
                /* summonEntries */ {},
                /* healsBelowPercent */ 0.0f,
                /* petHoldFloorPercent */ 0.0f,
                /* keepAreaDamageOff */ false,
                /* interruptEveryHeal */ false,
                /* healerStandoff */ 0.0f,
                /* anchorTankOnly */ false,
                /* healerSpot */ 0.0f, 0.0f, 0.0f,
                /* frontalConeRange */ 0.0f,
                /* wantsTremorTotem */ false,
                /* offTankSecondOnThreat */ false,
                // Immune to snare, knockout, polymorph, banish, shackle and sap (mechanic mask
                // 537601024) and to nothing else, so Fear and Death Coil both hold one.
                /* spareControlClass */ CLASS_WARLOCK,
            },
            {
                NPC_RAGE_TALON_CAPTAIN,
                /* rangedStandoff */ 0.0f,
                /* breakSightSpellId */ 0,
                /* anchor */ 0.0f, 0.0f, 0.0f, 0.0f,
                /* burnBelowPercent */ 0.0f,
                /* summonEntries */ {},
                /* healsBelowPercent */ 0.0f,
                /* petHoldFloorPercent */ 0.0f,
                /* keepAreaDamageOff */ false,
                /* interruptEveryHeal */ false,
                /* healerStandoff */ 0.0f,
                /* anchorTankOnly */ false,
                /* healerSpot */ 0.0f, 0.0f, 0.0f,
                // Arcing Smash (16169), a frontal cone, on top of Mortal Strike and a Knock Away.
                /* frontalConeRange */ 10.0f,
            },
            {
                NPC_CHROMATIC_DRAGONSPAWN,
                /* rangedStandoff */ 0.0f,
                /* breakSightSpellId */ 0,
                /* anchor */ 0.0f, 0.0f, 0.0f, 0.0f,
                /* burnBelowPercent */ 0.0f,
                /* summonEntries */ {},
                /* healsBelowPercent */ 0.0f,
                /* petHoldFloorPercent */ 0.0f,
                /* keepAreaDamageOff */ false,
                /* interruptEveryHeal */ false,
                /* healerStandoff */ 0.0f,
                /* anchorTankOnly */ false,
                /* healerSpot */ 0.0f, 0.0f, 0.0f,
                // Cleave, on every stadium wave from the second on.
                /* frontalConeRange */ 8.0f,
            },
        },

        /* holdLines */
        {
            // The stadium floor, west of centre.
            //
            // Measured with `.harness ground` at four yard spacing over x 100..228 by y
            // -460..-380: the arena floor is flat at 110.9 from the entry gate at x 108 to the
            // dragon pen gate at x 194, y -400 to -444, and the pens east of that gate hold
            // seventy one of the Rookery Eggs. Every wave is summoned at (210, -420) in the east
            // pen and walks in, and Gyth comes from the north-east pen. So the group holds the
            // west two thirds of the floor and lets the event come to it: thirty yards from (150,
            // -420) reaches x 180 and the full width of the arena, and stops fourteen yards short
            // of the pen gate. Nothing chases a whelp back into the eggs.
            //
            // Every summon in the event fails it by evading -- OnCreatureEvade sets TYPE_STADIUM
            // to FAIL for any summoned whelp, dragonspawn, handler, Gyth or Rend -- and a mob
            // evades when it cannot reach anybody, which is what a group strung out between the
            // pens and the floor gives it. See evadeFailEntries.
            //
            // Forty five of recovery, for Gyth's Knock Away and Rend's. The balcony the
            // spectators and Nefarius stand on is at 122, above maxZ, and is nobody's ground.
            //
            // And the gate: area trigger 2026, radius twenty round (153.8, -419.8), starts the
            // event and shuts the entry gate (164726) behind the group. A bot that was not on
            // the floor at that moment is brought in rather than left outside a closed door.
            { 150.0f, -420.0f, 110.9f, 30.0f, 108.0f, 45.0f, true, 116.0f },

            // The Rookery's two egg-free patches, measured with `.harness ground` at three yard
            // spacing over x 30..125 by y -350..-238 probing from z 94, against all 198 Rookery
            // floor eggs.
            //
            // The floor is flat at 91.5 from x 45 to 108, bounded by a drop at x 111, and the
            // eggs cover nearly all of it: the only ground at least six yards from every egg is
            // the strip inside the Emberseer door (x 96..108, y -239..-268, twelve yards or more
            // from the nearest) and a pocket in the south-east corner (x 99..108, y -320..-338,
            // nine or more), twenty eight yards east of Father Flame. Solakar's waves are summoned
            // at the north-west end and come to the group, so either patch is somewhere to stand
            // and let them arrive.
            //
            // maxZ 95, because the Hall of Blackhand runs over the top of both at 98 to 111.
            { 102.0f, -254.0f, 91.5f, 12.0f, 89.0f, 25.0f, false, 95.0f },
            { 104.0f, -331.0f, 91.5f, 8.0f, 89.0f, 20.0f, false, 95.0f },
        },

        // Lord Victor Nefarius watches the stadium from the balcony at z 122 and never comes
        // down. He is in the event's combat and unreachable, which is the worst combination
        // for a bot's target pick.
        /* ignoreEntries */ { NPC_LORD_VICTOR_NEFARIUS },

        /* groundHazardSpellIds */
        { SPELL_UBRS_FLAMESTRIKE_FLAMESCALE, SPELL_UBRS_FLAMESTRIKE_DRAKKISATH },

        /* interceptEntries */ {},
        /* interceptSparesTank */ false,
        /* neverControlEntries */ {},

        /* trapEntries */ { GO_ROOKERY_EGG },

        // Conflagration's splash is five yards round the carrier. Eight leaves room for the
        // carrier's confused wander between two looks.
        /* spreadAuras */ { { SPELL_UBRS_CONFLAGRATION, 8.0f } },

        // Blackhand Assassins stand in Sneak (22766, aura 16) beside the packs of the furnace and
        // the Spire Throne -- twelve of them on the way to Drakkisath -- and open on whoever is
        // nearest when the pack is pulled.
        /* stealthedEntries */ { NPC_BLACKHAND_ASSASSIN },

        // Read off instance_blackrock_spire::OnCreatureEvade: these five, when temporarily
        // summoned, set TYPE_STADIUM to FAIL and despawn on evading.
        /* evadeFailEntries */
        {
            NPC_CHROMATIC_WHELP, NPC_CHROMATIC_DRAGONSPAWN, NPC_BLACKHAND_DRAGON_HANDLER,
            NPC_GYTH, NPC_WARCHIEF_REND_BLACKHAND,
        },
    },

    {
        MAP_SCHOLOMANCE,
        "Scholomance",

        // No: four fights want it and each carries its own flag. No trash spell list or EventAI
        // cast on the map carries a fear, charm or sleep.
        /* wantsTremorTotem */ false,

        /* escortNpcEntries */ {},
        /* escortGuardRadius */ 0.0f,

        // Written in kill order.
        /* focusFirst */
        {
            // Kormok's Bone Mages: elite, arriving at fifty and twenty five percent, with Frost
            // Nova, Blast Wave and a Flamestrike under the group.
            NPC_BONE_MAGE,

            // Summon Risen Lackey (17618), a two second cast that is another body in the pack.
            NPC_SCHOLOMANCE_DARK_SUMMONER,

            // Dark Mending (17613), a three and a half second heal on another mob.
            NPC_SCHOLOMANCE_ACOLYTE,

            // Shadow Bolt Volley (14887), a three second cast over thirty yards, and Corpse
            // Explosion on any member it kills.
            NPC_SCHOLOMANCE_NECROMANCER,

            // Counterspell on the casters, and below thirty percent it becomes a Dark Shade with
            // three times the health that is immune to physical damage.
            NPC_SCHOLOMANCE_OCCULTIST,

            NPC_SCHOLOMANCE_ADEPT,

            // Mana Burn (17630) on whoever has mana; the Tutor adds Silence and Image Projection.
            NPC_SPECTRAL_TUTOR,
            NPC_SPECTRAL_TEACHER,
            NPC_SPECTRAL_RESEARCHER,

            // The Viewing Room antechamber under the entrance bridge, and the crypt to Jandice:
            // thirty nine of these four between z 104 and 105 in a forty by thirty yard hall, and
            // thirty three more in the crypt. Most wander three to five yards from their spawns.
            // All undead, so Shackle takes any of them.
            //
            // Risen Aberration first. Non-elite at three quarters health, but Fixate (12021) every
            // seventeen to thirty three seconds puts it on someone other than the tank whatever
            // the threat says, at a damage multiplier of 2.45 and run speed 1.71. School immune
            // mask 124: only physical and holy land, so the casters leave it to the melee (see
            // IsImmuneToMyDamage) and the melee kill it while its fixate is still on a cloth bar.
            NPC_RISEN_ABERRATION,

            // Web Explosion (15474) roots everybody near it, which is what stops the melee walking
            // out of a Cloud of Disease.
            NPC_NECROFIEND,

            // Elite, 2.75 damage at a 1.4 second swing, and Cloud of Disease (17742, on
            // groundHazardSpellIds) under the melee when it dies. Last, so it is the one left for
            // the priest's Shackle until everything above is dead.
            NPC_DISEASED_GHOUL,
        },

        /* creatures */
        {
            {
                NPC_KIRTONOS_THE_HERALD,
                // Curse of Tongues (12889), instant, fifty one percent slower casting on everybody
                // within twenty yards of him (radius index 9).
                /* rangedStandoff */ SCHOLO_TWENTY_YARD_AOE_STANDOFF,
                /* breakSightSpellId */ 0,
                /* anchor */ 0.0f, 0.0f, 0.0f, 0.0f,
                /* burnBelowPercent */ 0.0f,
                /* summonEntries */ {},
                /* healsBelowPercent */ 0.0f,
                /* petHoldFloorPercent */ 0.0f,
                /* keepAreaDamageOff */ false,
                /* interruptEveryHeal */ false,
                /* healerStandoff */ 0.0f,
                /* anchorTankOnly */ false,
                /* healerSpot */ 0.0f, 0.0f, 0.0f,
                /* frontalConeRange */ SCHOLO_KIRTONOS_CONE_RANGE,
                // Dominate Mind (14515) on his victim, a two second cast, first at thirty four to
                // forty eight seconds and every forty four to forty eight after. Mechanic 1 and a
                // magic dispel, so it is interrupted first, removed by Tremor second and dispelled
                // third. Its level cap reaches seventy five at his level, so it takes anybody.
                /* wantsTremorTotem */ true,
                // And while it holds he turns to whoever is next on his threat list.
                /* offTankSecondOnThreat */ true,
            },
            {
                NPC_DEATH_KNIGHT_DARKREAVER,
                // Blood Leech (22644), health drained from everybody within ten yards of him.
                /* rangedStandoff */ SCHOLO_TEN_YARD_AOE_STANDOFF,
                /* breakSightSpellId */ 0,
                /* anchor */ 0.0f, 0.0f, 0.0f, 0.0f,
                /* burnBelowPercent */ 0.0f,
                /* summonEntries */ {},
                /* healsBelowPercent */ 0.0f,
                /* petHoldFloorPercent */ 0.0f,
                /* keepAreaDamageOff */ false,
                /* interruptEveryHeal */ false,
                /* healerStandoff */ 0.0f,
                /* anchorTankOnly */ false,
                /* healerSpot */ 0.0f, 0.0f, 0.0f,
                // Cleave (15284).
                /* frontalConeRange */ 8.0f,
                // Dominate Mind (7645), a two second cast, mechanic 1 and a magic dispel: the same
                // three answers as Kirtonos's.
                /* wantsTremorTotem */ true,
                /* offTankSecondOnThreat */ true,
            },
            {
                NPC_RAS_FROSTWHISPER,
                // Frostbolt Volley (8398), a two second cast over twenty yards, every fifteen
                // seconds, and Chill Nova (18099), a ten yard knockback, every fourteen.
                /* rangedStandoff */ SCHOLO_TWENTY_YARD_AOE_STANDOFF,
                /* breakSightSpellId */ 0,
                /* anchor */ 0.0f, 0.0f, 0.0f, 0.0f,
                /* burnBelowPercent */ 0.0f,
                /* summonEntries */ {},
                /* healsBelowPercent */ 0.0f,
                /* petHoldFloorPercent */ 0.0f,
                /* keepAreaDamageOff */ false,
                /* interruptEveryHeal */ false,
                /* healerStandoff */ 0.0f,
                /* anchorTankOnly */ false,
                /* healerSpot */ 0.0f, 0.0f, 0.0f,
                /* frontalConeRange */ 0.0f,
                // Fear (26070), a one and a half second cast reaching forty five yards (radius
                // index 11), so no standoff clears it. Every thirty seconds from forty five in.
                /* wantsTremorTotem */ true,
                /* offTankSecondOnThreat */ false,
                /* spareControlClass */ 0,
                // Every damaging spell he has is frost.
                /* wantedTotems */ DT_TOTEM_FROST_RESISTANCE,
            },
            {
                NPC_LADY_ILLUCIA_BAROV,
                // Shadow Shock (20603), instant, seven hundred and thirty nine shadow to everybody
                // within twenty yards of her every twelve seconds.
                /* rangedStandoff */ SCHOLO_TWENTY_YARD_AOE_STANDOFF,
                /* breakSightSpellId */ 0,
                /* anchor */ 0.0f, 0.0f, 0.0f, 0.0f,
                /* burnBelowPercent */ 0.0f,
                /* summonEntries */ {},
                /* healsBelowPercent */ 0.0f,
                /* petHoldFloorPercent */ 0.0f,
                /* keepAreaDamageOff */ false,
                /* interruptEveryHeal */ false,
                /* healerStandoff */ 0.0f,
                /* anchorTankOnly */ false,
                /* healerSpot */ 0.0f, 0.0f, 0.0f,
                /* frontalConeRange */ 0.0f,
                // Fear (6215) on her victim every thirty seconds. She is immune to interrupts
                // (mechanic immune mask 650854363 carries 0x02000000), so the totem is the answer.
                /* wantsTremorTotem */ true,
            },
            {
                NPC_LORD_ALEXEI_BAROV,
                // Veil of Shadow (17820), a one and a half second cast round him (radius index
                // 14): seventy five percent off healing taken, and a curse.
                /* rangedStandoff */ SCHOLO_TEN_YARD_AOE_STANDOFF,
                /* breakSightSpellId */ 0,
                /* anchor */ 0.0f, 0.0f, 0.0f, 0.0f,
                /* burnBelowPercent */ 0.0f,
                /* summonEntries */ {},
                /* healsBelowPercent */ 0.0f,
                /* petHoldFloorPercent */ 0.0f,
                /* keepAreaDamageOff */ false,
                /* interruptEveryHeal */ false,
                // Unholy Aura, Baron Rivendare's, thirty yards. See STRAT_UNHOLY_AURA_STANDOFF.
                /* healerStandoff */ SCHOLO_UNHOLY_AURA_STANDOFF,
            },
            {
                NPC_INSTRUCTOR_MALICIA,
                // Call of the Grave (17831) round her, five yards (radius index 8).
                /* rangedStandoff */ SCHOLO_FIVE_YARD_AOE_STANDOFF,
                /* breakSightSpellId */ 0,
                /* anchor */ 0.0f, 0.0f, 0.0f, 0.0f,
                /* burnBelowPercent */ 0.0f,
                /* summonEntries */ {},
                // Her heals run on timers from the pull, not on her health: Flash Heal (10917, a
                // second and a half) three times five seconds apart from twenty two seconds in and
                // every thirty after, Healing Touch (9889, three and a half) every thirty from
                // twenty five. Renew (10929) is instant, so it cannot be interrupted at all.
                /* healsBelowPercent */ 100.0f,
                /* petHoldFloorPercent */ 0.0f,
                /* keepAreaDamageOff */ false,
                /* interruptEveryHeal */ true,
            },
            {
                NPC_LOREKEEPER_POLKELT,
                // Corrosive Acid (8245), a one and a half second cast round him, five yards.
                /* rangedStandoff */ SCHOLO_FIVE_YARD_AOE_STANDOFF,
                /* breakSightSpellId */ 0,
                /* anchor */ 0.0f, 0.0f, 0.0f, 0.0f,
                /* burnBelowPercent */ 0.0f,
                /* summonEntries */ {},
                /* healsBelowPercent */ 0.0f,
                /* petHoldFloorPercent */ 0.0f,
                /* keepAreaDamageOff */ false,
                /* interruptEveryHeal */ false,
                /* healerStandoff */ 0.0f,
                /* anchorTankOnly */ false,
                /* healerSpot */ 0.0f, 0.0f, 0.0f,
                /* frontalConeRange */ 0.0f,
                /* wantsTremorTotem */ false,
                /* offTankSecondOnThreat */ false,
                /* spareControlClass */ 0,
                // Volatile Infection and Corrosive Acid are both nature.
                /* wantedTotems */ DT_TOTEM_NATURE_RESISTANCE,
            },
            {
                NPC_DOCTOR_THEOLEN_KRASTINOV,
                /* rangedStandoff */ 0.0f,
                /* breakSightSpellId */ 0,
                /* anchor */ 0.0f, 0.0f, 0.0f, 0.0f,
                /* burnBelowPercent */ 0.0f,
                /* summonEntries */ {},
                /* healsBelowPercent */ 0.0f,
                /* petHoldFloorPercent */ 0.0f,
                /* keepAreaDamageOff */ false,
                /* interruptEveryHeal */ false,
                /* healerStandoff */ 0.0f,
                /* anchorTankOnly */ false,
                /* healerSpot */ 0.0f, 0.0f, 0.0f,
                /* frontalConeRange */ 0.0f,
                /* wantsTremorTotem */ false,
                // Backhand (18103) on his victim every ten seconds: a stun, and the script takes
                // all of that member's threat with it. He turns to whoever is second each time.
                /* offTankSecondOnThreat */ true,
            },
            {
                NPC_THE_RAVENIAN,
                // Trample (15550), everybody within ten yards, every ten seconds.
                /* rangedStandoff */ SCHOLO_TEN_YARD_AOE_STANDOFF,
                /* breakSightSpellId */ 0,
                /* anchor */ 0.0f, 0.0f, 0.0f, 0.0f,
                /* burnBelowPercent */ 0.0f,
                /* summonEntries */ {},
                /* healsBelowPercent */ 0.0f,
                /* petHoldFloorPercent */ 0.0f,
                /* keepAreaDamageOff */ false,
                /* interruptEveryHeal */ false,
                /* healerStandoff */ 0.0f,
                /* anchorTankOnly */ false,
                /* healerSpot */ 0.0f, 0.0f, 0.0f,
                // Cleave (20691) every seven seconds and Sundering Cleave (25174) every twenty.
                /* frontalConeRange */ 8.0f,
            },
            {
                NPC_RATTLEGORE,
                // War Stomp (16727), a five yard stun round him.
                /* rangedStandoff */ SCHOLO_FIVE_YARD_AOE_STANDOFF,
                /* breakSightSpellId */ 0,
                /* anchor */ 0.0f, 0.0f, 0.0f, 0.0f,
            },
            {
                NPC_JANDICE_BAROV,
                // Curse of Blood (16098), a two second cast, more damage taken by everybody within
                // ten yards of her.
                //
                // Her illusions are on ignoreEntries below. Every twenty five seconds she vanishes
                // for three, cuts her victim's threat by ninety nine percent and sends ten of them
                // at random members; they are immune to magic damage, and all ten despawn the
                // moment she has taken five hundred damage after reappearing. So the answer is her.
                /* rangedStandoff */ SCHOLO_TEN_YARD_AOE_STANDOFF,
                /* breakSightSpellId */ 0,
                /* anchor */ 0.0f, 0.0f, 0.0f, 0.0f,
                /* burnBelowPercent */ 0.0f,
                /* summonEntries */ {},
                /* healsBelowPercent */ 0.0f,
                /* petHoldFloorPercent */ 0.0f,
                /* keepAreaDamageOff */ false,
                /* interruptEveryHeal */ false,
                /* healerStandoff */ 0.0f,
                /* anchorTankOnly */ false,
                /* healerSpot */ 0.0f, 0.0f, 0.0f,
                /* frontalConeRange */ 0.0f,
                /* wantsTremorTotem */ false,
                // The threat cut, every twenty five seconds.
                /* offTankSecondOnThreat */ true,
            },
            {
                NPC_VECTUS,
                // Blast Wave (16046), ten yards round him, every twelve seconds. His Flamestrike
                // is on groundHazardSpellIds below.
                /* rangedStandoff */ SCHOLO_TEN_YARD_AOE_STANDOFF,
                /* breakSightSpellId */ 0,
                /* anchor */ 0.0f, 0.0f, 0.0f, 0.0f,
                /* burnBelowPercent */ 0.0f,
                /* summonEntries */ {},
                /* healsBelowPercent */ 0.0f,
                /* petHoldFloorPercent */ 0.0f,
                /* keepAreaDamageOff */ false,
                /* interruptEveryHeal */ false,
                /* healerStandoff */ 0.0f,
                /* anchorTankOnly */ false,
                /* healerSpot */ 0.0f, 0.0f, 0.0f,
                /* frontalConeRange */ 0.0f,
                /* wantsTremorTotem */ false,
                /* offTankSecondOnThreat */ false,
                /* spareControlClass */ 0,
                /* wantedTotems */ DT_TOTEM_FIRE_RESISTANCE,
            },
            {
                NPC_MARDUK_BLACKPOOL,
                /* rangedStandoff */ 0.0f,
                /* breakSightSpellId */ 0,
                /* anchor */ 0.0f, 0.0f, 0.0f, 0.0f,
                /* burnBelowPercent */ 0.0f,
                /* summonEntries */ {},
                /* healsBelowPercent */ 0.0f,
                /* petHoldFloorPercent */ 0.0f,
                /* keepAreaDamageOff */ false,
                /* interruptEveryHeal */ false,
                /* healerStandoff */ 0.0f,
                /* anchorTankOnly */ false,
                /* healerSpot */ 0.0f, 0.0f, 0.0f,
                // Cleave (15754). His Shadow Bolt Volley reaches thirty yards and is instant, so
                // there is nowhere to stand for it.
                /* frontalConeRange */ 8.0f,
            },
            {
                NPC_KORMOK,
                /* rangedStandoff */ 0.0f,
                /* breakSightSpellId */ 0,
                /* anchor */ 0.0f, 0.0f, 0.0f, 0.0f,
                // Not gated: he does not heal, so nothing is undone by turning for an add. Summon
                // Bone Minion (27690) is on his spell list; two Bone Mages at fifty percent and two
                // more at twenty five come from EventAI.
                /* burnBelowPercent */ 0.0f,
                /* summonEntries */ { NPC_BONE_MAGE, NPC_BONE_MINION },
            },
            {
                NPC_BONE_MAGE,
                // Frost Nova (15063) and Blast Wave (17145), both ten yards round it.
                /* rangedStandoff */ SCHOLO_TEN_YARD_AOE_STANDOFF,
                /* breakSightSpellId */ 0,
                /* anchor */ 0.0f, 0.0f, 0.0f, 0.0f,
            },

            // Trash with an area effect on a repeat.
            {
                // Consuming Shadows (17715), an aura pulsing 17716: five hundred shadow to
                // everybody within five yards, every tick.
                NPC_RISEN_BONEWARDER,
                SCHOLO_FIVE_YARD_AOE_STANDOFF, 0, 0.0f, 0.0f, 0.0f, 0.0f,
            },
            {
                // Thunderclap (15588), ten yards.
                NPC_RISEN_WARRIOR,
                SCHOLO_TEN_YARD_AOE_STANDOFF, 0, 0.0f, 0.0f, 0.0f, 0.0f,
            },
            {
                // Blast Wave (17145), ten yards, and Arcane Blast's knockback.
                NPC_SCHOLOMANCE_HANDLER,
                SCHOLO_TEN_YARD_AOE_STANDOFF, 0, 0.0f, 0.0f, 0.0f, 0.0f,
            },
            {
                NPC_RISEN_CONSTRUCT,
                /* rangedStandoff */ 0.0f,
                /* breakSightSpellId */ 0,
                /* anchor */ 0.0f, 0.0f, 0.0f, 0.0f,
                /* burnBelowPercent */ 0.0f,
                /* summonEntries */ {},
                /* healsBelowPercent */ 0.0f,
                /* petHoldFloorPercent */ 0.0f,
                /* keepAreaDamageOff */ false,
                /* interruptEveryHeal */ false,
                /* healerStandoff */ 0.0f,
                /* anchorTankOnly */ false,
                /* healerSpot */ 0.0f, 0.0f, 0.0f,
                // Arcing Smash (16169), a cone down its facing (implicit target 24).
                /* frontalConeRange */ 10.0f,
            },
            {
                NPC_SCHOLOMANCE_ADEPT,
                /* rangedStandoff */ 0.0f,
                /* breakSightSpellId */ 0,
                /* anchor */ 0.0f, 0.0f, 0.0f, 0.0f,
                /* burnBelowPercent */ 0.0f,
                /* summonEntries */ {},
                /* healsBelowPercent */ 0.0f,
                /* petHoldFloorPercent */ 0.0f,
                /* keepAreaDamageOff */ false,
                /* interruptEveryHeal */ false,
                /* healerStandoff */ 0.0f,
                /* anchorTankOnly */ false,
                /* healerSpot */ 0.0f, 0.0f, 0.0f,
                // Cone of Cold (15244), ten yards down its facing.
                /* frontalConeRange */ 12.0f,
            },
        },

        // None measured. The Chamber of Summoning shuts its gate (175570) when Kirtonos is called,
        // which is the case gatherStragglers exists for, but the room has not been walked with
        // `.harness ground` and an unmeasured radius is not written here.
        /* holdLines */ {},

        /* ignoreEntries */ { NPC_ILLUSION_OF_JANDICE_BAROV },

        /* groundHazardSpellIds */
        {
            SPELL_SCHOLO_FLAMESTRIKE_VECTUS, SPELL_SCHOLO_FLAMESTRIKE_BONE_MAGE,
            SPELL_SCHOLO_CLOUD_OF_DISEASE,
        },

        /* interceptEntries */ {},
        /* interceptSparesTank */ false,
        /* neverControlEntries */ {},
        /* trapEntries */ {},

        // Ten yards of splash, two of margin, until the healer has cured it.
        /* spreadAuras */ { { SPELL_SCHOLO_VOLATILE_INFECTION, 12.0f } },

        /* stealthedEntries */ {},

        // Kirtonos's EventAI 1050602 sets the encounter to FAIL on evade, and he is unsummoned.
        /* evadeFailEntries */ { NPC_KIRTONOS_THE_HERALD },

        /* wantedTotems */ 0,

        // Gandling's Shadow Portal summons. See selfDefenceOnlyEntries.
        /* selfDefenceOnlyEntries */ { NPC_RISEN_GUARDIAN },
    },

    {
        MAP_ONYXIAS_LAIR,
        "Onyxia's Lair",

        // Not for the warders. Bellowing Roar (18431) is aura 7, mechanic 5, dispel 0, radius
        // index 12 (100 yards, the whole room). A map-wide Tremor would give up Strength of Earth
        // on the way in. The creature flag below covers the fight and nothing else.
        /* wantsTremorTotem */ false,

        /* escortNpcEntries */ {},
        /* escortGuardRadius */ 0.0f,

        // Warders are. Fire Nova (20203) is an instant 20 yard blast. One that is
        // actually in the fight is killed before anyone goes back to her. Melee
        // still wait out its first nova. Her aggro used to respawn every dead
        // warder within 200 yards; that is gone, so a cleared tunnel stays cleared.
        // Whelps are not in this list. Phase 3 summons one every one to ten seconds for the
        // rest of the fight, and a focus entry would pin every damage dealer on that trickle.
        // The offtank picks them up. Phase 2 switches ranged onto a loose one from
        // UpdateOnyxiaFight, which can tell the air phase from the ground. A table cannot.
        /* focusFirst */ { NPC_ONYXIAN_WARDER },

        /* creatures */
        {
            {
                NPC_ONYXIA,
                // Wing Buffet (18500) is a 20 yard front cone. 28 keeps a caster outside that even
                // if they drift toward her front. Melee and tanks do not use this: GetTacticalStandoff
                // returns 0 for both, and their place is the side of the hitbox, not a standoff.
                /* rangedStandoff */ 28.0f,
                /* breakSightSpellId */ 0,
                // No anchor. Her spot is the north rim. Whenever she is not standing there the
                // main tank goes to that rim and she follows. See OnyxiaStepTankNorth.
                /* anchor */ 0.0f, 0.0f, 0.0f, 0.0f,
                /* burnBelowPercent */ 0.0f,
                /* summonEntries */ {},
                /* healsBelowPercent */ 0.0f,
                /* petHoldFloorPercent */ 0.0f,
                /* keepAreaDamageOff */ false,
                /* interruptEveryHeal */ false,
                // Inside heal range of a tank standing on her north side, and inside the 45 yards
                // at which a shaman still counts her as this fight for Tremor.
                /* healerStandoff */ 32.0f,
                /* anchorTankOnly */ false,
                /* healerSpot */ 0.0f, 0.0f, 0.0f,
                // Flame Breath (18435), radius index 11, 45 yards, spell_cone +120. The tank still
                // needs the number. Damage dealers do not take the generic "step to facing + pi"
                // exit: that point is the middle of Tail Sweep. UpdateOnyxiaFight owns their feet,
                // and StayOutOfFrontalCone skips her.
                /* frontalConeRange */ 45.0f,
                // Bellowing Roar, above. Not a dispel: the dispel field is 0.
                /* wantsTremorTotem */ true,
                // Knock Away (19633) drops the target's threat by 25 percent and hits whoever she
                // is on. A second tank sitting on her threat becomes that target the first time it
                // lands, she turns, and the breath goes across the raid. Offtanks take whelps.
                /* offTankSecondOnThreat */ false,
                /* spareControlClass */ 0,
                // Flame Breath, Fireball (18392), the deep-breath links and Heated Ground are
                // school 2, and so is Engulfing Flames (20019), which a spell_effect_mod row makes
                // Fireball trigger. See UpdateOnyxiaFight. The spell the script names
                // SPELL_DEEPBREATH (23461) is not cast.
                //
                // Fire Resistance is the water totem, so it replaces Mana Spring for the parties
                // that eat the fire. On the ground the breath is the front cone and that is the
                // tank's party. In the air, Fireball walks the raid and every party wants it;
                // that promotion is a phase, which this mask cannot say, and the shaman reads it
                // off her hover aura. Bellowing Roar stays a raid totem (the radius is the room)
                // and is likewise only phase 3.
                /* wantedTotems */ DT_TOTEM_FIRE_RESISTANCE,
                /* tankPartyTotems */ DT_TOTEM_FIRE_RESISTANCE,
                /* tremorForTankParty */ false,
            },
            {
                NPC_ONYXIAN_WARDER,
                // Fire Nova (20203), instant, 20 yards, every 12 seconds, centred on the warder.
                // Casters and healers hold outside it; melee and tanks are exempt as above, and the
                // tank is what walks the warder off the group. See PullWarderClearOfGroup.
                /* rangedStandoff */ 22.0f,
                /* breakSightSpellId */ 0,
                /* anchor */ 0.0f, 0.0f, 0.0f, 0.0f,
                /* burnBelowPercent */ 0.0f,
                /* summonEntries */ {},
            },
        },

        // The platform, from the script's own coordinates, not from a diagram.
        //
        // Centre (-28, -215) sits between the north and south air waypoints. 46 yards reaches the
        // whelp spawns (-30, -254) and (-30, -177) and does not reach the evade line at her X of
        // -95. minZ -90.5 is the platform: the heated-ground pits are -92 to -96, so a chase that
        // steps into one is refused. maxZ -80 is the ceiling: phase 2 flies at about -65, and a
        // melee bot must not follow her off the floor. recoverRadius 70 brings back a fear that
        // ran toward the tunnel.
        /* holdLines */
        {
            { -28.0f, -215.0f, -88.0f, 46.0f, -90.5f, 70.0f, false, -80.0f },
        },

        /* ignoreEntries */ {},

        // Heated Ground, east chain 22191 and west chain 22197, and every link through 22202.
        // Cast when a deep breath starts, into the pits, not as a pulse across the platform.
        // Lava Fissures are not in trapEntries. Their template radius is 0, and
        // DungeonTrapField skips those, so listing them would do nothing. Phase 3 steps
        // off the spawned objects themselves. See OnyxiaStepOffFissure.
        /* groundHazardSpellIds */
        {
            22191, 22192, 22193, 22194, 22195, 22196,
            22197, 22198, 22199, 22200, 22201, 22202,
        },

        /* interceptEntries */ {},
        /* interceptSparesTank */ false,

        // A fear on a whelp walks it into the eggs. They are killed, not controlled.
        /* neverControlEntries */ { NPC_ONYXIAN_WHELP },
    },

    // The open world of the Eastern Kingdoms, for its world boss and nothing else. Every field but
    // the creature list is empty, so the rest of the continent behaves as it did with no entry:
    // the code that reads m_tactics finds nothing to apply anywhere but next to Kazzak. His other
    // rules -- no pets or totems, the dispels, Shadow Protection -- are keyed on his entry and
    // spells, not on this entry; see IsMinionKillHealer and the functions after it.
    EasternKingdomsTactics(),

    // Zul'Gurub and the open world of Kalimdor, each assembled from per-encounter functions; see
    // ZulGurubTactics and KalimdorTactics.
    ZulGurubTactics(),
    KalimdorTactics(),
};

// Raids with nothing written down for them yet but the resistances their fights call for. Every
// creature's want was read off the school of its damaging spells in spell_template (2 fire,
// 3 nature, 4 frost), from the spell ids its script names -- none of these bosses has a spell list.
// No map-wide want on any of them: their trash is mixed, and a boss entry swaps the totem in for
// exactly the fight that needs it.
//
// Onyxia is not here. She has a full entry in g_dungeonTactics, and GetTotemTactics prefers that
// the moment one exists. A second copy in this list would be a second source of truth.
DungeonTactics MakeTotemOnlyTactics(uint32 mapId, char const* name,
                                    std::vector<DungeonCreatureTactic> creatures)
{
    DungeonTactics tactics = {};
    tactics.mapId = mapId;
    tactics.name = name;
    tactics.creatures = std::move(creatures);
    return tactics;
}

DungeonTactics const g_totemOnlyTactics[] =
{
    // Vaelastrasz's Flame Breath, Fire Nova and Burning Adrenaline; Firemaw's Flame Buffet, a
    // raid-wide stacking fire debuff; and the three drakes' Shadow Flame, which for all its name is
    // school 2.
    MakeTotemOnlyTactics(MAP_BLACKWING_LAIR, "Blackwing Lair",
    {
        TotemTactic(NPC_VAELASTRASZ, DT_TOTEM_FIRE_RESISTANCE),
        TotemTactic(NPC_FIREMAW, DT_TOTEM_FIRE_RESISTANCE),
        TotemTactic(NPC_EBONROC, DT_TOTEM_FIRE_RESISTANCE),
        TotemTactic(NPC_FLAMEGOR, DT_TOTEM_FIRE_RESISTANCE),
    }),

    // Nature throughout: Lord Kri's Toxic Volley, Viscidus's Poison Bolt Volley and Toxin,
    // Huhuran's Acid Spit and Noxious Poison, Ouro's Sand Blast and Quake.
    MakeTotemOnlyTactics(MAP_AHN_QIRAJ_TEMPLE, "Temple of Ahn'Qiraj",
    {
        TotemTactic(NPC_LORD_KRI, DT_TOTEM_NATURE_RESISTANCE),
        TotemTactic(NPC_VISCIDUS, DT_TOTEM_NATURE_RESISTANCE),
        TotemTactic(NPC_PRINCESS_HUHURAN, DT_TOTEM_NATURE_RESISTANCE),
        TotemTactic(NPC_OURO, DT_TOTEM_NATURE_RESISTANCE),
    }),

    // Sapphiron's Frost Breath, Icebolt and Chill and Kel'Thuzad's Frostbolts are frost. The
    // nature fights are Maexxna's Poison Shock and Web Spray, Grobbulus's Slime Spray and Poison,
    // Thaddius's Chain Lightning and charges, Heigan's Eruption and Plague Cloud -- school 3, not
    // fire, whatever an eruption sounds like -- and Faerlina's Poison Bolt Volley, whose Rain of
    // Fire beside it takes the water slot. Thane Korth'azz's Meteor is the Horsemen's fire.
    MakeTotemOnlyTactics(MAP_NAXXRAMAS, "Naxxramas",
    {
        TotemTactic(NPC_SAPPHIRON, DT_TOTEM_FROST_RESISTANCE),
        TotemTactic(NPC_KELTHUZAD, DT_TOTEM_FROST_RESISTANCE),
        TotemTactic(NPC_MAEXXNA, DT_TOTEM_NATURE_RESISTANCE),
        TotemTactic(NPC_GROBBULUS, DT_TOTEM_NATURE_RESISTANCE),
        TotemTactic(NPC_THADDIUS, DT_TOTEM_NATURE_RESISTANCE),
        TotemTactic(NPC_HEIGAN_THE_UNCLEAN, DT_TOTEM_NATURE_RESISTANCE),
        TotemTactic(NPC_GRAND_WIDOW_FAERLINA, DT_TOTEM_NATURE_RESISTANCE | DT_TOTEM_FIRE_RESISTANCE),
        TotemTactic(NPC_THANE_KORTHAZZ, DT_TOTEM_FIRE_RESISTANCE),
    }),
};

} // namespace

bool DungeonTactics::GetFightAnchor(uint32 creatureEntry, float& x, float& y, float& z,
                                    float& radius) const
{
    for (auto const& tactic : creatures)
    {
        if (tactic.creatureEntry != creatureEntry || tactic.anchorRadius <= 0.0f)
            continue;

        x = tactic.anchorX;
        y = tactic.anchorY;
        z = tactic.anchorZ;
        radius = tactic.anchorRadius;
        return true;
    }

    return false;
}

bool DungeonTactics::IsAnchorTankOnly(uint32 creatureEntry) const
{
    for (auto const& tactic : creatures)
        if (tactic.creatureEntry == creatureEntry)
            return tactic.anchorTankOnly;

    return false;
}

bool DungeonTactics::GetHealerSpot(uint32 creatureEntry, float& x, float& y, float& z) const
{
    for (auto const& tactic : creatures)
    {
        if (tactic.creatureEntry != creatureEntry)
            continue;

        if (tactic.healerSpotX == 0.0f && tactic.healerSpotY == 0.0f && tactic.healerSpotZ == 0.0f)
            return false;

        x = tactic.healerSpotX;
        y = tactic.healerSpotY;
        z = tactic.healerSpotZ;
        return true;
    }

    return false;
}

bool DungeonTactics::IsInterceptEntry(uint32 creatureEntry) const
{
    for (uint32 entry : interceptEntries)
        if (entry == creatureEntry)
            return true;

    return false;
}

float DungeonTactics::GetRangedStandoff(uint32 creatureEntry) const
{
    for (auto const& tactic : creatures)
        if (tactic.creatureEntry == creatureEntry)
            return tactic.rangedStandoff;

    return 0.0f;
}

float DungeonTactics::GetHealerStandoff(uint32 creatureEntry) const
{
    for (auto const& tactic : creatures)
        if (tactic.creatureEntry == creatureEntry)
            return tactic.healerStandoff;

    return 0.0f;
}

bool DungeonTactics::IsNeverControlled(uint32 creatureEntry) const
{
    for (uint32 entry : neverControlEntries)
        if (entry == creatureEntry)
            return true;

    return false;
}

uint32 DungeonTactics::GetBreakSightSpell(uint32 creatureEntry) const
{
    for (auto const& tactic : creatures)
        if (tactic.creatureEntry == creatureEntry)
            return tactic.breakSightSpellId;

    return 0;
}

bool DungeonTactics::IsFocusFirst(uint32 creatureEntry) const
{
    for (uint32 entry : focusFirst)
        if (entry == creatureEntry)
            return true;

    return false;
}

uint32 DungeonTactics::GetFocusRank(uint32 creatureEntry) const
{
    for (size_t i = 0; i < focusFirst.size(); ++i)
        if (focusFirst[i] == creatureEntry)
            return uint32(i) + 1;

    return 0;
}

bool DungeonTactics::IsEscortNpc(uint32 creatureEntry) const
{
    for (uint32 entry : escortNpcEntries)
        if (entry == creatureEntry)
            return true;

    return false;
}

DungeonHoldLine const* DungeonTactics::GetHoldLineAt(float x, float y, float z) const
{
    for (auto const& line : holdLines)
    {
        if (z < line.minZ)
            continue;

        if (line.maxZ != 0.0f && z > line.maxZ)
            continue;

        float const dx = x - line.x;
        float const dy = y - line.y;
        if ((dx * dx + dy * dy) > (line.radius * line.radius))
            continue;

        return &line;
    }

    return nullptr;
}

uint32 DungeonTactics::GetEscortRank(uint32 creatureEntry) const
{
    for (size_t i = 0; i < escortNpcEntries.size(); ++i)
        if (escortNpcEntries[i] == creatureEntry)
            return uint32(i) + 1;

    return 0;
}

DungeonHoldLine const* DungeonTactics::GetHoldLineToRecover(float x, float y, float z) const
{
    // Inside one already, so there is nothing to recover from. Asked first rather than folded into
    // the loop below, because a position can be inside one zone and within recovery range of
    // another, and walking a bot out of ground it is correctly holding would be the worst possible
    // reading of a rule whose whole purpose is to keep it there.
    if (GetHoldLineAt(x, y, z))
        return nullptr;

    for (auto const& line : holdLines)
    {
        if (line.recoverRadius <= 0.0f)
            continue;

        float const dx = x - line.x;
        float const dy = y - line.y;
        float const dz = z - line.z;
        if ((dx * dx + dy * dy + dz * dz) > (line.recoverRadius * line.recoverRadius))
            continue;

        return &line;
    }

    return nullptr;
}

DungeonTactics const* GetDungeonTactics(uint32 mapId)
{
    for (auto const& tactics : g_dungeonTactics)
        if (tactics.mapId == mapId)
            return &tactics;

    return nullptr;
}

// Flame Imps in Molten Core come in packs of about ten, each a few thousand health, no tank holds
// them all, and every raid kills them with Blizzard, Arcane Explosion and Consecration. They carry
// 186 fire resistance, which is the area spell choice's business rather than this one's. One
// Garr-side pack on 2026-12-19 took nine mages thirty six seconds of single-target Frostbolts,
// because the threat check refused every Blizzard on an imp the tank did not hold.
// Core Hound packs too: area damage is how a pack is brought down evenly, which is what keeps its
// hounds from standing back up.
bool IsFreeAreaDamageTarget(uint32 mapId, uint32 creatureEntry)
{
    // ZG Jeklik: begin
    // Six bats of 5,341 health, one on each of six random raid members.
    if (mapId == MAP_ZUL_GURUB && creatureEntry == NPC_JEKLIK_BLOODSEEKER_BAT)
        return true;
    // ZG Jeklik: end
    // ZG trash: begin
    // Bloodseeker Bats (up to a dozen in a pack), tiger cubs and the Skitterers a Broodwidow
    // leaves: 3,000 to 5,000 health each and more of them than tanks.
    if (mapId == MAP_ZUL_GURUB &&
       (creatureEntry == NPC_ZG_BAT || creatureEntry == NPC_ZG_CUB || creatureEntry == NPC_ZG_SKITTERER))
        return true;
    // ZG trash: end
    // ZG Arlokk: begin
    if (IsStreamedAdd(mapId, creatureEntry))
        return true;
    // ZG Arlokk: end
    // ZG Edge of Madness: begin
    if (IsSplitKillAdd(mapId, creatureEntry))
        return true;
    // ZG Edge of Madness: end
    // ZG Mar'li: begin
    // Six thousand health, up to four at a time, on random players: no tank holds them.
    if (mapId == MAP_ZUL_GURUB && creatureEntry == NPC_SPAWN_OF_MARLI)
        return true;
    // ZG Mar'li: end
    return mapId == MAP_MOLTEN_CORE && (creatureEntry == NPC_FLAME_IMP || creatureEntry == NPC_CORE_HOUND);
}

// ZG Arlokk: begin
// mob_prowlerAI::UpdateAI: every two seconds a Prowler's threat on its victim goes to zero and it
// attacks the player with her Mark again, so a taunt or a shout on one lasts two seconds and the
// tank that spent it has nothing left for her Gouge or her return from Vanish. Era raids killed
// them with area damage where they arrived: a third of all the raid's damage went into them, and
// the median Prowler lived 5.8 seconds.
bool IsStreamedAdd(uint32 mapId, uint32 creatureEntry)
{
    return mapId == MAP_ZUL_GURUB && creatureEntry == NPC_ZG_ZULIAN_PROWLER;
}

bool HasStreamedAdds(uint32 mapId)
{
    return mapId == MAP_ZUL_GURUB;
}

bool IsThreatCutBoss(uint32 mapId, uint32 creatureEntry)
{
    // Renataki halves his victim's threat every seven to twenty seconds and turns on somebody else.
    return mapId == MAP_ZUL_GURUB && (creatureEntry == NPC_ZG_ARLOKK || creatureEntry == NPC_RENATAKI);
}
// ZG Arlokk: end

bool IsKilledTogetherPack(uint32 mapId, uint32 creatureEntry)
{
    // ZG Thekal: begin
    // Thekal and his two zealots, in both forms. Brought to one health point each lies down, and
    // once more than ten seconds have passed since the last of them did, one still standing raises
    // one at full (creature_ai_events 1450904, 1134704, 1134804; condition 2 of
    // instance_zulgurub.cpp). With all three down he stands up as a tiger. Levelled, the last two
    // are inside ten percent when the first goes down, four seconds of the raid's damage each.
    if (mapId == MAP_ZUL_GURUB && IsThekalPack(creatureEntry))
        return true;
    // ZG Thekal: end
    return mapId == MAP_MOLTEN_CORE && creatureEntry == NPC_CORE_HOUND;
}

// ZG Thekal: begin
bool IsKilledBeforePack(uint32 mapId, uint32 creatureEntry)
{
    return mapId == MAP_ZUL_GURUB &&
           (creatureEntry == NPC_THEKAL_PULL_TIGER || creatureEntry == NPC_THEKAL_GUARDIAN);
}
// ZG Thekal: end

DungeonAddHold GetAddHoldStyle(uint32 mapId, uint32 creatureEntry)
{
    // ZG Thekal: begin
    // The main tank on Thekal, another tank on each zealot, piled on him so that a cleave and the
    // melee's switches between the three cost no walking. His summoned guardians the same way.
    // Not the two tigers of the pull: the entry is ordinary trash everywhere else.
    if (mapId == MAP_ZUL_GURUB && (creatureEntry == NPC_THEKAL_LORKHAN || creatureEntry == NPC_THEKAL_ZATH ||
        creatureEntry == NPC_THEKAL_GUARDIAN))
        return DT_ADD_HOLD_SPREAD;
    // ZG Thekal: end
    // ZG trash: begin
    // Packs of four to ten elites that hit for 1,000 and more: one to each off-tank and shield
    // carrier, the kill target to the main tank, as in Molten Core below. The Berserker is left
    // out, because a second tank belongs on him with the first (offTankSecondOnThreat).
    if (mapId == MAP_ZUL_GURUB)
    {
        switch (creatureEntry)
        {
            case NPC_ZG_SHADOWCASTER:
            case NPC_ZG_SHADOW_HUNTER:
            case NPC_ZG_BLOOD_PRIEST:
            case NPC_ZG_AXE_THROWER:
            case NPC_ZG_HEADHUNTER:
            case NPC_ZG_BLOOD_DRINKER:
            case NPC_ZG_CHAMPION:
            case NPC_ZG_SON_OF_HAKKAR:
            case NPC_ZG_SOULFLAYER:
            case NPC_ZG_TIGER:
            case NPC_ZG_PANTHER:
            case NPC_ZG_BROODWIDOW:
            case NPC_ZG_SERPENT:
            case NPC_ZG_ADDER:
            case NPC_ZG_HAKKARI_PRIEST:
            case NPC_ZG_WITCH_DOCTOR:
            case NPC_ZG_VENOMBROOD:
            case NPC_ZG_BAT_RIDER:
            case NPC_ZG_RAPTOR:
            case NPC_ZG_WITHERED_MISTRESS:
            case NPC_ZG_ATALAI_MISTRESS:
            case NPC_ZG_VOODOO_SLAVE:
            case NPC_ZG_MAD_SERVANT:
            case NPC_ZG_MAD_VOIDWALKER:
                return DT_ADD_HOLD_TANKS;
            default:
                break;
        }
    }
    // ZG trash: end
    // ZG Venoxis: begin
    // His four Razzashi Cobras, one warrior each and the main tank on him, as Sulfuron's priests.
    if (mapId == MAP_ZUL_GURUB && creatureEntry == NPC_ZG_RAZZASHI_COBRA)
        return DT_ADD_HOLD_SPREAD;
    // ZG Venoxis: end
    // ZG Mandokir: begin
    if (mapId == MAP_ZUL_GURUB && creatureEntry == NPC_OHGAN)
        return DT_ADD_HOLD_AWAY;
    // ZG Mandokir: end
    if (mapId != MAP_MOLTEN_CORE)
        return DT_ADD_HOLD_NONE;
    // Ragnaros's Sons of Flame too: each one opens on a random raid member and burns 150 mana every
    // three seconds from everyone within ten yards of it (Lava Shield, 21857/21858), so a
    // warrior takes each one off the casters and walks it to the main tank, who is waiting at his
    // spot for Ragnaros to come back up. Warriors have no mana to burn.
    if (creatureEntry == NPC_CORE_HOUND || creatureEntry == NPC_SON_OF_FLAME)
        return DT_ADD_HOLD_PILE;
    // Sulfuron's priests too: one to each off-tank (or shield-carrying damage warrior), the main
    // tank on Sulfuron, as Era raids take them. Unlike Garr's they die first, held or not
    // (GetKillFirstAddBoss), and none is banished -- they are immune to it.
    // Majordomo's Healers and Elites the same way, one warrior each and Grav on Majordomo, who
    // cannot be killed and is beaten when the eight are dead.
    if (creatureEntry == NPC_FIRESWORN || creatureEntry == NPC_FLAMEWAKER_PRIEST ||
        creatureEntry == NPC_FLAMEWAKER_HEALER || creatureEntry == NPC_FLAMEWAKER_ELITE)
        return DT_ADD_HOLD_SPREAD;
    if (creatureEntry == NPC_CORE_RAGER)
        return DT_ADD_HOLD_AWAY;
    // The elite trash, two to four to a pack. Grav keeps the kill target and each other tank (or
    // shield carrier) takes one of the rest and keeps it, rather than every tank following the
    // focus and leaving Grav under the whole pack: five pulls on 2026-12-23, Grav took nearly
    // every swing of both mobs in three, and died under three of four in the next.
    switch (creatureEntry)
    {
        case NPC_MOLTEN_GIANT:
        case NPC_MOLTEN_DESTROYER:
        case NPC_LAVA_ANNIHILATOR:
        case NPC_FIREWALKER:
        case NPC_FLAMEGUARD:
        case NPC_FIRELORD:
        case NPC_LAVA_ELEMENTAL:
        case NPC_LAVA_REAVER:
        case NPC_LAVA_SURGER:
        case NPC_ANCIENT_CORE_HOUND:
        case NPC_FLAMEWAKER_PROTECTOR:
            return DT_ADD_HOLD_TANKS;
        default:
            return DT_ADD_HOLD_NONE;
    }
}

uint32 GetAddHoldBoss(uint32 mapId, uint32 creatureEntry)
{
    // ZG Thekal: begin
    if (mapId == MAP_ZUL_GURUB && (creatureEntry == NPC_THEKAL_LORKHAN || creatureEntry == NPC_THEKAL_ZATH ||
        creatureEntry == NPC_THEKAL_GUARDIAN))
        return NPC_THEKAL_HIGH_PRIEST;
    // ZG Thekal: end
    // ZG Venoxis: begin
    if (mapId == MAP_ZUL_GURUB && creatureEntry == NPC_ZG_RAZZASHI_COBRA)
        return NPC_ZG_VENOXIS;
    // ZG Venoxis: end
    if (mapId == MAP_MOLTEN_CORE && creatureEntry == NPC_FIRESWORN)
        return NPC_GARR;
    if (mapId == MAP_MOLTEN_CORE && creatureEntry == NPC_FLAMEWAKER_PRIEST)
        return NPC_SULFURON_HARBINGER;
    if (mapId == MAP_MOLTEN_CORE && creatureEntry == NPC_CORE_RAGER)
        return NPC_GOLEMAGG;
    if (mapId == MAP_MOLTEN_CORE && (creatureEntry == NPC_FLAMEWAKER_HEALER || creatureEntry == NPC_FLAMEWAKER_ELITE))
        return NPC_MAJORDOMO_EXECUTUS;
    // ZG Mandokir: begin
    if (mapId == MAP_ZUL_GURUB && creatureEntry == NPC_OHGAN)
        return NPC_MANDOKIR;
    // ZG Mandokir: end
    return 0;
}

// Core Ragers. Golemagg's Trust (20556, boss_golemagg.cpp) buffs every Rager within 30 yards of
// him each second with +500 physical damage and +50% attack speed, so each is held past that; a
// Rager more than 100 yards (2D) from him sends him to evade and resets the fight, so not far
// past it. Forty five keeps both holders inside a healer's forty from the middle of the room.
// Era raids mostly tank them beside Golemagg (3 to 7 yards, 4 of 5 logged kills); one held them
// at 30 to 36. Our tanks have under 6,000 health, which is the case for out of reach.
bool GetAddHoldAwayBand(uint32 mapId, uint32 creatureEntry, float& clear, float& keepWithin)
{
    // ZG Venoxis: begin
    // The cobras, held out of Holy Nova: fifteen yards round him, about 1,000 holy to each of the
    // raid in it and about 2,000 health to each of his side. The melee killing them stand outside
    // it too, and a jump clear of the main tank when Holy Wrath starts on him.
    if (mapId == MAP_ZUL_GURUB && creatureEntry == NPC_ZG_RAZZASHI_COBRA)
    {
        clear = 19.0f;
        keepWithin = 27.0f;
        return true;
    }
    // ZG Venoxis: end
    if (mapId == MAP_MOLTEN_CORE && creatureEntry == NPC_CORE_RAGER)
    {
        clear = 35.0f;
        keepWithin = 45.0f;
        return true;
    }
    // Sulfuron's priests, held out of Hand of Ragnaros (19780): radius index 13, ten yards round
    // him, a two second stun and 300 fire on everyone in it every 11 to 31 seconds. Piled on the
    // main tank beside him, every melee killing a priest stood in it: on 2026-12-26 it landed 179
    // times, 103 of them on melee, against about a dozen in an Era kill. Twenty clears it with the
    // melee round the priest; thirty keeps a healer between them in reach of both.
    if (mapId == MAP_MOLTEN_CORE && creatureEntry == NPC_FLAMEWAKER_PRIEST)
    {
        clear = 20.0f;
        keepWithin = 30.0f;
        return true;
    }
    // Majordomo's Elites, held out of the pile his Healers die in. Each Elite's Blast Wave (20229)
    // reaches ten yards around it; piled, all four landed on every holder and every melee in the
    // pile, and a damage warrior holding an Elite in Defensive Stance has about 4,500 health.
    // Twenty to twenty eight from Majordomo, his adds piled within about thirteen of his centre,
    // so a Blast Wave reaches its own holder and not the pile. The room is walkable at
    // twenty six in every direction (.harness path, 2026-12-22).
    // ZG Mandokir: begin
    // Ohgan, held outside Mandokir's Whirlwind (eight yards) and inside the casters: Mandokir
    // charges the farthest player from eight to forty yards off, and that must not be the tank
    // Ohgan is on.
    if (mapId == MAP_ZUL_GURUB && creatureEntry == NPC_OHGAN)
    {
        clear = 14.0f;
        keepWithin = 22.0f;
        return true;
    }
    // ZG Mandokir: end
    // Majordomo's Elites used to be held in a band twenty to twenty eight yards off him; they now
    // have fixed spots (GetAddHoldSpot), because he moves and the band went with him.
    return false;
}

// Sulfuron's four Flamewaker Priests. Each casts Dark Mending (19775, 2 s, 27,750-32,250) on the
// most injured ally about every six seconds (Era logs), so a raid on the boss with the priests up
// is healed back faster than it hits. An attack order on Sulfuron is the usual pull, and an order
// outranks the focus rule: without this the raid would stay on him the whole fight.
uint32 GetKillFirstAddBoss(uint32 mapId, uint32 creatureEntry)
{
    // ZG Jeklik: begin
    if (mapId == MAP_ZUL_GURUB && creatureEntry == NPC_JEKLIK_BLOODSEEKER_BAT)
        return NPC_JEKLIK;
    // ZG Jeklik: end
    // ZG Mar'li: begin
    if (mapId == MAP_ZUL_GURUB && creatureEntry == NPC_SPAWN_OF_MARLI)
        return NPC_MARLI;
    // ZG Mar'li: end
    // ZG Venoxis: begin
    if (mapId == MAP_ZUL_GURUB && creatureEntry == NPC_ZG_RAZZASHI_COBRA)
        return NPC_ZG_VENOXIS;
    // ZG Venoxis: end
    if (mapId == MAP_MOLTEN_CORE && creatureEntry == NPC_FLAMEWAKER_PRIEST)
        return NPC_SULFURON_HARBINGER;
    // Majordomo cannot be killed (static flag UNKILLABLE, and Aegis of Ragnaros below half); the
    // encounter ends when his eight adds are dead, so an order on him is an order on them.
    if (mapId == MAP_MOLTEN_CORE && (creatureEntry == NPC_FLAMEWAKER_HEALER || creatureEntry == NPC_FLAMEWAKER_ELITE))
        return NPC_MAJORDOMO_EXECUTUS;
    return 0;
}

// Majordomo's four Flamewaker Healers: mechanic_immune_mask 612505567 leaves Polymorph (17) open,
// and the Elites' 646659935 closes it. Every Era kill sheeped two to four of them. Majordomo's
// Immunity (21087) goes onto the survivors once four adds are dead, so with the Healers killed
// first the sheep holds the whole way through.
// Majordomo's room: the coal pit in the middle is a sunken model with a rim, and a creature tanked
// in it cannot be seen from the floor around it. On the third sheep attempt every refused Frostbolt
// and every heal a healer could reach and not see was at something within about thirteen yards of
// the pit's centre. Majordomo and all eight adds spawn twenty to twenty one yards out, on the rim;
// his Teleport is what takes the main tank, and him after it, into the middle.
bool GetHoldKeepOut(uint32 mapId, uint32 creatureEntry, float& x, float& y, float& radius)
{
    if (mapId == MAP_MOLTEN_CORE && (creatureEntry == NPC_FLAMEWAKER_HEALER ||
        creatureEntry == NPC_FLAMEWAKER_ELITE || creatureEntry == NPC_MAJORDOMO_EXECUTUS))
    {
        x = 736.7f;
        y = -1176.5f;
        radius = 18.0f;
        return true;
    }
    return false;
}

// Where Majordomo summons his adds (boss_majordomo_executus.cpp m_aBosspawnLocs), in that order.
// They despawn the moment they die, so an index into the live list moves under every death; the
// summon point does not.
struct DungeonSpot { float x, y, z; };
static DungeonSpot const s_majordomoEliteSpawns[] =
    { { 737.945f, -1156.48f, -118.9f }, { 752.520f, -1191.02f, -118.2f },
      { 752.953f, -1163.94f, -118.9f }, { 738.814f, -1197.40f, -118.0f } };
static DungeonSpot const s_majordomoHealerSpawns[] =
    { { 746.939f, -1194.87f, -118.0f }, { 747.132f, -1158.87f, -118.9f },
      { 757.116f, -1170.12f, -118.8f }, { 755.910f, -1184.46f, -118.4f } };

// Where each Elite is held, by its summon index. Flat floor on the raid's side of the coal pit,
// clear of the pit by 24 yards and more, 14 yards and more from each other so no Blast Wave
// (20229, ten yards) reaches a second holder, and 19 to 33 yards from where the raid stands
// (706, -1176). The Elites used to be held twenty to twenty eight yards off Majordomo, and he
// moves: on the fourth sheep attempt that put Slam on the south west slope at (700, -1216), forty
// yards from Grav and out of his healers' sight, and he died with no heal in his last ten seconds.
// Every spot is reachable from the rez point (.harness path, 2026-12-22).
static DungeonSpot const s_majordomoEliteHoldSpots[] =
    { { 712.0f, -1152.0f, -120.9f }, { 726.0f, -1200.0f, -118.8f },
      { 726.0f, -1150.0f, -120.0f }, { 712.0f, -1194.0f, -119.4f } };

int GetAddSpawnIndex(uint32 mapId, uint32 creatureEntry, float summonX, float summonY, uint32* pCount)
{
    DungeonSpot const* spawns = nullptr;
    if (mapId == MAP_MOLTEN_CORE && creatureEntry == NPC_FLAMEWAKER_ELITE)
        spawns = s_majordomoEliteSpawns;
    else if (mapId == MAP_MOLTEN_CORE && creatureEntry == NPC_FLAMEWAKER_HEALER)
        spawns = s_majordomoHealerSpawns;
    if (!spawns)
        return -1;
    if (pCount)
        *pCount = 4;
    int best = -1;
    float bestD = 25.0f;
    for (int i = 0; i < 4; ++i)
    {
        float const d = sqrt((spawns[i].x - summonX) * (spawns[i].x - summonX) +
                             (spawns[i].y - summonY) * (spawns[i].y - summonY));
        if (d < bestD)
        {
            bestD = d;
            best = i;
        }
    }
    return best;
}

bool GetAddHoldSpot(uint32 mapId, uint32 creatureEntry, float summonX, float summonY, float& x, float& y, float& z)
{
    if (mapId != MAP_MOLTEN_CORE || creatureEntry != NPC_FLAMEWAKER_ELITE)
        return false;
    int const index = GetAddSpawnIndex(mapId, creatureEntry, summonX, summonY, nullptr);
    if (index < 0)
        return false;
    x = s_majordomoEliteHoldSpots[index].x;
    y = s_majordomoEliteHoldSpots[index].y;
    z = s_majordomoEliteHoldSpots[index].z;
    return true;
}

uint32 GetSheepAddEntry(uint32 mapId)
{
    if (mapId == MAP_MOLTEN_CORE)
        return NPC_FLAMEWAKER_HEALER;
    return 0;
}

float GetDeathBurstRadius(uint32 mapId, uint32 creatureEntry)
{
    // Firesworn: Eruption (19497) on death, radius index 18, fifteen yards, 1850 fire and a knockback.
    if (mapId == MAP_MOLTEN_CORE && creatureEntry == NPC_FIRESWORN)
        return 15.0f;
    return 0.0f;
}

std::vector<DungeonPulseAura> const& GetBossPulseAuras(uint32 mapId)
{
    // Both twenty yards, measured from Geddon's centre to the player's: a player target gets no
    // combat reach added to an area radius (SpellNotifierCreatureAndPlayer).
    static std::vector<DungeonPulseAura> const moltenCore =
    {
        { SPELL_GEDDON_INFERNO,    20.0f },
        { SPELL_GEDDON_ARMAGEDDON, 20.0f },
    };
    // Zul'Gurub, one row per boss. Every ZG pulse aura belongs in this one table.
    static std::vector<DungeonPulseAura> const zulGurub =
    {
        // Gri'lek's Avatar hurts nobody by itself, but he does 17,000 a swing under it. He walks at
        // two yards a second, so whoever he is after steps out of the circle again each time he closes.
        { SPELL_GRILEK_AVATAR, GRILEK_AVATAR_RADIUS, /* noLinger */ true, /* singleHit */ false },
        // Mandokir's Whirlwind: one hit as it ends, which his victim stays and takes.
        { SPELL_MANDOKIR_WHIRLWIND, 8.0f, /* noLinger */ false, /* singleHit */ true },
    };
    if (mapId == MAP_ZUL_GURUB)
        return zulGurub;
    static std::vector<DungeonPulseAura> const none;
    return mapId == MAP_MOLTEN_CORE ? moltenCore : none;
}

// ZG trash: begin
std::vector<DungeonPulseAura> const& GetBurstCasts(uint32 mapId)
{
    // Unstable Concoction: below forty percent the Bat Rider stands still for three seconds and
    // blows himself up for about 5,000 fire. He is immune to stuns and silences, so nothing stops
    // it. Twenty seven of the 154 trash deaths traced in Classic Era logs.
    static std::vector<DungeonPulseAura> const zulGurub =
    {
        { SPELL_ZG_CONCOCTION, ZG_CONCOCTION_RADIUS },
    };
    static std::vector<DungeonPulseAura> const none;
    return mapId == MAP_ZUL_GURUB ? zulGurub : none;
}
// ZG trash: end

std::vector<DungeonBossRing> const& GetBossRings(uint32 mapId)
{
    // Shazzrah's Arcane Explosion (19712): radius index 10, thirty yards, measured from his centre
    // to the player's, every 3.2 to 5.4 seconds for the whole fight, 925 to 1075 arcane and double
    // that under his curse. Ranged and healers lose nothing by standing outside it: his combat
    // reach is four and a half, so a thirty yard spell reaches him from thirty six of his centre.
    static std::vector<DungeonBossRing> const moltenCore =
    {
        { NPC_SHAZZRAH, 30.0f, 0.0f },
    };
    // Azuregos: outside Arcane Vacuum for damage dealers, outside Chill and Frost Breath for healers.
    static std::vector<DungeonBossRing> const kalimdor =
    {
        { NPC_AZUREGOS, AZUREGOS_VACUUM_RADIUS, AZUREGOS_HEALER_RADIUS },
    };
    // Zul'Gurub, one row per boss. Every ZG ring belongs in this one table.
    static std::vector<DungeonBossRing> const zulGurub =
    {
        // Sonic Burst, only while she is a bat. Below half she has no area spell round her, and the
        // ring would only hold the raid still for the fire her bombers drop.
        { NPC_JEKLIK, JEKLIK_SONIC_BURST_RADIUS, 0.0f, JEKLIK_PHASE_TWO_PERCENT },
        // Slam (24326), radius index 10, measured from his centre. He is fought where he comes
        // ashore: a beach forty yards by forty five, water on two sides and a cliff on the third,
        // whose only dry ground more than thirty yards from him is the ramp on its north side, up to
        // twelve yards higher. Heights and water read from the server's map files.
        { NPC_GAHZRANKA, GAHZRANKA_SLAM_RADIUS, 0.0f, 0.0f, true, 14.0f, 11.0f, -11689.0f, -1777.0f,
          -11696.0f, -1782.0f, 12.6f, 0.61f },
        // Poison Bolt Volley, in both her forms. See MARLI_RING_RADIUS.
        { NPC_MARLI, MARLI_RING_RADIUS },
        // Until half health: the snake casts neither Holy Nova nor Holy Wrath, and he is moved every
        // few seconds then, so a ring round him would only keep the casters walking.
        { NPC_ZG_VENOXIS, ZG_VENOXIS_RING, 0.0f, 50.0f },
    };
    if (mapId == MAP_ZUL_GURUB)
        return zulGurub;
    static std::vector<DungeonBossRing> const none;
    if (mapId == MAP_KALIMDOR)
        return kalimdor;
    return mapId == MAP_MOLTEN_CORE ? moltenCore : none;
}

// ZG Jeklik: begin
DungeonTimedFear const* GetTimedFear(uint32 mapId, uint32 creatureEntry)
{
    static std::vector<DungeonTimedFear> const fears =
    {
        // Twelve seconds after the pull and every thirty after that, until half health.
        { MAP_ZUL_GURUB, NPC_JEKLIK, SPELL_JEKLIK_SCREECH, 12, 30, JEKLIK_SPARE_TANK_RANGE, JEKLIK_PHASE_TWO_PERCENT },
    };
    for (DungeonTimedFear const& fear : fears)
        if (fear.mapId == mapId && fear.creatureEntry == creatureEntry)
            return &fear;
    return nullptr;
}

bool IsChannelToInterrupt(uint32 spellId)
{
    // Jeklik's Mind Flay: 750 shadow a second for ten seconds on up to five people. It is only a
    // periodic aura, which the interrupt scoring otherwise reads as nothing worth stopping. Every
    // Era kill broke it within four ticks.
    return spellId == SPELL_JEKLIK_MIND_FLAY;
}

bool IsTankOnlyDispelAura(uint32 spellId)
{
    // Jeklik's Screech: four seconds, dispel type magic. On the tank each second is one she spends
    // on somebody else. On a rogue it is over before the dispel has paid for itself.
    return spellId == SPELL_JEKLIK_SCREECH;
}
// ZG Jeklik: end

bool IsSeekDecurseAura(uint32 mapId, uint32 spellId)
{
    // Shazzrah's Curse doubles the magic damage taken, and the melee stand in Arcane Explosion:
    // a rogue carrying it dies to two explosions. The mages stand outside thirty yards of him, so
    // the melee on his far side are out of their reach -- all five rogues died cursed on the first
    // kill while every mage had stopped decursing for want of a target it could reach.
    return mapId == MAP_MOLTEN_CORE && spellId == SPELL_SHAZZRAH_CURSE;
}

bool IsPurgeableBossBuff(uint32 mapId, uint32 spellId)
{
    // ZG Thekal: begin
    // Thekal's Bloodlust (24185): three quarters more attack speed on one of the three for thirty
    // seconds. Lor'Khan's Lightning Shield (20545): twenty charges, a quarter of the hits on
    // him answered with about 490 nature, and 8,000 to 18,000 raid damage in each logged Era kill. Both dispel type magic.
    if (mapId == MAP_ZUL_GURUB && (spellId == SPELL_THEKAL_BLOODLUST || spellId == SPELL_LORKHAN_SHIELD))
        return true;
    // ZG Thekal: end
    // ZG Mar'li: begin
    if (mapId == MAP_ZUL_GURUB && spellId == SPELL_MARLI_ENLARGE)
        return true;
    // ZG Mar'li: end
    // ZG Venoxis: begin
    // His Renew, 10,000 health a cast if it runs, every twenty seconds or so from the thirtieth.
    if (mapId == MAP_ZUL_GURUB && spellId == SPELL_ZG_VENOXIS_RENEW)
        return true;
    // ZG Venoxis: end
    // Deaden Magic: half of all magic damage taken, thirty seconds, recast every 6.5 to 8.5, and
    // dispel type magic, so a shaman's Purge takes it off. Half the raid's damage is frost and
    // shadow.
    return mapId == MAP_MOLTEN_CORE && spellId == SPELL_SHAZZRAH_DEADEN_MAGIC;
}

bool HoldsForTankAfterThreatWipe(uint32 mapId, uint32 creatureEntry)
{
    // ZG Arlokk: begin
    // Vanish zeroes her list (ScriptedAI::EnterVanish), and she comes back on a random player.
    if (mapId == MAP_ZUL_GURUB && creatureEntry == NPC_ZG_ARLOKK)
        return true;
    // ZG Arlokk: end
    // ZG Mar'li: begin
    // DoResetThreat on every change to spider form and again on every Charge.
    if (mapId == MAP_ZUL_GURUB && creatureEntry == NPC_MARLI)
        return true;
    // ZG Mar'li: end
    // ZG Venoxis: begin
    // The change to the snake at half health calls DoResetThreat, once.
    if (mapId == MAP_ZUL_GURUB && creatureEntry == NPC_ZG_VENOXIS)
        return true;
    // ZG Venoxis: end
    // Gate of Shazzrah: every 41 to 50 seconds (first at 30 to 34) he zeroes his whole threat
    // list, teleports to a random player and attacks them. From zero, whoever does damage first
    // owns him; a raid that keeps casting through the Gate hands him to a mage.
    //
    // ZG Edge of Madness: begin
    // Gri'lek wipes his threat as Avatar starts and cannot be taunted; the wait starts when Avatar
    // ends (IsWaitingForTankAfterWipe). Renataki wipes his when he vanishes and comes back on a
    // random player.
    if (mapId == MAP_ZUL_GURUB && (creatureEntry == NPC_GRILEK || creatureEntry == NPC_RENATAKI))
        return true;
    // ZG Edge of Madness: end
    //
    // Wrath of Ragnaros does the same with DoResetThreat every 27 to 33.5 seconds, and Classic Era
    // logs show what follows: he swings at whoever is in melee reach with any threat, which in one
    // kill was a rogue taking 2859 a second after the Wrath. Nobody but the tank touches him until
    // the tank has him back.
    // ZG Jeklik: begin
    // DoResetThreat as she drops out of bat form at half health.
    if (mapId == MAP_ZUL_GURUB && creatureEntry == NPC_JEKLIK)
        return true;
    // ZG Jeklik: end
    //
    // Azuregos's Arcane Vacuum does it every 30 to 45 seconds to everyone within forty five yards,
    // tanks included, and the casters outside it keep all of theirs.
    if (mapId == MAP_KALIMDOR)
        return creatureEntry == NPC_AZUREGOS;
    // ZG Gahz'ranka: begin
    // DoResetThreat as each Massive Geyser starts, every sixteen to twenty four seconds.
    if (mapId == MAP_ZUL_GURUB && creatureEntry == NPC_GAHZRANKA)
        return true;
    // ZG Gahz'ranka: end
    // ZG trash: begin
    // The Gurubashi Berserker: Knock Away every ten seconds and each Intimidating Roar.
    if (mapId == MAP_ZUL_GURUB && creatureEntry == NPC_ZG_BERSERKER)
        return true;
    // ZG trash: end
    return mapId == MAP_MOLTEN_CORE &&
          (creatureEntry == NPC_SHAZZRAH || creatureEntry == NPC_RAGNAROS);
}

bool MeasuresThreatAgainstHolder(uint32 mapId, uint32 creatureEntry)
{
    // Vacuum zeroes both tanks and whichever taunts first has him, level with the top of the list.
    // Measured against a main tank with a few hundred threat of its own, everybody else would then
    // stand over the ceiling until it had climbed past them again, which is most of the time to the
    // next Vacuum.
    return mapId == MAP_KALIMDOR && creatureEntry == NPC_AZUREGOS;
}

std::vector<uint32> const& GetNoCombatResurrectionEntries(uint32 mapId)
{
    // Mark of Frost (23182) goes on whoever dies near him, lasts fifteen minutes and stays through
    // death. His Aura of Frost pulses every three to five seconds over a hundred yards and stuns
    // anyone carrying it for ninety seconds, so a soulstone, an Ankh or a Rebirth buys a stunned
    // body for him to kill again.
    static std::vector<uint32> const kalimdor = { NPC_AZUREGOS };
    static std::vector<uint32> const none;
    return mapId == MAP_KALIMDOR ? kalimdor : none;
}

// Ragnaros, measured. Combat reach 20 (creature_display_info_addon 11121), so his melee reaches a
// player out to 20 + 1.5 + 4/3 = 22.8 yards centre to centre, while Wrath of Ragnaros (20566) is
// radius index 19, eighteen yards, centre to centre. Melee at 20.3 hit him and are never thrown.
// Spell range is measured to his combat reach (Spell::CheckRange, GetCombatDistance), so a thirty
// yard spell reaches him from 51.5 yards and the ranged can stand well back.
//
// The floor was read with .harness path from inside the lair on a five yard grid: players do not
// path through lava (PathInfo excludes NAV_MAGMA), so every spot below is one a bot can walk to,
// and each was checked again individually. He sits on an island of rock reached by a land bridge
// on the south-west, with lava between it and the west and north floors.
//
// The melee arc runs from 165 to 95 degrees south of west. Magma Splash (21158), the Lava Burst
// eruption, is radius index 21 in every spell_template row from build 4297 to 5302, 35 yards;
// index 20, 25 yards, is only the oldest row (4222), and the spots below were first chosen against
// that. Classic Era logs behave like 25: 90 percent of its victims stand within 25 yards of a
// burst point, against 27 on this server. Re-measured on the kill of 2026-12-26 (205 hits
// from 14 bursts, victims up to 35 yards out): every melee spot round him is in reach of one to
// three of the nine points, the rear arc of two to three, and the healer and ranged spots of one
// or two each. A local search over the verified floor found no layout with fewer exposures that
// did not give them back to Intense Heat, and the only melee spots in reach of fewer points are in
// front of him, where a fifth of the swings were parried or blocked. So this is a cost of the
// fight, not of the layout; see docs/guide/raiding.md.
// The main tank stands at 130 degrees.
//
// Intense Heat (21155) is radius index 9, twenty yards round a random mana user, and throws
// everyone in it about 23 yards; Era raids took 3.2 victims a cast. The healer and ranged spots
// below are spread against it (see the comment on the healer list for how and by how much).
DungeonBossFormation const* GetBossFormation(uint32 mapId, uint32 bossEntry)
{
    static DungeonBossFormation const ragnaros =
    {
        MAP_MOLTEN_CORE, NPC_RAGNAROS, "ragnaros",
        838.308f, -831.466f, -232.185f,
        20.3f, 19.3f, 22.0f, 24.5f,
        { -130.0f, -125.0f, -135.0f, -120.0f, -140.0f, -115.0f, -145.0f, -110.0f, -150.0f,
          -105.0f, -155.0f, -100.0f, -160.0f, -95.0f, -165.0f },
        // Healers, and the ranged below, re-chosen on 2026-12-23 from the same verified floor
        // (every spot below already stood in this table or its lava-free walk list) to spread
        // the mana users against Intense Heat rather than to line them up. The first layout put
        // twelve healers and ranged in a strip ten yards wide down the west side, five yards
        // apart, and every Might of Ragnaros there hit all twelve: the attempt that reached 15
        // percent took 199,000 from Intense Heat, a third of all its damage, at 9 victims a cast
        // against Era's 3.2. Chosen by local search over the candidates to minimise how many of
        // the raid stand within twenty yards of each mana user, counting the melee arc, the tanks
        // and the totem shaman's spot: 6.6 for the old layout, 3.8 for this one.
        //
        // Every healer spot is 28 or more from his centre, in reach of at most one Lava Burst
        // point, and within 38 yards of either the main tank's slot or the melee behind him. The
        // first four are the main tank's healers (GetAssignedHolder), all within 37 yards of
        // his slot; the rest alternate between the melee to the north and the tank.
        {
            { 815.0f, -865.0f, -227.1f }, { 795.0f, -860.0f, -226.1f }, { 807.5f, -877.5f, -225.9f },
            { 792.5f, -862.5f, -224.8f }, { 837.5f, -780.0f, -225.9f }, { 792.5f, -830.0f, -227.9f },
            { 847.5f, -777.5f, -226.1f }, { 797.5f, -872.5f, -225.7f }, { 857.5f, -777.5f, -226.3f },
            { 855.0f, -777.5f, -226.4f }, { 805.0f, -852.5f, -228.0f },
        },
        // Ranged: 28 to 50.5 yards from his centre so a thirty yard spell reaches him, at most one
        // Lava Burst point in reach, west, north and south only (from the east the mages there had
        // no line of sight to him). In farthest-point order, so a raid with few ranged still
        // fills the room rather than one corner of it.
        {
            { 850.0f, -857.5f, -228.8f }, { 817.5f, -790.0f, -226.0f }, { 792.5f, -850.0f, -226.8f },
            { 847.5f, -785.0f, -226.7f }, { 792.5f, -820.0f, -226.5f }, { 805.0f, -800.0f, -226.0f },
            { 802.5f, -840.0f, -228.8f }, { 797.5f, -807.5f, -226.2f }, { 827.5f, -787.5f, -226.7f },
            { 792.5f, -840.0f, -228.1f }, { 797.5f, -827.5f, -228.7f }, { 797.5f, -850.0f, -227.4f },
            { 815.0f, -792.5f, -226.0f }, { 800.0f, -807.5f, -226.3f },
        },
        // Re-pull. After a wipe he stays up, out of combat and attackable, and pulls whoever comes
        // within 23 yards of his centre (20 detection plus 3 for the level gap, measured in three
        // dimensions). Lava fills everything from about 23 to 33 yards, so the only ground
        // outside his reach is past the far end of the south west land bridge. The raid waits
        // there, and every walk until the main tank has him must stay this far out along its
        // whole path, not just at its end.
        28.0f,
        {
            { 810.0f, -855.0f, -227.6f }, { 815.0f, -860.0f, -227.6f }, { 810.0f, -860.0f, -227.0f },
            { 805.0f, -855.0f, -227.7f }, { 815.0f, -865.0f, -227.1f }, { 800.0f, -850.0f, -227.5f },
            { 805.0f, -860.0f, -227.1f }, { 800.0f, -855.0f, -227.1f },
        },
        // The shaman in the main tank's party heals from here: 16.6 yards from the main tank's
        // slot, so the Fire Resistance Totem it drops at its feet (20 yards, +60) reaches him. On
        // the first attempt every totem went down on a healer spot 24 or more yards from the arc
        // and the tanks fought on 42 to 83 fire resistance.
        { 815.0f, -860.0f, -227.6f },
        // Ground at least four yards from any lava, eleven or more apart, read off the server's
        // own liquid data on a 2.5 yard grid of the room. The navigation mesh treats the shallow
        // lava along the west side of his ring as floor, and the shortest path from the north
        // walked the raid through it; a walk whose path touches lava goes by these instead.
        {
            { 877.5f, -900.0f, -225.0f }, { 835.0f, -890.0f, -223.7f }, { 822.5f, -885.0f, -226.4f }, { 807.5f, -877.5f, -225.9f },
            { 797.5f, -872.5f, -225.7f }, { 837.5f, -865.0f, -229.1f }, { 792.5f, -862.5f, -224.8f }, { 815.0f, -860.0f, -227.6f },
            { 832.5f, -855.0f, -229.5f }, { 850.0f, -855.0f, -228.8f }, { 805.0f, -852.5f, -228.0f }, { 792.5f, -850.0f, -226.8f },
            { 820.0f, -850.0f, -229.0f }, { 857.5f, -845.0f, -228.5f }, { 802.5f, -840.0f, -228.8f }, { 777.5f, -837.5f, -223.6f },
            { 790.0f, -837.5f, -227.8f }, { 820.0f, -837.5f, -229.9f }, { 857.5f, -832.5f, -228.6f }, { 785.0f, -827.5f, -226.2f },
            { 797.5f, -827.5f, -228.7f }, { 890.0f, -825.0f, -227.3f }, { 775.0f, -822.5f, -224.8f }, { 787.5f, -815.0f, -226.0f },
            { 850.0f, -815.0f, -229.5f }, { 885.0f, -815.0f, -227.4f }, { 832.5f, -812.5f, -229.0f }, { 800.0f, -807.5f, -226.3f },
            { 790.0f, -802.5f, -225.5f }, { 882.5f, -802.5f, -226.9f }, { 905.0f, -800.0f, -227.0f }, { 802.5f, -792.5f, -225.9f },
            { 815.0f, -792.5f, -226.0f }, { 872.5f, -790.0f, -227.7f }, { 827.5f, -787.5f, -226.7f }, { 905.0f, -787.5f, -227.4f },
            { 847.5f, -785.0f, -226.7f }, { 797.5f, -782.5f, -223.5f }, { 817.5f, -780.0f, -225.9f }, { 837.5f, -780.0f, -225.9f },
            { 857.5f, -777.5f, -226.3f }, { 872.5f, -777.5f, -225.0f }, { 827.5f, -775.0f, -225.4f }, { 847.5f, -770.0f, -225.7f },
            { 865.0f, -767.5f, -225.2f }, { 885.0f, -767.5f, -224.4f }, { 822.5f, -765.0f, -224.6f }, { 837.5f, -765.0f, -224.7f },
            { 875.0f, -762.5f, -224.3f }, { 852.5f, -760.0f, -224.7f }, { 842.5f, -755.0f, -223.9f },
        },
        // Melee damage dealers stand behind him, opposite the main tank's slot at -130: he
        // turns to whoever he is hitting, and from behind nothing is parried or blocked. On the
        // first attempt every melee stood in front with the tank, and of 1,215 swings at him 165
        // were parried and 55 blocked. Kept between +36 and +84 because the ground at the
        // 24.5 yard waiting ring behind him is lava from +10 to +30. Wrath's knockback does not
        // move a bot, so standing with the lava moat behind them costs them nothing.
        { 60.0f, 56.0f, 64.0f, 52.0f, 68.0f, 48.0f, 72.0f, 44.0f, 76.0f, 40.0f, 80.0f, 36.0f, 84.0f },
    };
    if (mapId == ragnaros.mapId && bossEntry == ragnaros.bossEntry)
        return &ragnaros;
    return nullptr;
}

DungeonBossFormation const* FindBossFormationByName(char const* name)
{
    if (!name)
        return nullptr;
    std::string wanted = name;
    std::transform(wanted.begin(), wanted.end(), wanted.begin(), ::tolower);
    if (wanted == "ragnaros" || wanted == "rag")
        return GetBossFormation(MAP_MOLTEN_CORE, NPC_RAGNAROS);
    return nullptr;
}

bool IsRunOutAura(uint32 mapId, uint32 spellId)
{
    return (mapId == MAP_MOLTEN_CORE && spellId == SPELL_GEDDON_LIVING_BOMB) ||
           (mapId == MAP_EASTERN_KINGDOMS && spellId == SPELL_MARK_OF_KAZZAK);
}

float GetPullClearance(uint32 mapId, uint32 creatureEntry, std::vector<uint32>& keepClearOf)
{
    keepClearOf.clear();
    if (mapId != MAP_MOLTEN_CORE)
        return 0.0f;

    // Geddon's waypoint loop (creature_movement, guid 56655) passes nineteen to thirty one yards
    // from Shazzrah's spawn and seventy two from Golemagg's. The raid gathers twenty five to thirty
    // yards round him and the Inferno walk-outs add twenty four more, and Shazzrah notices a player
    // at about twenty six: eighty keeps the whole of that clear. Sampled along the loop at his
    // walking speed, the attack is allowed from (651 -848), between his third and fourth
    // waypoints, to (734 -947) short of his ninth, and again from (733 -942) back to (663 -809)
    // short of his fourteenth: about a hundred and twenty seconds of every two hundred.
    if (creatureEntry == NPC_BARON_GEDDON)
    {
        keepClearOf = { NPC_SHAZZRAH, NPC_GOLEMAGG };
        return 80.0f;
    }

    // And the other way round, for as long as Geddon is still alive.
    if (creatureEntry == NPC_SHAZZRAH)
    {
        keepClearOf = { NPC_BARON_GEDDON };
        return 80.0f;
    }

    return 0.0f;
}

// Resistance sets, from how raids actually dressed (research of 2026-12-19: Warcraft Tavern's MC,
// BWL and fire resistance guides, Wowhead's fire resistance tank guide, the Blizzard forum, and
// Engadget's account of 2005 Molten Core). Targets are resistance from gear. A level 63 boss is
// capped at 315 total, and a Fire Resistance Aura or Totem adds 60 of it; those and Mark of the
// Wild share one exclusive aura type, so only the largest counts, and the gear target is 315 less
// 60. Everything below that target is a resist set; above it the everyday weights take over.
//
// Only fights raids really changed clothes for. Golemagg's tank and a Baron Geddon puller were
// sometimes given fire gear and Chromaggus and Onyxia were not, by any source found; those are
// left out rather than guessed.
std::vector<DungeonResistGearWant> const& GetResistGearWants()
{
    static std::vector<DungeonResistGearWant> const wants =
    {
        // Ragnaros: the main tank to the cap, and the tanks who pick him up after a Wrath of
        // Ragnaros knockback and after the Sons of Flame need the same. Era raids give everybody
        // else a cloak and potions rather than a set, so nobody else dresses.
        { MAP_MOLTEN_CORE, NPC_RAGNAROS, SPELL_SCHOOL_FIRE, DT_RESIST_TANK, 255, 0,
          "Wrath of Ragnaros, Lava Splash, Elemental Fire" },

        // Vaelastrasz: Burning Adrenaline and Flame Breath on everybody. Tavern's numbers: about
        // two hundred for melee, a hundred for everyone else; the tank as for Ragnaros.
        { MAP_BLACKWING_LAIR, NPC_VAELASTRASZ, SPELL_SCHOOL_FIRE,
          DT_RESIST_TANK | DT_RESIST_MELEE | DT_RESIST_HEALER | DT_RESIST_RANGED, 255, 100,
          "Flame Breath, Fire Nova, Burning Adrenaline" },

        // Firemaw: Flame Buffet stacks on whoever stands in front of him.
        { MAP_BLACKWING_LAIR, NPC_FIREMAW, SPELL_SCHOOL_FIRE, DT_RESIST_TANK, 200, 0,
          "Flame Buffet" },
    };
    return wants;
}

DungeonTactics const* GetTotemTactics(uint32 mapId)
{
    if (DungeonTactics const* pTactics = GetDungeonTactics(mapId))
        return pTactics;

    for (auto const& tactics : g_totemOnlyTactics)
        if (tactics.mapId == mapId)
            return &tactics;

    return nullptr;
}

// Whether a focus-first entry is the kind of thing a bot may walk to, or send a pet to, without
// that being a pull.
//
// Here rather than beside the bot rules that first needed it, because the movement checks in Unit
// and the follow generator apply the same exemption and need the same test. They took the raw
// entry list on trust, so every pack mob a tactic ranked for kill order became invisible to pull
// avoidance: Sunken Temple lists Atal'ai Witch Doctor, twenty eight elite spawns, and a tank
// stepping clear of a Slime Maggot picked a spot six yards from two of them and pulled both.
//
// focusFirst answers one question -- what dies first -- and three separate rules have now read it
// as the answer to a different one: which creatures are safe to approach on sight. They are not
// the same set, and every time the two have been confused the result has been the same bug.
//
// The list holds two populations. One is stationary support that never appears in anybody's
// attacker list because it never attacks: Earthgrab Totem, Ward of Zum'rah, Fire Nova Totem,
// Greater Healing Ward. Walking to those is safe by construction and is the entire reason the
// rules below exist -- Antu'sul's ward healed him through three wipes with no bot ever selecting
// it. The other is ordinary pack members that happen to have kill priority: Barbed Lasher,
// Constrictor Vine, Noxxion's Spawn, the Sul'lithuz Broodlings. Approaching one of those is a
// pull, and in Maraudon it is a pull of a seventeen-Lasher corridor.
//
// movement_type separates them cleanly and nothing else does. Creature type cannot: Greater
// Healing Ward and Barbed Lasher are both CREATURE_TYPE_NOT_SPECIFIED. Rank cannot: the
// Broodlings and Theradrim Shardlings are rank zero, and a bot sent alone at one is still a bot
// that pulled. Every ward and totem on these lists is IDLE and every real kill-order entry
// wanders, so the test is simply whether the creature was ever going to move.
bool IsPassiveSupportCreature(Creature const* pCreature)
{
    if (!pCreature)
        return false;

    // Anything that wanders is part of a pack, and going to it is a pull.
    if (pCreature->GetDefaultMovementType() != IDLE_MOTION_TYPE)
        return false;

    // Jeklik's bats, listed for the six she sends. The same entry stands idle in packs in and below
    // her room, and a pet or a mage sent at one of those is a pull.
    if (pCreature->GetEntry() == NPC_JEKLIK_BLOODSEEKER_BAT)
        return false;

    // And an immobile elite is a fight rather than an object, whoever walks at it.
    return !pCreature->IsElite();
}

// The creature whose health gates whether this summon is worth turning for, or zero when nothing
// gates it. The caller finds that creature and reads its health; the table cannot see the world.
// Whether this entry is one of the elite adds a creature summons, rather than something
// stationary. The distinction the table already carries: totems and wards sit in focusFirst and in
// nobody's summonEntries, because they are things anything can walk up and break, while a Servant
// of Antu'sul is a level forty eight elite that will kill whatever is sent at it alone.
bool DungeonTactics::IsSummonedAdd(uint32 creatureEntry) const
{
    for (DungeonCreatureTactic const& tactic : creatures)
        for (uint32 entry : tactic.summonEntries)
            if (entry == creatureEntry)
                return true;

    return false;
}

float DungeonTactics::GetHealWatchPercent(uint32 creatureEntry) const
{
    for (DungeonCreatureTactic const& tactic : creatures)
        if (tactic.creatureEntry == creatureEntry)
            return tactic.healsBelowPercent;

    return 0.0f;
}

// ZG Venoxis: begin
std::vector<DungeonDragSpot> const* DungeonTactics::GetDragSpots(uint32 creatureEntry) const
{
    for (auto const& tactic : creatures)
        if (tactic.creatureEntry == creatureEntry)
            return tactic.dragSpots.empty() ? nullptr : &tactic.dragSpots;

    return nullptr;
}
// ZG Venoxis: end

float DungeonTactics::GetFrontalConeArc(uint32 creatureEntry) const
{
    for (auto const& tactic : creatures)
        if (tactic.creatureEntry == creatureEntry)
            return tactic.frontalConeArc;

    return 0.0f;
}

float DungeonTactics::GetFrontalConeRange(uint32 creatureEntry) const
{
    for (auto const& tactic : creatures)
        if (tactic.creatureEntry == creatureEntry)
            return tactic.frontalConeRange;

    return 0.0f;
}

bool DungeonTactics::WantsTremorFor(uint32 creatureEntry) const
{
    for (auto const& tactic : creatures)
        if (tactic.creatureEntry == creatureEntry)
            return tactic.wantsTremorTotem;

    return false;
}

uint8 DungeonTactics::GetWantedTotemsFor(uint32 creatureEntry) const
{
    for (auto const& tactic : creatures)
        if (tactic.creatureEntry == creatureEntry)
            return tactic.wantedTotems;

    return 0;
}

uint8 DungeonTactics::GetTankPartyTotemsFor(uint32 creatureEntry) const
{
    for (auto const& tactic : creatures)
        if (tactic.creatureEntry == creatureEntry)
            return tactic.tankPartyTotems;

    return 0;
}

bool DungeonTactics::TremorForTankParty(uint32 creatureEntry) const
{
    for (auto const& tactic : creatures)
        if (tactic.creatureEntry == creatureEntry)
            return tactic.tremorForTankParty;

    return false;
}

bool DungeonTactics::IsSecondOnThreatWanted(uint32 creatureEntry) const
{
    for (auto const& tactic : creatures)
        if (tactic.creatureEntry == creatureEntry)
            return tactic.offTankSecondOnThreat;

    return false;
}

uint8 DungeonTactics::GetSpareControlClass(uint32 creatureEntry) const
{
    for (auto const& tactic : creatures)
        if (tactic.creatureEntry == creatureEntry)
            return tactic.spareControlClass;

    return 0;
}

bool DungeonTactics::IsTrapEntry(uint32 goEntry) const
{
    for (uint32 entry : trapEntries)
        if (entry == goEntry)
            return true;

    return false;
}

float DungeonTactics::GetSpreadRadius(uint32 spellId) const
{
    for (auto const& aura : spreadAuras)
        if (aura.spellId == spellId)
            return aura.radius;

    return 0.0f;
}

bool DungeonTactics::IsStealthedEntry(uint32 creatureEntry) const
{
    for (uint32 entry : stealthedEntries)
        if (entry == creatureEntry)
            return true;

    return false;
}

bool DungeonTactics::IsEvadeFailEntry(uint32 creatureEntry) const
{
    for (uint32 entry : evadeFailEntries)
        if (entry == creatureEntry)
            return true;

    return false;
}

void DungeonTrapField::Collect(WorldObject const* pCenter, float range)
{
    traps.clear();

    if (!pCenter || !pCenter->IsInWorld())
        return;

    DungeonTactics const* pTactics = GetDungeonTactics(pCenter->GetMapId());
    if (!pTactics || pTactics->trapEntries.empty())
        return;

    for (uint32 entry : pTactics->trapEntries)
    {
        std::list<GameObject*> found;
        MaNGOS::AllGameObjectsWithEntryInRange check(pCenter, entry, range);
        MaNGOS::GameObjectListSearcher<MaNGOS::AllGameObjectsWithEntryInRange> searcher(found, check);
        Cell::VisitGridObjects(pCenter, searcher, range);

        for (GameObject const* pGo : found)
        {
            // A spent egg despawns on its one charge, so whatever is still spawned is armed.
            if (!pGo->isSpawned() || pGo->GetGoType() != GAMEOBJECT_TYPE_TRAP)
                continue;

            float const radius = float(pGo->GetGOInfo()->trap.radius);
            if (radius <= 0.0f)
                continue;

            traps.push_back({ pGo->GetPositionX(), pGo->GetPositionY(), pGo->GetPositionZ(), radius });
        }
    }
}

bool DungeonTrapField::LegTouches(float startX, float startY, float startZ,
                                  float ax, float ay, float az, float bx, float by, float bz,
                                  float margin, float* pHitX, float* pHitY) const
{
    float const dx = bx - ax;
    float const dy = by - ay;
    float const dz = bz - az;
    float const lengthSq = dx * dx + dy * dy + dz * dz;

    for (Trap const& trap : traps)
    {
        // The trap's own test is a sphere -- AnyPlayerInObjectRangeCheck, three dimensional --
        // so this is too, which is what lets a route on the floor above an egg through.
        float const sx = startX - trap.x;
        float const sy = startY - trap.y;
        float const sz = startZ - trap.z;
        float const startDist = sqrt(sx * sx + sy * sy + sz * sz);
        float const limit = std::min(trap.radius + margin, startDist - 0.05f);

        float t = 0.0f;
        if (lengthSq > 0.0f)
        {
            t = ((trap.x - ax) * dx + (trap.y - ay) * dy + (trap.z - az) * dz) / lengthSq;
            t = std::max(0.0f, std::min(1.0f, t));
        }

        float const cx = ax + dx * t - trap.x;
        float const cy = ay + dy * t - trap.y;
        float const cz = az + dz * t - trap.z;
        if ((cx * cx + cy * cy + cz * cz) >= limit * limit)
            continue;

        if (pHitX)
            *pHitX = trap.x;
        if (pHitY)
            *pHitY = trap.y;
        return true;
    }

    return false;
}

bool DungeonTactics::IsGroundHazard(uint32 spellId) const
{
    for (uint32 id : groundHazardSpellIds)
        if (id == spellId)
            return true;

    return false;
}

bool DungeonTactics::IsIgnoredByParty(uint32 creatureEntry) const
{
    for (uint32 entry : ignoreEntries)
        if (entry == creatureEntry)
            return true;

    return false;
}

bool DungeonTactics::IsSelfDefenceOnly(uint32 creatureEntry) const
{
    for (uint32 entry : selfDefenceOnlyEntries)
        if (entry == creatureEntry)
            return true;

    return false;
}

bool DungeonTactics::IsKeptFromAreaDamage(uint32 creatureEntry) const
{
    for (auto const& tactic : creatures)
        if (tactic.creatureEntry == creatureEntry)
            return tactic.keepAreaDamageOff;

    return false;
}

bool DungeonTactics::MustInterruptEveryHeal(uint32 creatureEntry) const
{
    for (auto const& tactic : creatures)
        if (tactic.creatureEntry == creatureEntry)
            return tactic.interruptEveryHeal;

    return false;
}

bool DungeonTactics::HasHealerToInterrupt() const
{
    for (auto const& tactic : creatures)
        if (tactic.interruptEveryHeal)
            return true;

    return false;
}

uint32 DungeonTactics::GetBurnGateFor(uint32 summonEntry, float& belowPercent) const
{
    for (DungeonCreatureTactic const& tactic : creatures)
    {
        if (tactic.burnBelowPercent <= 0.0f)
            continue;

        for (uint32 entry : tactic.summonEntries)
        {
            if (entry == summonEntry)
            {
                belowPercent = tactic.burnBelowPercent;
                return tactic.creatureEntry;
            }
        }
    }

    return 0;
}

// ZG Mandokir: begin
DungeonWatchSpell const* GetWatchSpell(uint32 mapId)
{
    // boss_mandokir.cpp compares the watched player's threat on him with what it was as the aura
    // landed, and kills on any rise or on a step of more than two yards. Damage over time, heals
    // over time and Bloodrage all raise it with nobody pressing anything.
    static DungeonWatchSpell const mandokir = { NPC_MANDOKIR, SPELL_MANDOKIR_GAZE };
    return mapId == MAP_ZUL_GURUB ? &mandokir : nullptr;
}

bool IsKilledAfterBoss(uint32 mapId, uint32 creatureEntry)
{
    return mapId == MAP_ZUL_GURUB && creatureEntry == NPC_OHGAN;
}

bool GetHolderSwapAura(uint32 mapId, uint32 creatureEntry, uint32& spellId, uint32& stacks)
{
    if (mapId != MAP_ZUL_GURUB || creatureEntry != NPC_OHGAN)
        return false;
    spellId = SPELL_OHGAN_SUNDER;
    stacks = OHGAN_SUNDER_SWAP_STACKS;
    return true;
}
// ZG Mandokir: end

bool IsMinionKillHealer(uint32 creatureEntry)
{
    // Capture Soul (21054): creature_ai_events 1239702 fires on every kill whose victim passes
    // condition 12397, CONDITION_IS_PLAYER with value 1 -- a player or anything a player owns.
    // A totem has 15 to 1,342 health at level 60 and his Volley is 638 to 862 over a hundred yards,
    // so the first Volley kills every totem the shamans have down, and each one is 70,000 of his
    // 366,410 health back. Pets go a few Volleys later. The 2005 guides' "no pets, no grounding
    // totem" is, on this server, no totems of any kind.
    return creatureEntry == NPC_LORD_KAZZAK;
}

float GetMinionKillHealerRange()
{
    return KAZZAK_MINION_KILL_RANGE;
}

std::vector<uint32> const& GetMinionKillHealerEntries()
{
    static std::vector<uint32> const entries = { NPC_LORD_KAZZAK };
    return entries;
}

bool IsUrgentDispelAura(uint32 spellId)
{
    // Twisted Reflection is worth more off its carrier than any heal is on anybody: on the tank
    // it is 25,000 healing a swing, and every Volley it sits through on anyone else is 25,000 more.
    // The ordinary dispel waits for nobody to be under the emergency line, and in a fight where a
    // Volley takes the whole raid down 750 every five seconds somebody nearly always is.
    // ZG Jin'do: begin
    // Hex takes his tank out of the fight for five seconds with its threat at zero, and the threat
    // comes back the moment the aura goes.
    if (spellId == SPELL_JINDO_HEX)
        return true;
    // ZG Jin'do: end
    return spellId == SPELL_TWISTED_REFLECTION;
}

// ZG Edge of Madness: begin
uint32 GetUrgentDispelCasterAura(uint32 spellId)
{
    // Rooted under Avatar, his victim cannot step away, and he covers the seven yards to reach it in
    // under four seconds. The Horde's only dispel for it is a priest's.
    return spellId == SPELL_GRILEK_ROOTS ? uint32(SPELL_GRILEK_AVATAR) : 0;
}

float GetPulseThreatCap(uint32 mapId, uint32 creatureEntry)
{
    // Without this the raid stops for Avatar's fifteen seconds of every twenty six: the main tank's
    // threat is nothing, so the headroom under it is nothing. Era raids keep shooting at 1,250 to
    // 3,900 a second through it. A thousand, the next spell included, is what a tank who cannot taunt
    // him passes in two or three seconds. It was two thousand and one more full spell, which took
    // seven to twelve and cost whoever led it.
    return mapId == MAP_ZUL_GURUB && creatureEntry == NPC_GRILEK ? GRILEK_AVATAR_THREAT_CAP : 0.0f;
}

bool IsSplitKillAdd(uint32 mapId, uint32 creatureEntry)
{
    // Nightmare Illusion: about 460 health and 6,300 a swing, three of them every twenty to twenty
    // five seconds, twenty yards out from him. The group focus would kill them one after another.
    return mapId == MAP_ZUL_GURUB && creatureEntry == NPC_NIGHTMARE_ILLUSION;
}

bool HasSplitKillAdds(uint32 mapId)
{
    return mapId == MAP_ZUL_GURUB;
}

std::vector<uint32> const& GetVanishingBosses(uint32 mapId)
{
    // boss_renataki.cpp: EnterVanish 28 to 32 seconds in, gone for twenty, then teleported behind a
    // random attacker with Ambush and swinging at them from a threat list of zeroes.
    static std::vector<uint32> const zulGurub = { NPC_RENATAKI };
    static std::vector<uint32> const none;
    return mapId == MAP_ZUL_GURUB ? zulGurub : none;
}
// ZG Edge of Madness: end

bool IsNeverDispelAura(uint32 casterEntry, uint32 spellId)
{
    // ZG Jeklik: begin
    if (casterEntry == NPC_JEKLIK && spellId == SPELL_JEKLIK_CURSE_OF_BLOOD)
        return true;
    // ZG Jeklik: end
    // ZG Venoxis: begin
    // What is left of Holy Fire once it has hit is 500 over eight seconds on the tank, every eight
    // to twelve seconds: a dispel costs a healer as much as the heal and does nothing else.
    if (casterEntry == NPC_ZG_VENOXIS && spellId == SPELL_ZG_VENOXIS_HOLY_FIRE)
        return true;
    // ZG Venoxis: end
    // Kazzak's Thunderclap is dispellable and comes from a world boss, so the rule that accepts
    // every such debuff takes it -- on every melee, every seven to twelve seconds, for the whole
    // fight. That is Garr's Magma Shackles again, the priests' mana spent on a slow, and a Dispel
    // Magic cast at the tank may take it instead of a Twisted Reflection next to it.
    // ZG Jin'do: begin
    // Delusions of Jin'do is what lets its carrier see his shades and do them damage. Every mage
    // and druid would take it off at once, and the shades would then pile up unkillable.
    if (casterEntry == NPC_JINDO && spellId == SPELL_JINDO_DELUSIONS)
        return true;
    // ZG Jin'do: end
    // ZG Gahz'ranka: begin
    // Frost Breath leaves a ten second slow on a tank who is standing still.
    if (casterEntry == NPC_GAHZRANKA && spellId == SPELL_GAHZRANKA_FROST_BREATH)
        return true;
    // ZG Gahz'ranka: end
    return casterEntry == NPC_LORD_KAZZAK && spellId == SPELL_KAZZAK_THUNDERCLAP;
}

bool IsKeptDebuff(uint32 spellId)
{
    // ZG Jin'do: begin
    return spellId == SPELL_JINDO_DELUSIONS;
    // ZG Jin'do: end
}

uint8 GetResistBuffSchool(uint32 creatureEntry)
{
    // Shadow Bolt Volley, Void Bolt and the Mark's explosion are shadow: about nine tenths of the
    // damage the raid takes from him. Shadow Protection's sixty points are about fourteen percent
    // off each of those at level 63, some 43,000 of healing over a minute's fight.
    if (creatureEntry == NPC_LORD_KAZZAK)
        return SPELL_SCHOOL_SHADOW;
    // ZG Jin'do: begin
    // Delusions and the shades' Shadow Shock are shadow, half or more of what his raids take.
    if (creatureEntry == NPC_JINDO)
        return SPELL_SCHOOL_SHADOW;
    // ZG Jin'do: end
    return SPELL_SCHOOL_NORMAL;
}

std::vector<uint32> const& GetResistBuffEntries()
{
    static std::vector<uint32> const entries = { NPC_LORD_KAZZAK, NPC_JINDO };
    return entries;
}
