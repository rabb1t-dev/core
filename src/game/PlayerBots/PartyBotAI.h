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

#ifndef MANGOS_PARTYBOTAI_H
#define MANGOS_PARTYBOTAI_H

#include "CombatBotBaseAI.h"
#include "DungeonTactics.h"
#include "Group.h"
#include "ObjectAccessor.h"
#include <deque>
#include <map>

class DynamicObject;

// Where a designated puller has got to. Firing is its own step rather than part of the approach
// because a ranged attack does not leave the weapon the moment it is asked for: it is an auto repeat
// spell that fires on the weapon timer, and moving cancels it. A puller that turned for home as soon
// as it had cast would arrive back with the group having pulled nothing at all.
// Walk to where the order was given, shoot from there, wait for the mob to commit, walk it to the
// tank. Closing is a separate phase from approaching rather than a branch inside it, because the two
// walk in opposite directions: sharing a phase, arriving at the anchor and then setting off towards
// the mob reads as having left the anchor, and the puller paces between the two.
// Onyxia's fight, as the bots read it. See PartyBotOnyxia.cpp.
enum OnyxiaPhase : uint8
{
    ONY_PHASE_NONE    = 0,
    ONY_PHASE_GROUND  = 1,  // above 65 percent
    ONY_PHASE_TAKEOFF = 2,  // the walk to the takeoff point and the lift; she casts nothing
    ONY_PHASE_AIR     = 3,  // hovering
    ONY_PHASE_LANDING = 4,  // the landing flight; threat has just been reset
    ONY_PHASE_GROUND3 = 5,  // on the ground below 40 percent
};
struct OnyxiaPlan;

enum PartyBotPullPhase
{
    PULL_PHASE_NONE,
    PULL_PHASE_APPROACH,
    PULL_PHASE_CLOSE,
    PULL_PHASE_FIRE,
    PULL_PHASE_RETURN,
};

class PartyBotAI : public CombatBotBaseAI
{
public:

    // The attack command on a boss whose adds are held and banished (Garr), before the pull: plans
    // the whole raid's opening and starts it. False when the target is not such a boss or the
    // fight has already begun, and the command then does what it always did.
    static bool StartPackOpener(Group* pGroup, Creature* pBoss, Player* pLeader, std::string* pRefusal = nullptr);

    PartyBotAI(Player* pLeader, Player* pClone, CombatBotRoles role, uint8 race, uint8 class_, uint8 level, uint32 mapId, uint32 instanceId, float x, float y, float z, float o)
        : CombatBotBaseAI(), m_race(race), m_class(class_), m_level(level), m_mapId(mapId), m_instanceId(instanceId), m_x(x), m_y(y), m_z(z), m_o(o)
    {
        m_role = role;
        m_leaderGuid = pLeader->GetObjectGuid();
        m_cloneGuid = pClone ? pClone->GetObjectGuid() : ObjectGuid();
        m_updateTimer.Reset(2000);
    }
    PartyBotAI(Player* pLeader, uint32 mapId, uint32 instanceId, float x, float y, float z, float o)
        : CombatBotBaseAI(), m_mapId(mapId), m_instanceId(instanceId), m_x(x), m_y(y), m_z(z), m_o(o)
    {
        m_role = ROLE_INVALID;
        m_leaderGuid = pLeader->GetObjectGuid();
        m_updateTimer.Reset(2000);
    }

    bool OnSessionLoaded(PlayerBotEntry* entry, WorldSession* sess) final;
    void OnPlayerLogin() final;
    void UpdateAI(uint32 const diff) final;
    void OnPacketReceived(WorldPacket const* packet) final;
    // Asked rather than answered for. UpdateLootRolls votes on this bot's behalf, one roll per
    // tick, after DecideLootRoll has scored the item and after any person in the group has had
    // their say.
    bool AnswersLootRollsItself() const final { return true; }
    // The vote this bot would cast on a roll, for an item handed out from somebody's bags rather
    // than dropped (a boss chest the leader looted): .raidguild give <from> auto.
    RollVote JudgeHandedOutItem(Roll const* pRoll) const { return DecideLootRoll(pRoll); }

    void CloneFromPlayer(Player const* pPlayer);
    bool AddToPlayerGroup();

    bool CanTryToCastSpell(Unit const* pTarget, SpellEntry const* pSpellEntry) const final;
    // Deliberately hides the non-virtual base version rather than overriding it, so that every
    // cast the party bot rotations make goes through the rank choice below while the casts the
    // shared bot code makes for itself, which are buffs and heals, carry on unchanged.
    SpellCastResult DoCastSpell(Unit* pTarget, SpellEntry const* pSpellEntry);
    bool IsOverThreatCeiling(Unit const* pTarget) const;
    // Which tank owns which target, so that a raid's worth of tanks does not all claim the
    // exemptions written for the single tank of a five man.
    bool IsAssignedTankFor(Unit const* pTarget) const;
    bool ShouldDumpThreatWithFeignDeath(Unit* pTarget) const;
    bool IsApproachAnywayTarget(Unit const* pTarget) const;
    bool ShouldChargeToPull() const;
    bool IsWorthALongCooldownCC(SpellEntry const* pSpellEntry, Unit const* pTarget) const;
    bool HasManaToSpendOnAbsorbs() const;
    bool HasManaWorthCastingWith() const;
    bool IsWandHeldBackByMana() const;
    bool IsFireSpecMage() const;
    bool IsFirstScorchMage() const;
    bool ShouldCloseOn(Unit const* pVictim, float castingRange) const;
    mutable time_t m_lastWandHoldLog = 0;
    // Last time this bot reported bailing out of its tick before the rotation ran.
    mutable time_t m_lastIdleBailLog = 0;
    // Throttle for the line explaining a rotation that reached its nukes and cast none.
    mutable time_t m_lastNukeRefusalLog = 0;
    void LogIdleBail(char const* reason) const;

    // -- the "why did this bot do nothing" instrumentation --------------------------------------
    //
    // Two mages froze for a whole fight and it took fifteen passes over the log to find out why,
    // because every one of the twenty odd early returns above a rotation returned in silence and
    // the per-tick line looked identical whether the rotation had run or not. These three members
    // close that: the gate that took the tick records its own name, the rotation records that it
    // ran, and the end of UpdateAI compares the two.

    // The name of the last gate to consume a tick before the rotation. A literal, never freed.
    mutable char const* m_lastBailGate = "none";
    // Set by the class dispatch, cleared at the top of every tick. False at the end of a tick in
    // which the bot held a live hostile target means no rotation ran at all, which is a bug every
    // time: that is the state where a bot stands at full mana next to a fight it never joins.
    mutable bool m_rotationRan = false;
    // Throttle for that report.
    mutable time_t m_lastNoRotationLog = 0;
    // How long the bot has been holding a target without casting, swinging or moving, so a stall
    // reads as a stall in the log rather than as an absence of lines.
    mutable uint32 m_idleSince = 0;
    mutable time_t m_lastStuckLog = 0;
    // Where the bot was on the previous tick line, so the log can report displacement rather than
    // the movement *flag*. IsStopped reads 1 for a bot with a chase generator whose spline has
    // finished, which is exactly the frozen case, so "moving=1" was reported for bots that a
    // person watching the game could see standing still.
    mutable float m_lastTickX = 0.0f;
    mutable float m_lastTickY = 0.0f;
    mutable bool m_haveLastTickPos = false;
    void LogRotationStall() const;
    // The fight ledger's lifecycle: opened when the bot or its group enters combat, time charged
    // to generator, gate and reach every update, written as a fightsum line once both have been
    // out of combat for a few seconds.
    void UpdateFightLedger();
    void EmitFightSummary();
    // On the group's main tank only: every mob fighting the group, and a line each time one
    // changes whom it is attacking, with the threat that decided it.
    void TrackAggroChanges();
    std::map<uint32, uint64> m_aggroVictims;      // creature guid low -> victim guid
    uint32 m_lastAggroScan = 0;

    // The resistance set this bot is wearing, if any, ordered by `.raidguild resist on|off`. The
    // order is kept and applied once the bot is out of combat, because armour cannot be changed in
    // it. A target of zero is the everyday gear.
    bool GetResistSetWant(uint8& school, float& target) const override;
    void SetResistanceSet(uint8 school, uint16 target, char const* boss);
    void UpdateResistanceSet();
    uint8 ResistRoleBit() const;
    uint8 m_resistSchool = 0;
    uint16 m_resistTarget = 0;
    bool m_resistPending = false;
    std::string m_resistBoss;
    // When the current wand refusal began, so it can be bounded rather than held for ever.
    uint32 m_wandHoldSince = 0;
    // Whether the group has stopped in front of a pull, and since when the leader has stood still.
    bool IsSettledBeforePull();
    uint32 m_leaderStillSince = 0;
    bool TryFreezingTrapSequence();
    void EndTrapAttempt(uint32 now);
    bool ShouldReserveGlobalCooldownForInterrupt(Unit const* pVictim) const;
    Unit* FindSummonWorthTrapping(float radius) const;

    // When the current feign-and-trap attempt began, and when the hunter may try another. Both
    // zero when no attempt is running. The deadline these carry is what makes the sequence
    // unable to livelock the way the removed version did.
    uint32 m_feignUntil = 0;
    uint32 m_trapAttemptStart = 0;
    uint32 m_trapStandDownUntil = 0;

    bool IsInOpeningRamp(Unit const* pTarget) const;
    void HoldOpeningSwings(Unit const* pTarget);
    // A boss that wiped its own threat (Gate of Shazzrah) and is not yet back on a tank with
    // threat of its own. Everybody else adds nothing to it until then, swings included.
    bool IsWaitingForTankAfterWipe(Unit const* pTarget) const;
    void HoldSwingsForTank(Unit const* pTarget);
    mutable ObjectGuid m_wipeHoldGuid;
    mutable uint32 m_wipeHoldSinceMs = 0;
    float GetThreatPullRatio(Unit const* pTarget) const;
    Player* GetThreatReferencePlayer(Unit const* pTarget) const;
    float GetThreatHeadroom(Unit const* pTarget) const;
    float EstimateSpellThreat(Unit const* pTarget, SpellEntry const* pSpellEntry) const;
    SpellEntry const* PickRankForThreat(Unit const* pTarget, SpellEntry const* pSpellEntry) const;
    Player* GetPartyLeader() const;
    bool WaitForOfflineLeader();
    bool AttackStart(Unit* pVictim);
    Unit* SelectAttackTarget(Player* pLeader) const;
    Unit* SelectPartyAttackTarget() const;
    bool CanInterruptWith(SpellEntry const* pSpellEntry, Unit const* pTarget) const;
    bool IsIgnoredByParty(Unit const* pEnemy) const;

    // ZG trash: begin
    // A Mad Servant while the last one's portal or voidwalkers are still up. The first is the
    // group's answer, the same for every bot; the second is this bot's, and a tank still holds them.
    bool IsServantWaiting(Unit const* pEnemy) const;
    bool IsWaitedOut(Unit const* pTarget) const override;
    // Stops this bot and its pet on a Servant that has just become one to leave alone.
    void DropWaitingServant();
    mutable uint32 m_servantScanMs = 0;
    mutable bool m_servantsWait = false;
    mutable std::map<ObjectGuid, uint32> m_madPortalSeen;
    // ZG trash: end

    // Something hitting this bot that the instance leaves to whoever it hits. See
    // DungeonTactics::selfDefenceOnlyEntries.
    Unit* SelectSelfDefenceAttacker() const;
    // ZG Edge of Madness: begin
    // This damage dealer's share of the one-hit summons that are up (IsSplitKillAdd), or nullptr.
    Unit* SelectSplitKillAdd() const;
    mutable uint32 m_splitAddScanMs = 0;
    mutable ObjectGuid m_splitAddGuid;
    // A boss that has vanished mid-fight and not come back yet (GetVanishingBosses).
    Creature* FindVanishedBoss() const;
    mutable uint32 m_vanishScanMs = 0;
    mutable ObjectGuid m_vanishedBossGuid;
    // Keeps the bot off the leader's heels while one is gone, and walks it to the main tank. The
    // walk reports true while it is under way.
    void RefreshVanishPin();
    bool GatherWhileBossVanished();
    uint32 m_vanishWalkMs = 0;
    // ZG Edge of Madness: end

    // ZG Jin'do: begin
    // The shade a damage dealer carrying Delusions should be killing, or nullptr.
    Unit* SelectCursedShade() const;
    // Run back to the raid from the troll pit his Banish drops a player in.
    bool ReturnFromJindoPit();
    bool m_jindoPitReturn = false;
    // ZG Jin'do: end

    // An intercept the instance leaves to the damage dealers, which the tank neither taunts nor
    // walks to. See DungeonTactics::interceptSparesTank.
    bool IsLeftToDamageDealers(Unit const* pEnemy) const;
    bool IsKeptFromAreaDamage(Unit const* pEnemy) const override;
    bool IsSummonWorthLeavingBossFor(Unit const* pAdd, bool logIt = true) const;
    Unit* FindSuspendedSummonNearby(float radius) const;
    Unit* FindFocusTotemForPet(float radius) const;

    // Instance tactics, and the generic combat behaviour that measuring one instance exposed as
    // missing everywhere. Only GetTacticalStandoff and the escort pair read m_tactics; the rest are
    // ungated, because nothing about interrupting a heal or finding a firing line is particular to
    // one dungeon.
    void RefreshDungeonTactics();
    float GetTacticalStandoff(Unit const* pTarget) const final;
    Unit* GetDispelUrgencyCentre(float& radius) const final;
    bool PurgeBossBuff();
    float GetMeleeChaseAngle(Unit const* pVictim) const override;
    bool MeleeFallsBackToFront(Unit const* pVictim) const override;
    bool WouldLeaveHeldGround(float x, float y, float z) const final;
    // The other half of a hold line: get back on it after something threw the bot off.
    bool ReturnToHeldGround();
    // Whether this bot could fight this target at all without leaving the ground it holds.
    bool CanEngageFromHeldGround(Unit const* pTarget) const;
    // Step into sight of a party member the healer can reach but cannot see.
    bool RecoverHealLineOfSight();
    std::vector<uint32> const* GetApproachAnywayEntries() const final;
    bool GetFightAnchor(Unit const* pVictim, float& x, float& y, float& z,
                        float& radius) const final;
    bool IsEngagedWithGroup(Unit const* pEnemy) const;
    void SetGroupAttackOrder(ObjectGuid guid);
    void InterceptOnSight();
    Unit* FindBestAreaSpellCenter(float range, float radius, uint32& count) const;
    bool IsFrostNovaPileInReach() const;
    bool TryConeOfCold(uint32 minInCone, bool fodderOnly);
    // A fight against a stream of weak mobs rather than a pack: several non-elites engaged at once.
    static bool IsSwarmFodder(Unit const* pEnemy);
    bool IsInSwarmArea() const;
    bool IsSwarmFight() const;
    // ZG Arlokk: begin
    static bool IsStreamedAddUnit(Unit const* pUnit);
    // Who fights what while a boss's stream of weak adds is up; pDesired when it has no opinion.
    Unit* SelectStreamedFightTarget(Unit* pDesired, Unit* pCurrent) const;
    // ZG Arlokk: end
    // The Lyceum stack: the leader the bot stands on, how far it may stray, and the rules built on it.
    Player* GetSwarmStackAnchor() const;
    float GetSwarmLeash() const;
    bool RefusesChaseFromStack(Unit const* pVictim) const final;
    Unit* SelectSwarmTarget(Player const* pAnchor, Unit* pCurrent) const;
    bool KeepSwarmStack();
    void ResupplyForSwarm();
    void LogSwarmMageCast(SpellEntry const* pSpell, uint32 fodder, uint32 loose) const;
    bool WouldSpellPullUnengagedElite(Unit const* pTarget, SpellEntry const* pSpellEntry) const;
    void ClearGroupAttackOrder();
    bool HasThreatOnGroup(Unit const* pEnemy) const;
    Unit* SelectControlledLeftoverTarget() const;
    bool IsAnotherEnemyFighting(Unit const* pExcept) const;
    bool ReleaseBanishOnLastEnemy();
    bool IsUnderOrdersAgainst(Unit const* pTarget) const;
    bool IsTargetInCurrentFight(Unit const* pTarget) const;
    Unit* SelectGroupFocusTarget() const;
    bool CrowdControlOffFocus();
    void GetInterruptSpells(std::vector<SpellEntry const*>& out) const;
    uint32 GetInterruptPriority(Unit const* pCaster) const;
    uint32 ScoreFocusCandidate(Unit const* pEnemy) const;
    uint32 GetWorstKnownCastPriority(Unit const* pEnemy) const;
    uint32 GetPowerReservedForInterrupt(Powers powerType, SpellEntry const* pSpellEntry) const;
    bool IsAnythingNearbyWorthInterrupting() const;
    Unit* SelectInterruptTarget(SpellEntry const* pInterruptSpell, uint32 minPriority,
                                bool mayPreempt) const;
    bool InterruptHostileCasters();

    // A healer the instance table says must never land a heal (Princess Moira). Two bots with a
    // ready interrupt are kept within reach of it ahead of each heal, and any bot in reach with an
    // interrupt ready stops the cast the moment it starts, its own cast cancelled if need be.
    Creature* FindHealerToInterrupt() const;
    bool IsHealerToInterrupt(Unit const* pEnemy) const;
    bool IsGuardingHealer(Unit const* pHealer) const;
    SpellEntry const* GetReadyInterruptFor(Unit const* pTarget, float& reachGap) const;
    bool TryInterruptWatchedHeal();
    bool UpdateHealGuard();
    void EndHealGuard();
    bool m_healGuarding = false;
    bool m_healGuardChasing = false;
    uint32 m_healWatchLoggedCast = 0;
    mutable uint32 m_healerScanAt = 0;
    mutable ObjectGuid m_healerScanGuid;

    Creature* GetOffTankHold(float& floorPercent) const;
    // The member of a killed-together pack (Core Hounds) this warrior holds, or nullptr.
    Creature* GetPackHoldAssignment() const;
    bool UpdatePackHold(Creature* pHound);
    // A set piece for this bot's class, and nobody else in the group is of a class that wears it.
    bool IsOnlyWearerOfSetPiece(ItemPrototype const* pProto) const;
    bool StepClearOfDyingBurst();
    // ZG Jeklik: begin
    // A tank the boss is not on, out of its timed area fear before it lands (DungeonTimedFear).
    bool StepClearOfTimedFear();
    ObjectGuid m_timedFearBoss;
    uint32 m_timedFearSeen = 0;     // the boss's combat time, in seconds, when the last one landed
    uint32 m_timedFearStepMs = 0;
    // ZG Jeklik: end
    Creature* GetPackBossHold() const;
    bool HoldPackBoss();
    bool CoverPackBoss();
    bool KeepHeldOutOfZone();
    bool WandIntoReflection();
    // Azuregos: begin
    void StopCastIntoReflection();
    Creature* FindNoCombatResurrectionBoss() const;
    bool CoversStunnedMainTank(Unit const* pVictim) const;
    bool TauntSplitRingBoss();
    // Azuregos: end
    time_t m_lastPackCoverLog = 0;
    ObjectGuid m_packCoverArmed;
    bool BanishPackAdds();
    bool RefreshPackBanish();
    bool GetOpenerPlace(Creature const* pBoss, float& x, float& y, float& z) const;
    bool IsHeldPackAdd(Creature const* pAdd) const;
    ObjectGuid m_banishPackGuid;
    ObjectGuid m_banishReleasedGuid;
    // Since when the only adds left are banished ones waiting for the raid to be ready.
    uint32 m_banishReleaseWaitMs = 0;
    uint32 m_banishCastMs = 0;
    // When the last leftovercombat line was written, so a healer re-entering combat on every heal
    // of a debuffed pet logs it twice a minute rather than every tick.
    uint32 m_leftoverCombatLogMs = 0;
    uint32 m_banishWalkMs = 0;
    // The pack opener: see StartPackOpener.
    bool UpdatePackOpener();
    bool IsPackOpenerReady() const;
    bool IsPackOpenerGo(Creature const* pBoss) const;
    bool IsPackOpenerSetUp() const;
    bool WalkToOpenerSpot(float x, float y, float z);
    void EndPackOpener(char const* why);
    uint32 GetOpenerShotAge() const;
    // A damage warrior carrying a shield, who can hold a Garr add when the tanks run out.
    static bool IsReserveTank(Player* pPlayer);
    bool PrepareReserveTank();
    void RestoreReserveTankWeapon();
    uint16 m_reserveSwapPos = 0;
    // One healer per add holder: see HealAssignedHolder.
    Player* GetAssignedHolder() const;
    bool HealAssignedHolder();
    bool ShieldBanishKeeper();
    bool ShieldBombCarrier();
    void AssignOpenerAdds(Creature* pBoss);
    enum PackOpenerJob : uint8 { OPENER_NONE, OPENER_PULL, OPENER_TANK, OPENER_BANISH };
    ObjectGuid m_openerBoss;
    ObjectGuid m_openerTarget;
    uint32 m_openerSince = 0;
    uint32 m_openerGoMs = 0;
    uint32 m_openerFireMs = 0;
    uint32 m_openerShotMs = 0; // set on every bot of the plan by the main tank the moment it fires
    float m_openerAlong = 0.0f;
    float m_openerAcross = 0.0f;
    uint32 m_openerMoveMs = 0;
    bool m_openerGo = false;
    bool m_openerPulled = false;
    PackOpenerJob m_openerJob = OPENER_NONE;
    float m_openerX = 0.0f, m_openerY = 0.0f, m_openerZ = 0.0f;
    float m_openerBackX = 0.0f, m_openerBackY = 0.0f, m_openerBackZ = 0.0f;
    uint32 m_burstStepSince = 0;
    mutable ObjectGuid m_packHoldGuid;
    mutable uint32 m_packHoldCheckedMs = 0;
    mutable uint32 m_streamSwarmCheckedMs = 0;  // IsSwarmFight, ZG Arlokk
    mutable bool m_streamSwarm = false;
    time_t m_lastPackPileMove = 0;
    time_t m_lastPackHoldLog = 0;
    bool UpdateOffTankHold();
    time_t m_lastOffTankLog = 0;
    Unit* SelectPeelTarget() const;
    bool PeelForTheHealer();

    // Step clear of anything nobody has pulled that this bot is standing too close to. The only
    // rule here that moves a bot for a reason outside the fight it is in, and the answer to
    // trouble that walks up to a bot rather than the other way round.
    bool AvoidUnpulledNeighbours();

    // Whether a taunt is available to use on this target this instant. Asked before a tank
    // considers peeling with its body, because a taunt does the same job from where it stands.
    bool HasTauntReadyFor(Unit const* pTarget) const;
    void FindGuardedEscorts(std::vector<Creature*>& out) const;
    Creature* FindGuardedEscort() const;
    Unit* SelectEscortAttackTarget() const;
    Unit* GetGuardedEscort() const override;
    bool RecoverLineOfSight();
    // One rule for every caster and healer: do not stand in a melee arc a raid boss can swing
    // through. Shared rather than per class, because half the rotations had their own version of
    // this and the other half had none.
    bool BackOutOfMeleeRange();

    // Walk a caster or healer back out to the distance the instance table asks for.
    //
    // Separate from BackOutOfMeleeRange because the two are about different things and only one
    // of them existed. That rule answers "something can swing at me"; this answers "I am inside
    // the radius of an area effect this creature is known to have", which is a fact about the
    // creature rather than about reach, and no amount of melee logic sees it.
    bool HoldTacticalStandoff();

    // Walk the healer to the spot the instance table names for this fight, while that spot is
    // still clear of the creature and in reach of the tank. See DungeonCreatureTactic::healerSpotX.
    bool HoldHealerSpot();

    // A cast aimed at this bot that the instance tactics say to break line of sight against, or
    // null when there is none, when it is aimed at somebody else, or when the bot is already out
    // of sight and so has nothing left to do about it.
    Unit* FindCastToBreakSightFrom() const;
    // Step out of sight of it. True whenever the bot is walking to cover or already there, so that
    // the rest of the tick is left alone until it is done.
    bool TakeCoverFromCast();

    // The patch of hostile ground this bot is standing in, or null. Named by the instance table
    // rather than judged from the spell, because "damaging area aura on the floor" also describes
    // the party's own Blizzard and every totem pulse.
    bool FindGroundHazardUnderfoot(float& hazardX, float& hazardY, float& hazardRadius,
                                   uint32& hazardSpell) const;
    // Walk out of it. True whenever the bot is on its way out or has just set off, so the rest of
    // the tick is left alone until it is clear.
    bool StepOutOfGroundHazard();
    // ZG Venoxis: begin
    // Holding a creature with named tank spots (DungeonCreatureTactic::dragSpots): the tank walks it
    // to the first, and to the next clear one when a ground hazard reaches where it is; the melee
    // on it leave the hazard towards the tank's spot. True while the walk is under way.
    bool DragBossToSpot();
    // The creature being held on its spots, which spot, and when the walk to it began (0 for none).
    ObjectGuid m_dragBossGuid;
    uint32 m_dragSpotIndex = 0;
    uint32 m_dragWalkMs = 0;
    // ZG Venoxis: end

    // The spread radius of whichever spread aura from the instance tactics the unit carries, or 0.
    float SpreadRadiusCarriedBy(Unit const* pUnit) const;
    // Step clear of an ally carrying one. True while the step is under way.
    bool SpreadFromMarkedAlly();
    // The circle others are stepping out of right now round this ally, or zero.
    float ActiveSpreadRadius(Player const* pAlly) const;
    // A melee bot's victim stands inside such a circle (a tank carrying Living Bomb).
    bool IsVictimInCarrierCircle(Unit const* pVictim) const;
    uint32 m_spreadSince = 0;

    // Out of a boss's self-centred pulse (Geddon's Inferno and Armageddon) and kept out until it
    // ends. True while walking or waiting outside it.
    bool EscapeBossPulse();
    // ZG Mandokir: begin
    // The living boss of the map's watch spell (GetWatchSpell), searched for at most once a second.
    Creature* FindWatchBoss() const;
    // Named by it, this bot does nothing at all until the aura ends; true while that lasts. Every
    // bot also drops the heals over time the named player has on it, whose ticks are his threat.
    bool HoldWhileWatched();
    // A spell that would go on ticking threat for its caster into a later watch.
    bool TicksIntoWatch(Unit const* pTarget, SpellEntry const* pSpellEntry) const;
    mutable ObjectGuid m_watchBossGuid;
    mutable uint32 m_watchBossSearchMs = 0;
    uint32 m_watchedMs = 0;
    bool m_watchAuraSeen = false;
    bool m_watchFeinted = false;
    // ZG Mandokir: end
    Unit* FindPulsingBoss(float& radius, bool* pIsRing = nullptr) const;
    bool IsPulsingOrLingering(Unit const* pUnit) const;
    // Ranged and healers spread round a ring boss rather than standing in one clump.
    bool SpreadOnRing(Unit const* pBoss, float clear);
    uint32 m_ringSpreadMs = 0;
    // ZG Gahz'ranka: begin
    // The tank of a ring boss with a home takes him back to it when a threat reset has moved him,
    // and stands on the raid's side of him so the healers reach it from outside the ring. True on
    // a tick spent walking there.
    bool LeadRingBossHome();
    uint32 m_ringLeadMs = 0;
    bool m_ringLeadWalking = false;
    // ZG Gahz'ranka: end
    // This bot's slot on a ring round a boss, shared by the pre-pull stage and the in-fight spread
    // so the two agree: every ranged member and healer in the group, by guid, evenly round the
    // circle from due east. False when this bot is not one of them.
    bool GetRingSlotAngle(float& angle, uint32* pIndex = nullptr, uint32* pCount = nullptr) const;
    // The walk a pulse escape or ring spread is on, put back after casting instants on the way.
    float m_pulseWalkX = 0.0f, m_pulseWalkY = 0.0f, m_pulseWalkZ = 0.0f;
    void CastInstantsOnPulseWalk();
    // Pre-pull ring (.raidguild start shazzrah): walk to this bot's slot round the boss and wait
    // there until he is fought. True while it took the place of the follow.
    bool UpdateRingStage();
    ObjectGuid m_ringStageBoss;
    float m_ringStageX = 0.0f, m_ringStageY = 0.0f, m_ringStageZ = 0.0f;
    bool m_ringStageSpotSet = false;
    // A timed raid-wide interrupt (DungeonCreatureTactic::lockoutFirstMinMs): the window it is
    // predicted in, as WorldTimer milliseconds, zero when none applies to this bot. Casts with a cast
    // time that would still be going inside it are refused.
    void UpdateLockoutWindow();
    // Ranged and healers apart from each other while a creature with allySpreadRadius is fought.
    bool SpreadFromAllies();
    uint32 m_allySpreadMs = 0;
    bool m_allySpreadWalking = false;
    // ZG Hakkar: begin
    // The siphon cycle: one Son of Hakkar fetched, held beside his tank, and killed with the whole
    // raid in its blood shortly before each Blood Siphon. The plan is shared by the group; these are
    // this bot's copy of it, taken every tick.
    void UpdateHakkarPlan();
    bool PickHakkarSon(Creature* pBoss, ObjectGuid& son, ObjectGuid& puller, bool& engaged) const;
    ObjectGuid PickHakkarEscort(Creature const* pBoss, ObjectGuid puller) const;
    // Walks this bot in to the Son. True only while walking.
    bool UpdateHakkarFight();
    // Keeps the healer sent with the puller in reach of them. True only while walking.
    bool UpdateHakkarEscort();
    // What a damage dealer shoots, or null to leave the ordinary pick alone.
    Unit* SelectHakkarTarget(Unit* pPicked) const;
    bool IsHakkarSonToKill(Unit const* pTarget) const;
    // A Son that is not up on the platform yet and is somebody else's to bring.
    bool IsHakkarSonOnItsWay(Unit const* pTarget) const;
    // The tank the damage dealers measure their threat against: the one who has him next.
    Player* GetHakkarThreatReference(Unit const* pBoss) const;
    ObjectGuid m_hakkarSon;
    ObjectGuid m_hakkarPuller;
    // The puller this healer goes with, empty for everybody else.
    ObjectGuid m_hakkarEscorted;
    bool m_hakkarEscortWalking = false;
    bool m_hakkarGather = false;
    bool m_hakkarKill = false;
    bool m_hakkarWalking = false;
    float m_hakkarX = 0.0f, m_hakkarY = 0.0f, m_hakkarZ = 0.0f;
    // ZG Hakkar: end
    uint32 m_lockoutWindowStartMs = 0;
    uint32 m_lockoutWindowEndMs = 0;
    uint32 m_lockoutLogMs = 0;
    // A melee bot carrying a curse no decurser can reach walks out to one.
    bool SeekDecurse();
    uint32 m_seekDecurseSinceMs = 0;
    // Instead of following someone who stands inside a pulsing boss's circle: the edge of it on
    // this bot's side, or stay put there. True when it took the place of the follow.
    bool ApproachPulseEdgeInstead(Unit const* pTarget, bool* pMoved = nullptr);
    mutable uint32 m_pulseCacheMs = 0;
    mutable ObjectGuid m_pulseCacheGuid;
    mutable float m_pulseCacheRadius = 0.0f;
    mutable bool m_pulseCacheIsRing = false;
    // The last boss seen with a pulse aura, for the linger after the aura drops.
    mutable ObjectGuid m_pulseSeenGuid;
    mutable uint32 m_pulseSeenMs = 0;
    mutable float m_pulseSeenRadius = 0.0f;
    uint32 m_pulseEscapeSince = 0;
    ObjectGuid m_pulseHomeBoss;
    float m_pulseHomeX = 0.0f, m_pulseHomeY = 0.0f, m_pulseHomeZ = 0.0f;
    time_t m_lastPulseLog = 0;

    // The carrier of a run-out aura (Geddon's Living Bomb) walking clear of the raid. True while
    // walking or standing clear.
    // A mana-gated spread aura's carrier drinks while its mana is short. See DungeonSpreadAura.
    bool DrinkForManaBomb();
    bool CarryBombAway();
    bool m_bombSpotValid = false;
    float m_bombX = 0.0f, m_bombY = 0.0f, m_bombZ = 0.0f;
    uint32 m_bombWalkMs = 0;
    time_t m_lastBombLog = 0;
    // Whether this unit is what some creature in a fight is hitting, so it cannot walk off without
    // taking the creature with it.
    static bool IsHoldingAnEnemy(Unit const* pUnit);
    // Refuses an attack order on a boss that is standing too near another boss nobody is fighting.
    static bool IsPullTooCloseToAnotherBoss(Creature const* pBoss, std::string* pWhy);

    // Get out of the front of a creature whose tactics give it a frontal cone, unless this bot is
    // the one it is facing on purpose. True while the walk is under way.
    bool StayOutOfFrontalCone();

    // Onyxia. One plan per instance places the whole raid for the state the fight is in; each
    // bot walks to its spot and fights from it. See PartyBotOnyxia.cpp.
    Creature* FindOnyxia() const;
    bool OnyxiaIsAirborne(Creature const* ony) const;
    OnyxiaPhase OnyxiaPhaseOf(Creature const* ony) const;
    // Phase 2. She hovers with no tank; ranged burn her and Fireball threat is the mechanic.
    bool OnyxiaRangedIgnoresThreat(Unit const* pTarget) const;
    // This shaman's subgroup contains the raid's main tank. Totems only pulse on that party.
    bool ShamanServesMainTank() const;
    // That shaman's feet belong to the Onyxia plan, not to the caster standoff.
    bool ShamanTotemAnchored() const;
    void RefreshOnyxiaDamageHold();
    bool OnyxiaAreaWouldHitHer(Unit const* pTarget, SpellEntry const* pSpell) const;
    // The hover point she is breathing from, or -1.
    int OnyxiaActiveBreath(Creature const* ony) const;
    bool OnyxiaPointInBreath(float x, float y) const;
    bool UpdateOnyxiaFight();
    bool OnyxiaSavesDamageCooldowns() const;
    bool OnyxiaDeathWishAllowed() const;
    bool OnyxiaOwnsFeet(Unit const* victim) const;
    bool KeepsOnyxiaWhelp(Unit const* victim) const;
    bool OnyxiaDotOutlastsLanding(Unit const* target, SpellEntry const* spell) const;
    bool TryOnyxiaFireProtection();
    void OnyxiaBuildGrid(OnyxiaPlan& plan) const;
    void OnyxiaBuildPlan(OnyxiaPlan& plan, Creature* ony, OnyxiaPhase phase, int hover,
                         float ox, float oy) const;
    OnyxiaPlan* OnyxiaCurrentPlan(Creature* ony, OnyxiaPhase phase);
    void OnyxiaForgetPlan();
    bool OnyxiaSegmentSafe(OnyxiaPlan const& plan, Creature const* ony, OnyxiaPhase phase,
                           float ax, float ay, float bx, float by) const;
    bool OnyxiaWalkTo(OnyxiaPlan const& plan, Creature const* ony, OnyxiaPhase phase,
                      float x, float y, float z, char const* why);
    void OnyxiaStand(Creature const* ony);
    bool OnyxiaNearestClear(OnyxiaPlan const& plan, Creature const* ony, OnyxiaPhase phase,
                            int breath, float& x, float& y, float& z) const;
    Unit* OnyxiaPickWhelp(OnyxiaPlan const& plan, Creature const* ony, OnyxiaPhase phase,
                          float campX, float campY, int breath) const;
    // Phase 3: whelps loose on healers and casters. Two mages AoE them, the nearest damage
    // dealers peel the rest. True when the tick was spent on it.
    bool OnyxiaHandleLooseWhelps(OnyxiaPlan const& plan, Creature* ony, OnyxiaPhase phase, bool& bail);

    // A boss fought from a fixed plan (DungeonBossFormation): Ragnaros. Ordered by
    // .raidguild start, or taken up by itself once the boss is in the room. True while this bot is
    // walking to its spot; standing on it the tick falls through and the bot fights.
    // An order, or "off" (nullptr), which also keeps the bot off the automatic plan until the
    // next order: without that, "off" in his room changed nothing at all.
    void SetFormationOrder(DungeonBossFormation const* pFormation) { m_formationOrder = pFormation; m_formationOff = !pFormation; m_formationSawFight = false; }
    DungeonBossFormation const* GetFormationOrder() const { return m_formationOrder; }
    // The pre-pull ring round a boss that is fought on the move (Shazzrah). Empty guid cancels.
    void SetRingStage(ObjectGuid bossGuid) { m_ringStageBoss = bossGuid; m_ringStageSpotSet = false; }
    bool HasRingStage() const { return !m_ringStageBoss.IsEmpty(); }
    Creature* FindFormationBoss(DungeonBossFormation const*& pFormation) const;
    bool FormationSpotFor(DungeonBossFormation const& f, Creature const* pBoss, bool waiting,
                          float& x, float& y, float& z, uint32& slot, char const*& kind) const;
    void RefreshFormationPin();
    bool UpdateFormationFight();
    bool FormationWalkTo(DungeonBossFormation const& f, float x, float y, float z, char const* why);
    bool FormationPlanRoute(DungeonBossFormation const& f, float tx, float ty, float tz, float clear,
                            std::vector<DungeonFormationSpot>& route);
    bool FormationFollowRoute(char const* why);
    std::vector<DungeonFormationSpot> m_formationRoute;
    size_t m_formationRouteNext = 0;
    float m_formationRouteTX = 0.0f, m_formationRouteTY = 0.0f;
    uint32 m_formationRouteFailMs = 0;
    uint32 m_formationHoldLogMs = 0;
    bool FormationRepullStand(DungeonBossFormation const& f, Creature const* pBoss, uint32 slot,
                              float spotX, float spotY, float spotZ);
    Player* FormationActingTank() const;
    bool IsGroupOrderedOnto(Unit const* pUnit) const;
    float m_formationRepullX = 0.0f, m_formationRepullY = 0.0f, m_formationRepullZ = 0.0f;
    bool m_formationRepullSet = false;
    uint32 m_formationRepullMs = 0;
    DungeonBossFormation const* m_formationOrder = nullptr;
    bool m_formationPinned = false;
    uint32 m_formationLogMs = 0;
    uint32 m_formationWalkMs = 0;
    mutable ObjectGuid m_formationBossGuid;
    mutable uint32 m_formationScanMs = 0;
    mutable bool m_formationSawFight = false;
    bool m_formationOff = false;
    mutable uint32 m_formationSonsMs = 0;
    mutable bool m_formationSons = false;

    // Professions (PartyBotOnyxia.cpp): a miner who mines the deposits the leader walks past, a
    // smith who smelts and crafts at the Black Forge and Anvil, and trades that hand over what
    // was made. Driven by .raidguild gather / craft / buy / offer.
public:
    void SetGather(bool on) { m_gather = on; m_gatherNode.Clear(); m_gatherSkipped.clear(); }
    bool IsGatherOn() const { return m_gather; }
    // Queue casts of a recipe this bot knows; 0 means as many as the reagents allow. Returns the
    // count queued, 0 with why filled in when it cannot be.
    uint32 QueueCraft(uint32 spellId, uint32 count, std::string& why);
    void QueueTradeOffer(uint32 itemEntry, uint32 count) { m_tradeOffers.push_back({ itemEntry, count }); }
    std::vector<std::pair<uint32, uint32>> const& GetTradeOffers() const { return m_tradeOffers; }
    // Walk to the vendor, buy the item and, for plans, learn the recipe they teach.
    bool QueueBuy(Creature const* pVendor, uint32 itemEntry, std::string& why);
    void SetProfessionReporter(ObjectGuid guid) { m_profReportTo = guid; }
private:
    bool UpdateProfessionWork();
    bool UpdateCrafting();
    bool UpdateGathering();
    bool UpdateBuying();
    // True while walking to within range of the object; false once there. Gives up (and sets
    // failed) after twenty seconds without arriving.
    bool ProfessionWalkTo(WorldObject const* pObject, float range, bool& failed);
    uint32 m_buyItem = 0;
    ObjectGuid m_buyVendor;
    void UpdateTradeOffer();
    void ProfessionReport(char const* fmt, ...) const;
    bool m_profBusy = false;
    ObjectGuid m_profReportTo;
    bool m_gather = false;
    ObjectGuid m_gatherNode;
    uint32 m_gatherNodeSinceMs = 0;
    uint32 m_gatherScanMs = 0;
    uint32 m_gatherMined = 0;
    std::vector<ObjectGuid> m_gatherSkipped;
    uint32 m_craftSpell = 0;
    uint32 m_craftLeft = 0;
    uint32 m_craftDone = 0;
    uint32 m_craftWalkSinceMs = 0;
    ObjectGuid m_profWalkTarget;
    std::vector<std::pair<uint32, uint32>> m_tradeOffers;
    ObjectGuid m_tradeOfferedWith;
    uint32 m_tradeSeenMs = 0;
public:
    // The tunnel trash.
    bool HoldForWarderNova();
    bool PullWarderClearOfGroup();
    Unit* FindAggroedWarder() const;
    // Keep a spare one of a creature the instance names out of the fight. See spareControlClass.
    // True on a tick spent casting or closing for it.
    bool HoldSpareUnderControl();
    // Majordomo's Healers: all but the kill target polymorphed, one mage each (GetSheepAddEntry).
    void UpdateSheepPlan() const;
    bool IsSheepHold(Unit const* pTarget) const;
    bool IsSheepKillTarget(Unit const* pTarget) const;
    // The next Healer is still under the sheep its mage put on it while it waited; the group
    // breaks it rather than leaving it the seven seconds the Polymorph has left.
    bool IsControlMeantToBreak(Unit const* pTarget) const override { return IsSheepKillTarget(pTarget); }
    bool HoldSheepAdd();
    mutable uint32 m_sheepCheckedMs = 0;
    mutable ObjectGuid m_sheepKillGuid;
    mutable std::vector<ObjectGuid> m_sheepHeld;
    mutable ObjectGuid m_sheepMine;
    mutable ObjectGuid m_sheepMinePrimary;
    mutable bool m_sheepMineBackup = false;
    uint32 m_sheepLooseSinceMs = 0;
    time_t m_lastSheepLog = 0;
    Creature* SelectSpareToControl(SpellEntry const* pControl, char const** pWhy = nullptr) const;
    Player* GetSpareOffTank() const;
    Creature* GetLooseSpareHold() const;
    // The spare the group kills and the spare the controller holds, fixed for the fight. False
    // until two are fighting; either comes back null once it is dead.
    bool GetSpareRoles(Creature*& pKill, Creature*& pFear) const;
    void AssignSpareRoles(Creature* pKill, Creature* pFear, Unit const* pFearRef) const;
    bool IsSpotInBreatherDanger(float x, float y, float z) const;
    bool IsSpareControlFight() const;
    bool IsHeldByTactics(Unit const* pTarget) const override;
    bool IsHeldByMe(Unit const* pTarget) const;
    bool IsHeldByMyFear(Unit const* pTarget, SpellEntry const* pControl) const;
    void SnapshotSpare(Unit const* pSpare);
    // Before the pull: just outside a spare's aggro radius, so the Fear is a step and a cast away.
    bool StageForSpareControl();
    bool m_spareStaging = false;
    ObjectGuid m_spareStageLogged;
    // The last Fear sent at a spare, to say so when it went out and nothing held.
    ObjectGuid m_spareFearGuid;
    uint32 m_spareFearAt = 0;
    ObjectGuid m_spareGuid;
    bool m_spareWasHeld = false;
    uint32 m_spareHeldSince = 0;
    // Threat on the held one and its health at the last tick it was still held: the break shows up
    // as whose threat rose since then, and an expiry as nobody's.
    std::map<ObjectGuid, float> m_spareThreat;
    float m_spareHp = 0.0f;
    // Set while HoldSpareUnderControl picks and casts, so the opening threat ramp lets it through.
    bool m_spareControlCast = false;
    // Set for the pass ahead of the cone walk: cast if it can from here, never move for it.
    bool m_spareCastOnly = false;
    char const* m_spareWaitReason = nullptr;
    char const* m_spareNoneReason = nullptr;
    // The loose spare this bot holds as the spare off-tank. Kept while it stays loose, so a fear
    // breaking on the other one does not send it chasing.
    ObjectGuid m_spareOtankGuid;

    // The class rotation with cast-time and channelled spells refused, for the walk out.
    void CastInstantsWhileLeavingCone();
    void RunClassRotation();
    uint32 m_frontalConeSince = 0;
    uint32 m_frontalConeSettledSince = 0;
    float m_frontalConeX = 0.0f, m_frontalConeY = 0.0f, m_frontalConeZ = 0.0f;
    bool m_frontalConeInstantsOnly = false;

    // Onyxia. True while this bot must not damage her: the pull, until the main tank has built
    // threat, and the landing. Positive spells (heals, totems) are not touched by it.
    bool m_onyxiaHoldDamage = false;
    bool m_onyxiaHoldLogged = false;
    OnyxiaPhase m_onyxiaPhase = ONY_PHASE_NONE;
    // This bot's duty in the current plan: 0 fight her, 1 whelps, 2 main tank.
    uint8 m_onyxiaDuty = 0;
    ObjectGuid m_onyxiaPeel;   // the phase 3 whelp this bot has turned on
    bool m_onyxiaViaWaypoint = false;
    float m_onyxiaWayX = 0.0f, m_onyxiaWayY = 0.0f;
    uint32 m_onyxiaMoveLogMs = 0;
    // The warder this melee bot is waiting out the first Fire Nova on, and when the wait began.
    ObjectGuid m_warderNovaGuid;
    uint32 m_warderNovaAt = 0;
    // Warder this tank has placed clear of the raid. Holding means stand; the correction
    // flag is the one short step if the raid walks back onto him.
    ObjectGuid m_warderHoldGuid;
    bool m_warderHolding = false;
    bool m_warderCorrectionSpent = false;
    time_t m_warderTankLog = 0;

    // A creature running for help or in a panic, which the instance names as one that must not
    // reach its friends. Null when none is in reach.
    Unit* FindFleeingEnemy() const;
    // Snare, stun or kill it before it arrives. True when something was cast at it.
    bool StopFleeingEnemy();

    // Flare a stealthed enemy the instance tactics name, before it opens on the healer.
    bool RevealStealthedEnemy();
    uint32 m_lastFlareScan = 0;

    // Whether dropping threat now would hand a creature that must not evade nothing to hit.
    bool IsThreatDropUnsafe() const;

    // The tank that holds a boss the tactics want a tank kept on: the one with most threat on it.
    bool IsBossTankFor(Unit* pBoss) const;

    // ZG Mar'li: begin
    // In spider form she webs everyone within ten yards, which takes them off her threat list, and
    // a second later Charges whoever leads it and wipes it. The tanks she is not on stand outside
    // the Webs, inside the Charge, when one is due, so that the leader is a tank.
    bool UpdateMarliStandby();
    void TrackMarliWebs(Creature const* pBoss);
    // Whether this tank is out of melee on purpose, so nothing else sends it back in.
    bool StandsOutForMarli(Unit const* pVictim) const;
    // The threat a bot that is not her tank keeps under. False when nobody is there to measure by.
    bool GetMarliThreatCap(Unit const* pTarget, float& cap) const;
    ObjectGuid m_marliGuid;
    uint32 m_marliTickMs = 0;
    // Time spent in spider form since the last Webs, which is what her own timer counts.
    uint32 m_marliWebsClockMs = 0;
    uint32 m_marliWalkMs = 0;
    bool m_marliWebbedOnce = false;
    bool m_marliStandOut = false;
    bool m_marliHomeSet = false;
    float m_marliHomeX = 0.0f, m_marliHomeY = 0.0f;
    // ZG Mar'li: end
    // Whether an attack order for something else should leave this tank on the boss it holds.
    bool KeepsBossOverOrder(Unit const* pOrdered) const;
    // Or on the mob it holds, when the ordered one is already on another tank.
    bool KeepsHeldMobOverOrder(Unit const* pOrdered) const;
    bool AreaTauntWouldStealFromTank(SpellEntry const* pSpellEntry) const;

    // Out of combat leader breadcrumbs, walked instead of a direct follow when traps are near.
    struct TrailPoint { float x; float y; float z; };
    std::deque<TrailPoint> m_leaderTrail;
    void RecordLeaderTrail(Player const* pLeader);
    bool FollowLeaderTrail(Player* pLeader);
    uint32 m_trailFollowSince = 0;

    // Fetch a bot left outside a hold line the group is fighting in.
    bool GatherStragglerToHoldLine(Player* pLeader);

    bool StepAwayFromHeldAttacker();
    bool SafeMoveTo(float x, float y, float z);
    bool DragFightAwayFromNeighbours();
    // The tank of a creature with a frontal cone stands on the far side of it from the group, so
    // the cone points away from everybody. True on a tick spent stepping round it.
    bool TurnConeAwayFromGroup();
    uint32 m_coneTurnAt = 0;
    bool GatherLooseEnemies();
    bool GetGatherAnchor(float& x, float& y, float& z) const;
    bool ShouldThisWarriorPeel(Unit* pAdd, bool onHealer) const;
    void ReconsiderMeleeChaseAngle();
    void GetFormationSlot(float& distance, float& angle) const;
    void GetSafeFormationSlot(Player const* pLeader, float& distance, float& angle) const;
    bool CanIssueCombatMovement() const;
    void NoteCombatMovement();
    void CollectLooseEnemies(std::vector<Unit*>& out) const;
    Player* SelectResurrectionTarget(SpellEntry const* pSpellEntry) const;
    bool TryResurrectGroupMember();
    bool UseSelfResurrection();
    void AddSelfResurrectionReagent();
    Player* SelectShieldTarget() const;
    Unit* GetMarkedTarget(RaidTargetIcon mark) const;
    bool CanUseCrowdControl(SpellEntry const* pSpellEntry, Unit* pTarget, bool heldByTactics = false) const;
    bool DrinkAndEat();
    bool ShouldAutoRevive() const;
    bool IsPositionSafeToRise(float x, float y, float z) const;
    bool FindSafeRisePosition(Corpse* pCorpse, float& x, float& y, float& z) const;
    bool IsGroupInCombat() const;
    Player* FindGroupHealer() const;
    bool FindInstanceEntrance(uint32 instanceMapId, float& x, float& y, float& z) const;
    bool WaitForLeaderBeforeRising();
    bool FollowLeaderGhost();
    void LogDeathHold(char const* reason);
    void BeginHold(float x, float y, float z, ObjectGuid pullTargetGuid);
    void ReleaseHold();
    bool IsHolding() const { return m_holdPosition; }
    bool ShouldBreakHold() const;
    bool BeginPull(Unit* pTarget, float anchorX, float anchorY, float anchorZ);
    bool IsPulling() const { return m_pullPhase != PULL_PHASE_NONE; }
    void EndPull();
    bool UpdatePullSequence();
    void LogPull(char const* what) const;
    void HoldPet(bool hold);
    // Take a pet out of the fight its owner has just been ordered out of. Separate from HoldPet
    // because a stop is not a hold: the pet still defends its owner afterwards.
    void StopPet();
    // Drop every standing instruction -- the group's attack order, a pull, a hold, a pack opener,
    // a boss formation order -- and go back to following. What release, cometome and start off do.
    void CancelOrders();
    // Riding with a mounted leader: attackers are ignored and the bot keeps following.
    bool KeepMountedTravel(Player* pLeader);
    bool MountLikeLeader(Player* pLeader);
    // The catch-up teleport's grace: since when the bot has been over the distance without
    // closing it, and the nearest it has been in that time.
    uint32 m_farFromLeaderSince = 0;
    float m_farBestDistance = 0.0f;
    void CollectGroundHazards(std::vector<AvoidCircle>& out) const;
    bool KeepCasterStandoff();
    // When this bot last gave up a cast to reposition, so it does not shuffle instead of casting.
    uint32 m_standoffSince = 0;
    // Throttle for the line explaining a pet held back from an unsafe route.
    mutable time_t m_lastPetHoldLog = 0;
    time_t m_lastPetTankLog = 0;
    bool m_petTankStay = false;
    void CommandPetAttack(Pet* pPet, Unit* pTarget);
    void UpdatePetCombat();
    bool UpdatePetTankHold(Pet* pPet);
    // Turn autocast on for the pet's damage and buff spells and off for its control ones. Bot pets
    // are created with every spell's autocast disabled, so without this the pet only ever melees.
    // Run once per pet, since the decision changes only when the pet or the group's tank does.
    void ConfigurePetAutocast(Pet* pPet);
    ObjectGuid m_petAutocastGuid;
    bool m_petAutocastHadTank = false;
    uint32 GetRangedAttackSpellId() const;
    float GetPullStandoffDistance() const;
    SpellEntry const* GetInstantPullSpell() const;
    bool FirePullAttack(Unit* pTarget);
    bool AddFillerDamage(Unit* pTarget);
    bool KeepBusy();
    bool IsWorthDotting(Unit const* pVictim, SpellEntry const* pSpellEntry = nullptr) const;
    void SampleVictimHealth();
    float EstimateSecondsToLive(Unit const* pVictim) const;
    float EstimateSecondsPerComboPoint() const;
    void UpdateLootRolls();
    bool ShouldDeferRollToPlayers(Roll const* pRoll) const;
    bool DidPlayerNeedRoll(Roll const* pRoll) const;
    bool HasBetterForSlot(ItemPrototype const* pProto, StatWeights const& weights, float delta) const;
    bool WantsLootItem(ItemPrototype const* pProto, char const*& reason, float& delta,
                       float& relative) const;
    Player const* FindBetterLootFit(Roll const* pRoll, ItemPrototype const* pProto,
                                    float relative, char const*& why, float& theirRelative) const;
    RollVote DecideLootRoll(Roll const* pRoll) const;
    void RememberCorpseToLoot(ObjectGuid guid);
    void UpdateCorpseLooting();
    bool CanAnyPlayerLoot(Creature* pCreature) const;
    bool LootCorpse(Creature* pCreature);
    void GetFillerDamageSpells(SpellEntry const*& pDot, SpellEntry const*& pNuke) const;
    void AbandonFillerForHealing();
    bool IsCastingFillerDamage() const;
    bool IsCastingFillerAutoRepeat() const;
    // Whether the fight in front of the group is one a three minute cooldown should be spent on.
    bool IsFightWorthCooldowns(Unit const* pEnemy) const;
    bool TryPowerInfusion(Unit const* pEnemy);
    bool TryFearWardTank();
    bool TryInnervate();
    bool TryNaturesSwiftnessHeal(SpellEntry const* pSwiftness);
    SpellEntry const* SelectJudgementDebuffSeal(Unit const* pVictim) const;
    bool TryBlessingOfFreedom();
    Player* GetGroupTank() const;
    Unit* SelectHealTargetOutOfReach() const;
    bool CloseOnUnreachableHealTarget();
    Unit const* GetCurrentFollowTarget() const;
    uint32 ScaleTankRage(uint32 rage) const;
    void LogCombatTick() const;
    bool UpdateCorpseRun();
    void UpdateDeadAI();
    bool IsValidDistancingTarget(Unit* pTarget, Unit* pEnemy);
    Unit* GetDistancingTarget(Unit* pEnemy);
    bool RunAwayFromTarget(Unit* pEnemy);
    bool RunToTankFrom(Unit* pChaser);
    bool CrowdControlMarkedTargets();
    bool EnterCombatDruidForm();
    bool ShouldEnterStealth() const;
    bool EnterStealthIfNeeded(SpellEntry const* pStealthSpell);

    bool CheckForDispelTargets();
    // Dispel Magic or Purge on a member a creature has charmed. See SelectDominatedMember.
    // CheckForDispelTargets for the debuffs IsUrgentDispelAura names and nothing else.
    bool DispelUrgentDebuff();
    // The nearest priest walks to an urgent-debuff carrier no priest can reach. See the .cpp.
    bool CloseOnUrgentDispel();
    bool FreeDominatedMember();
    void UpdateInCombatAI() final;
    void UpdateOutOfCombatAI() final;
    void UpdateInCombatAI_Paladin() final;
    void UpdateOutOfCombatAI_Paladin() final;
    void UpdateInCombatAI_Shaman() final;
    void UpdateOutOfCombatAI_Shaman() final;
    void UpdateInCombatAI_Hunter() final;
    void UpdateOutOfCombatAI_Hunter() final;
    void UpdateInCombatAI_Mage() final;
    void UpdateOutOfCombatAI_Mage() final;
    void UpdateInCombatAI_Priest() final;
    void UpdateOutOfCombatAI_Priest() final;
    void UpdateInCombatAI_Warlock() final;
    void UpdateOutOfCombatAI_Warlock() final;
    // The one curse this warlock maintains on its target. Utility curses are split across the
    // group's warlocks by guid so three of them do not all cast the same amp, and whoever is left
    // over does damage with Doom or Agony.
    SpellEntry const* SelectWarlockCurse(Unit* pVictim) const;
    // A living healer-class member in the group and on the map, which decides how freely a warlock
    // may spend its own health on Life Tap and Hellfire.
    bool GroupHasLivingHealer() const;
    // Enemies within reach of an area spell around pAround that it is worth casting for: in the
    // group's fight and not immune to pDamage. Sets wakes when the spell would also land on a
    // creature nobody is fighting yet.
    uint32 CountAreaDamageTargets(Unit const* pAround, float radius, SpellEntry const* pDamage,
                                  bool& wakes) const;
    // Hellfire's burst, the periodic trigger that carries its radius and its damage, and the
    // health the channel takes from the warlock every tick.
    SpellEntry const* GetHellfireBurst(float& radius) const;
    uint32 GetHellfireSelfDamagePerTick() const;
    // Cancels a running Hellfire channel that has stopped being worth its own damage.
    bool StopUnsafeHellfire();
    // Whether every school this caster damages with is one the target ignores.
    bool IsImmuneToMyDamage(Unit const* pTarget) const;
    // An engaged enemy this caster can hurt, for when the group's focus is immune to it.
    Unit* SelectDamageableFocusAlternative(Unit const* pFocus) const;
    void UpdateInCombatAI_Warrior() final;
    void UpdateInCombatAI_WarriorTank(Unit* pVictim);
    bool WantsSwarmBattleStance();
    uint32 CountEngagedSwarmFodder(bool& eliteEngaged) const;
    bool TryWarriorPileStanceDance(Unit* pVictim);
    bool ShouldTauntTarget(Unit const* pVictim) const;
    void UpdateOutOfCombatAI_Warrior() final;
    void UpdateInCombatAI_Rogue() final;
    void UpdateOutOfCombatAI_Rogue() final;
    void UpdateInCombatAI_Druid() final;
    void UpdateOutOfCombatAI_Druid() final;

    // A corpse the group killed, and the time after which whatever is left in it may be taken. The
    // delay is the group's window to pick what it wants; a corpse has to end up completely empty
    // before it can be skinned, so the bot takes the remainder rather than choosing among it.
    struct PartyBotCorpse
    {
        ObjectGuid guid;
        time_t lootAfter;
    };

    std::vector<PartyBotCorpse> m_corpsesToLoot;
    std::vector<RaidTargetIcon> m_marksToCC;
    // Skull by default, because that is what every group in the game already means by it, and an
    // empty list meant marking a target did nothing at all until somebody had run .partybot
    // focusmark first - so the one gesture a player would reach for to redirect the group was
    // silently inert. Further marks are still added by that command.
    std::vector<RaidTargetIcon> m_marksToFocus = { RAID_TARGET_ICON_SKULL };
    ShortTimeTracker m_updateTimer;
    // Throttle for the per-tick state line. Mutable because logging is the one thing a const
    // reporting function is allowed to change about the bot.
    mutable uint32 m_lastTickLog = 0;
    // The target whose health is being watched, what it last was, when it was last looked at,
    // and how fast it is falling. Behind EstimateSecondsToLive, which is what the rotations ask.
    ObjectGuid m_ttlVictimGuid;
    uint32 m_ttlLastHealth = 0;
    uint32 m_ttlLastSample = 0;
    float m_ttlDamagePerSecond = 0.0f;
    ObjectGuid m_leaderGuid;
    ObjectGuid m_cloneGuid;
    uint8 m_race = 0;
    uint8 m_class = 0;
    uint8 m_level = 0;
    uint32 m_mapId = 0;
    uint32 m_instanceId = 0;
    float m_x = 0.0f;
    float m_y = 0.0f;
    float m_z = 0.0f;
    float m_o = 0.0f;
    bool m_resetSpellData = false;
    // How long this bot has been waiting at each stage of death, so one that cannot recover
    // on its own gets bailed out rather than stalling the group.
    time_t m_corpseSince = 0;
    time_t m_ghostSince = 0;
    time_t m_ghostStart = 0;
    // When this bot reached its corpse and began holding for the leader to arrive, so the hold
    // can be given up on rather than lasting as long as the leader stays away.
    time_t m_leaderWaitSince = 0;
    // Throttle for the "still down" lines, which are otherwise asked for once a second for as
    // long as the bot stays dead.
    time_t m_lastDeathLog = 0;
    // When the owner went offline, or zero while they are here. A crashed client is indistinguishable
    // from a quit one at this level, so both are waited out: see WaitForOfflineLeader.
    time_t m_leaderOfflineSince = 0;
    // Coordinated pull. m_holdPosition itself lives on the base class, next to the chase it has to
    // be able to refuse. The anchor is remembered so that the puller has somewhere to come back to,
    // and so a bot shoved off its spot has somewhere to return to.
    float m_holdX = 0.0f;
    float m_holdY = 0.0f;
    float m_holdZ = 0.0f;
    time_t m_holdSince = 0;
    // What the hold is waiting for. Empty for a hold asked for on its own, which then waits only for
    // the order to release.
    ObjectGuid m_pullTargetGuid;
    // Where the close-in walk is currently headed, so it is re-issued when the mob moves and
    // not on every tick. Unset until the walk has been aimed once.
    float m_pullCloseX = 0.0f;
    float m_pullCloseY = 0.0f;
    bool m_pullCloseAimed = false;
    PartyBotPullPhase m_pullPhase = PULL_PHASE_NONE;
    time_t m_pullSince = 0;
    // When the shot currently being waited on was asked for, so that a queued autorepeat which is
    // never going to fire can be told apart from one that simply has not come round yet.
    time_t m_pullShotSince = 0;
    // What this instance asks of the bots, looked up once per map rather than per tick, and null
    // for the great majority of maps that ask nothing. The map it was looked up for is kept
    // alongside it because a bot changes maps without being reinitialised.
    DungeonTactics const* m_tactics = nullptr;
    // Not 0: that is Eastern Kingdoms, and a bot that came into the world there matched it on its
    // first tick and never looked its tactics up. Lord Kazzak's whole map-0 entry -- the Cleave
    // walk, the second tank, the Mark run-out -- did nothing on the first pull of 2026-12-27.
    uint32 m_tacticsMapId = UINT32_MAX;
    // When the walk to cover was started, or zero when there is no such walk. Needed because a
    // point move in flight is not on its own evidence of one: half this class asks for point moves,
    // and hiding behind a wall is the only one that is allowed to be the whole of a tick. Aged out
    // rather than trusted, so a walk that cannot finish -- shoved, rooted, or sent at a spot the
    // mesh changed its mind about -- releases the bot back to fighting on its own.
    uint32 m_breakSightSince = 0;
    // When the walk out of a cloud was started, for the same reason m_breakSightSince exists: a
    // point move in flight is not on its own evidence that this is the move in flight.
    uint32 m_groundHazardSince = 0;
    // What the bot last could not see, and for how many ticks running. A bot standing behind rock
    // is the single most common wasted tick in a cave instance, and the count is what tells a
    // corner that will clear itself apart from one that will not.
    // The last creature taunted off the healer, and when. Without it a mob still running from the
    // healer to the tank still counts as being on the healer, and gets taunted again every time it
    // is looked at.
    ObjectGuid m_lastPeelGuid;
    time_t m_lastPeelTime = 0;
    ObjectGuid m_blindTargetGuid;
    uint32 m_blindTicks = 0;
    time_t m_lastBlindStep = 0;
    // When this bot last walked out of a held mob's reach, so it steps once rather than every
    // tick for as long as the root lasts.
    time_t m_lastHeldStep = 0;
    // When this bot last looked for something on the instance's intercept list. Once a second.
    time_t m_lastInterceptScan = 0;
    // When this bot last stepped out of an unpulled creature's aggro radius, so it steps once and
    // then lets the follow or the chase have its say rather than shuffling every tick.
    time_t m_lastNeighbourStep = 0;
    time_t m_lastBackout = 0;
    // Rate limit for the standoff walk above, kept apart from m_lastBackout so that a bot doing
    // one is not silently prevented from doing the other.
    time_t m_lastStandoffWalk = 0;
    time_t m_lastHealerSpotWalk = 0;
    // One clock for every system that repositions a bot mid-fight, so they take turns rather than
    // fight each other.
    // When a warrior last changed target to collect an add, so that collecting cannot become a
    // warrior that changes its mind every tick and finishes nothing.
    time_t m_lastGatherSwitch = 0;
    // The add a warrior is currently peeling and the target it left to do it, so that a peel is a
    // detour rather than a change of plan.
    ObjectGuid m_gatherPeelTarget;
    ObjectGuid m_gatherReturnTarget;
    time_t m_gatherSwitchTime = 0;
    // The last add a peel was abandoned on, and when. A body peel that timed out will time out
    // again for the same reason, and without this the warrior re-took it on the very next tick:
    // out to the add, wait, walk back, repeat, which is what a turn-and-run looks like on screen.
    ObjectGuid m_gatherGaveUpGuid;
    time_t m_gatherGaveUpTime = 0;
    time_t m_lastCombatMove = 0;
    time_t m_lastFacingCheck = 0;
    // Where the last drag away from a neighbouring camp was aimed, kept only so the next drag can
    // report how far the tank has since strayed from it.
    float m_lastDragX = 0.0f;
    float m_lastDragY = 0.0f;
    float m_lastDragZ = 0.0f;
    time_t m_lastDragTime = 0;
    // Throttle for the "no poison to apply" line, which would otherwise repeat every tick a rogue
    // spends out of combat.
    time_t m_lastPoisonLog = 0;
    mutable time_t m_lastStandLog = 0;
    mutable time_t m_lastInterruptWatchCheck = 0;
    mutable bool m_interruptWatchWorth = false;
    mutable time_t m_lastLeftoverScan = 0;
    time_t m_lastBanishScan = 0;
    time_t m_lastPetLog = 0;
    time_t m_lastPetSummon = 0;
    uint32 m_threatRefusals = 0;
    uint32 m_threatDownranks = 0;
    time_t m_lastThreatLog = 0;
    // A tank in Battle Stance for a swarm's Thunder Clap: whether the swarm holds it there, when it
    // went in, and when the swarm was last seen, so the stance outlives a momentary dip in the count.
    bool m_swarmStance = false;
    uint32 m_swarmStanceSince = 0;
    uint32 m_swarmLastSeen = 0;
    time_t m_lastSwarmStanceLog = 0;
    // A damage warrior visiting Battle Stance on a pile for Sweeping Strikes and Retaliation: whether
    // this tick holds it there, when the visit began, and when a visit last ran out of time waiting
    // for rage, so the next one waits rather than swapping straight back.
    bool m_pileBattleHold = false;
    uint32 m_pileBattleSince = 0;
    uint32 m_pileBattleGaveUpAt = 0;
    // When a damage warrior last landed Mortal Strike or Bloodthirst, and Whirlwind, so the rage
    // dump can tell how soon either is back. The cooldown store has no public reader.
    uint32 m_lastWarriorStrikeAt = 0;
    uint32 m_lastWhirlwindAt = 0;
    // The slot around the leader a bot walking back to the stack is heading for.
    float m_swarmStackX = 0.0f;
    float m_swarmStackY = 0.0f;
    time_t m_lastSwarmStackLog = 0;
    bool m_wasInSwarmArea = false;
    time_t m_lastSwarmResupply = 0;
    // Whether this death has already had the bot's standing orders torn up. Reset on rising, so
    // every death gets one clearing and no death gets one per tick.
    bool m_ordersClearedByDeath = false;
    // How many checks in a row have wanted the melee bot on the other side of its target.
    uint32 m_facingChangeStreak = 0;
    // Where the corpse run was last seen to have got somewhere, so a stalled run can be told
    // apart from a slow one. Negative distance means the run has not started yet.
    float m_corpseRunBestDistance = -1.0f;
    float m_corpseRunLastX = 0.0f;
    float m_corpseRunLastY = 0.0f;
    float m_corpseRunLastZ = 0.0f;
};

#endif
