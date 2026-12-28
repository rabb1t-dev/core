#include "World.h"
#include "CombatBotBaseAI.h"
#include "ObjectMgr.h"
#include "Player.h"
#include "Bag.h"
#include "TradeData.h"
#include "Group.h"
#include "VMapFactory.h"
#include "PathFinder.h"
#include "Maps/PathFinder.h"
#include "Geometry.h"
#include "GridMap.h"
#include "Totem.h"
#include "PlayerBotMgr.h"
#include "Opcodes.h"
#include "WorldPacket.h"
#include "Spell.h"
#include "SpellAuras.h"
#include "Chat.h"
#include "CharacterDatabaseCache.h"
#include "Utilities/Random.h"
#include "ItemEvaluator.h"
#include "DungeonTactics.h"
#include "BotProvisions.h"
#include "RaidGuildMgr.h"
#include "Database/DBCStores.h"

#include <algorithm>
#include <functional>
#include <mutex>
#include <map>
#include <iterator>
#include <random>
#include <unordered_map>
#include <unordered_set>

// How close to expiry an aura has to be before recasting it is worth a global cooldown.
//
// One global cooldown's worth, near enough. Shorter and the bot lets the effect lapse for the
// gap between the aura ending and the next tick noticing; longer and it starts clipping ticks off
// dots that still had useful life in them, which costs more than it saves.
static constexpr uint32 CB_AURA_REFRESH_WINDOW_MS = 1500;

enum CombatBotSpells
{
    SPELL_MAIL_PROFICIENCY = 8737,
    SPELL_PLATE_PROFICIENCY = 750,

    SPELL_SHIELD_SLAM = 23922,
    SPELL_HOLY_SHIELD = 20925,
    SPELL_SANCTITY_AURA = 20218,
    SPELL_SHADOWFORM = 15473,
    SPELL_ELEMENTAL_MASTERY = 16166,
    SPELL_STORMSTRIKE = 17364,
    SPELL_MOONKIN_FORM = 24858,
    SPELL_LEADER_OF_THE_PACK = 17007,

    SPELL_SUMMON_IMP = 688,
    SPELL_SUMMON_VOIDWALKER = 697,
    SPELL_SUMMON_FELHUNTER = 691,
    SPELL_SUMMON_SUCCUBUS = 712,
    SPELL_TAME_BEAST = 13481,
    SPELL_REVIVE_PET = 982,
    SPELL_CALL_PET = 883,

    PET_WOLF    = 565,
    PET_CAT     = 681,
    PET_BEAR    = 822,
    PET_CRAB    = 831,
    PET_GORILLA = 1108,
    PET_BIRD    = 1109,
    PET_BOAR    = 1190,
    PET_BAT     = 1554,
    PET_CROC    = 1693,
    PET_SPIDER  = 1781,
    PET_OWL     = 1997,
    PET_STRIDER = 2322,
    PET_SCORPID = 3127,
    PET_SERPENT = 3247,
    PET_RAPTOR  = 3254,
    PET_TURTLE  = 3461,
    PET_HYENA   = 4127,
};

void CombatBotBaseAI::AutoAssignRole()
{
    switch (me->GetClass())
    {
        case CLASS_WARRIOR:
        {
            if (me->HasSpell(SPELL_SHIELD_SLAM))
                m_role = ROLE_TANK;
            else
                m_role = ROLE_MELEE_DPS;
            return;
        }
        case CLASS_ROGUE:
        {
            m_role = ROLE_MELEE_DPS;
            return;
        }
        case CLASS_HUNTER:
        case CLASS_MAGE:
        case CLASS_WARLOCK:
        {
            m_role = ROLE_RANGE_DPS;
            return;
        }
        case CLASS_PALADIN:
        {
            if (me->HasSpell(SPELL_HOLY_SHIELD))
                m_role = ROLE_TANK;
            else if (me->HasSpell(SPELL_SANCTITY_AURA))
                m_role = ROLE_MELEE_DPS;
            else
                m_role = ROLE_HEALER;
            return;
        }
        case CLASS_PRIEST:
        {
            if (me->HasSpell(SPELL_SHADOWFORM))
                m_role = ROLE_RANGE_DPS;
            else
                m_role = ROLE_HEALER;
            return;
        }
        case CLASS_SHAMAN:
        {
            if (me->HasSpell(SPELL_ELEMENTAL_MASTERY))
                m_role = ROLE_RANGE_DPS;
            else if (me->HasSpell(SPELL_STORMSTRIKE))
                m_role = ROLE_MELEE_DPS;
            else
                m_role = ROLE_HEALER;
            return;
        }
        case CLASS_DRUID:
        {
            if (me->HasSpell(SPELL_MOONKIN_FORM))
                m_role = ROLE_RANGE_DPS;
            else if (me->HasSpell(SPELL_LEADER_OF_THE_PACK))
                m_role = ROLE_MELEE_DPS;
            else
                m_role = ROLE_HEALER;
            return;
        }
    }

    m_role = ROLE_MELEE_DPS;
}

void CombatBotBaseAI::ResetSpellData()
{
    for (auto& ptr : m_spells.raw.spells)
        ptr = nullptr;

    m_resurrectionSpell = nullptr;
    m_spellListDirectHeal.clear();
    m_spellListPeriodicHeal.clear();
    m_spellListTaunt.clear();
}

// An unranked spell carrying a talent's name without being a rank of it is one of that talent's
// internal pieces: the heal and the buff behind Bloodthirst, the damage and heal behind Holy Shock.
// They sit in the class skill lines with spell levels, so a bot learns them whether or not it took
// the talent, and an arms warrior's Bloodthirst slot then held 23889, a free self heal with no
// cooldown, which it cast every tick in place of Mortal Strike. Talent ranks and the trainer ranks
// above them are named the same but carry rank text or a talent position, so they are kept.
static bool IsTalentEffectPiece(SpellEntry const* pSpellEntry)
{
    static std::unordered_set<std::string> const s_talentNames = []()
    {
        std::unordered_set<std::string> names;
        for (uint32 i = 0; i < sTalentStore.GetNumRows(); ++i)
        {
            TalentEntry const* pTalent = sTalentStore.LookupEntry(i);
            if (!pTalent)
                continue;

            for (uint32 rankId : pTalent->RankID)
                if (rankId)
                    if (SpellEntry const* pRank = sSpellMgr.GetSpellEntry(rankId))
                        if (!pRank->HasAttribute(SPELL_ATTR_PASSIVE))
                            names.insert(pRank->SpellName[0]);
        }
        return names;
    }();

    return !pSpellEntry->GetRank() && !GetTalentSpellPos(pSpellEntry->Id) &&
           s_talentNames.count(pSpellEntry->SpellName[0]);
}

void CombatBotBaseAI::PopulateSpellData()
{
    // Paladin Seals
    SpellEntry const* pSealOfRighteousness = nullptr;
    SpellEntry const* pSealOfCommand = nullptr;
    SpellEntry const* pSealOfFury = nullptr;

    // Paladin Blessings
    SpellEntry const* pBlessingOfLight = nullptr;
    SpellEntry const* pBlessingOfMight = nullptr;
    SpellEntry const* pBlessingOfWisdom = nullptr;
    SpellEntry const* pBlessingOfKings = nullptr;
    SpellEntry const* pBlessingOfSanctuary = nullptr;

    // Paladin and warlock spells that a higher level one supersedes, kept aside so the
    // slot falls back to them rather than staying empty below the level that grants it.
    SpellEntry const* pPurify = nullptr;
    SpellEntry const* pDemonSkin = nullptr;

    // Paladin Auras
    SpellEntry const* pDevotionAura = nullptr;
    SpellEntry const* pConcentrationAura = nullptr;
    SpellEntry const* pRetributionAura = nullptr;
    SpellEntry const* pSanctityAura = nullptr;
    SpellEntry const* pShadowResistanceAura = nullptr;
    SpellEntry const* pFrostResistanceAura = nullptr;
    SpellEntry const* pFireResistanceAura = nullptr;

    // Air Totems
    SpellEntry const* pGraceOfAirTotem = nullptr;
    SpellEntry const* pNatureResistanceTotem = nullptr;
    SpellEntry const* pWindfuryTotem = nullptr;
    SpellEntry const* pWindwallTotem = nullptr;
    SpellEntry const* pTranquilAirTotem = nullptr;
    SpellEntry const* pGroundingTotem = nullptr;

    // Earth Totems
    SpellEntry const* pEarthbindTotem = nullptr;
    SpellEntry const* pStoneclawtotem = nullptr;
    SpellEntry const* pStoneskinTotem = nullptr;
    SpellEntry const* pStrengthOfEarthTotem = nullptr;
    SpellEntry const* pTremorTotem = nullptr;

    // Fire Totems
    SpellEntry const* pFireNovaTotem = nullptr;
    SpellEntry const* pMagmaTotem = nullptr;
    SpellEntry const* pSearingTotem = nullptr;
    SpellEntry const* pFlametongueTotem = nullptr;
    SpellEntry const* pFrostResistanceTotem = nullptr;

    // Water Totems
    SpellEntry const* pFireResistanceTotem = nullptr;
    SpellEntry const* pDiseaseCleansingTotem = nullptr;
    SpellEntry const* pHealingStreamTotem = nullptr;
    SpellEntry const* pManaSpringTotem = nullptr;
    SpellEntry const* pPoisonCleansingTotem = nullptr;

    // Shaman Weapon Buffs
    SpellEntry const* pFrostbrandWeapon = nullptr;
    SpellEntry const* pRockbiterWeapon = nullptr;
    SpellEntry const* pWindfuryWeapon = nullptr;

    // Mage Polymorph
    SpellEntry const* pPolymorphSheep = nullptr;
    SpellEntry const* pPolymorphCow = nullptr;
    SpellEntry const* pPolymorphPig = nullptr;
    SpellEntry const* pPolymorphTurtle = nullptr;

    // Mage Frost Armor (to replace ice armor at low level)
    SpellEntry const* pFrostArmor = nullptr;

    // The best poison of each kind the rogue can actually make. Held as the spell rather
    // than a flag because a poison's rank is spelled into its name, so the name is the only
    // thing that identifies which enchant to look for later.
    SpellEntry const* pKnownDeadlyPoison = nullptr;
    SpellEntry const* pKnownInstantPoison = nullptr;
    SpellEntry const* pKnownCripplingPoison = nullptr;
    SpellEntry const* pKnownWoundPoison = nullptr;
    SpellEntry const* pKnownMindNumbingPoison = nullptr;

    for (const auto& spell : me->GetSpellMap())
    {
        if (spell.second.disabled)
            continue;

        if (spell.second.state == PLAYERSPELL_REMOVED)
            continue;

        SpellEntry const* pSpellEntry = sSpellMgr.GetSpellEntry(spell.first);
        if (!pSpellEntry)
            continue;

        if (pSpellEntry->HasAttribute(SPELL_ATTR_PASSIVE))
            continue;

        if (pSpellEntry->HasAttribute(SPELL_ATTR_DO_NOT_DISPLAY))
            continue;

        if (IsTalentEffectPiece(pSpellEntry))
            continue;

        auto IsHigherRankSpell = [pSpellEntry](SpellEntry const* pOldSpell)
        {
            if (!pOldSpell)
                return true;

            uint32 const newRank = pSpellEntry->GetRank();
            uint32 const oldRank = pOldSpell->GetRank();

            if (newRank && oldRank)
                return newRank > oldRank;

            // Only one of them sits in a rank chain, and that is the one the bot means. The other
            // is something that merely shares the name: a proc, a trigger, an item effect. This
            // used to fall straight through to comparing raw spell ids, which are not ordered by
            // rank in vanilla and are frequently *reverse* ordered, because a spell added in a
            // later patch gets a higher id than the whole original chain.
            //
            // That cost a wipe. "Lightning Shield" names both the shaman's buff, whose top rank is
            // 10432 and carries "Rank 7", and 26365, the unranked damage proc the buff fires when
            // something hits the shaman. 26365 has no rank text, so the old rule compared ids,
            // 26365 won, and every shaman bot in the game held the proc in its Lightning Shield
            // slot. The proc applies no aura and costs no mana, so it cast successfully, changed
            // nothing, and was therefore still worth casting on the next tick - forever. A healer
            // shaman spent entire fights casting it instead of healing, and the group died around
            // it. Raising the tick rate turned that from one wasted tick a second into all of them.
            if (newRank != oldRank)
                return newRank > oldRank;

            // Neither is ranked, so there is nothing better to go on than the id.
            return pSpellEntry->Id > pOldSpell->Id;
        };

        switch (me->GetClass())
        {
            case CLASS_PALADIN:
            {
                if (pSpellEntry->SpellName[0].find("Seal of Righteousness") != std::string::npos)
                {
                    if (IsHigherRankSpell(pSealOfRighteousness))
                        pSealOfRighteousness = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Seal of Command") != std::string::npos)
                {
                    if (IsHigherRankSpell(pSealOfCommand))
                        pSealOfCommand = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Seal of Wisdom") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.paladin.pSealOfWisdom))
                        m_spells.paladin.pSealOfWisdom = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Seal of Light") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.paladin.pSealOfLight))
                        m_spells.paladin.pSealOfLight = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Seal of the Crusader") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.paladin.pSealOfTheCrusader))
                        m_spells.paladin.pSealOfTheCrusader = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Judgement") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.paladin.pJudgement))
                        m_spells.paladin.pJudgement = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Hammer of Justice") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.paladin.pHammerOfJustice))
                        m_spells.paladin.pHammerOfJustice = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Blessing of Sacrifice") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.paladin.pBlessingOfSacrifice))
                        m_spells.paladin.pBlessingOfSacrifice = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Blessing of Freedom") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.paladin.pBlessingOfFreedom))
                        m_spells.paladin.pBlessingOfFreedom = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Blessing of Protection") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.paladin.pBlessingOfProtection))
                        m_spells.paladin.pBlessingOfProtection = pSpellEntry;
                }
                // Matched ahead of the five below and deliberately dropped. A Greater Blessing is
                // the reagent-consuming version that buffs everyone of the target's class at
                // once, and its name contains the single-target name exactly, so an unguarded
                // find() files it as an ordinary blessing. Nothing here casts one yet, and a slot
                // meant to be cast on one member at a time is the wrong place for it.
                else if (pSpellEntry->SpellName[0].find("Greater Blessing of") != std::string::npos)
                {
                }
                else if (pSpellEntry->SpellName[0].find("Blessing of Sanctuary") != std::string::npos)
                {
                    if (IsHigherRankSpell(pBlessingOfSanctuary))
                        pBlessingOfSanctuary = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Blessing of Salvation") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_blessings.pSalvation))
                        m_blessings.pSalvation = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Blessing of Kings") != std::string::npos)
                {
                    if (IsHigherRankSpell(pBlessingOfKings))
                        pBlessingOfKings = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Blessing of Wisdom") != std::string::npos)
                {
                    if (IsHigherRankSpell(pBlessingOfWisdom))
                        pBlessingOfWisdom = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Blessing of Might") != std::string::npos)
                {
                    if (IsHigherRankSpell(pBlessingOfMight))
                        pBlessingOfMight = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Blessing of Light") != std::string::npos)
                {
                    if (IsHigherRankSpell(pBlessingOfLight))
                        pBlessingOfLight = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Devotion Aura") != std::string::npos)
                {
                    if (IsHigherRankSpell(pDevotionAura))
                        pDevotionAura = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Retribution Aura") != std::string::npos)
                {
                    if (IsHigherRankSpell(pRetributionAura))
                        pRetributionAura = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Concentration Aura") != std::string::npos)
                {
                    if (IsHigherRankSpell(pConcentrationAura))
                        pConcentrationAura = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Sanctity Aura") != std::string::npos)
                {
                    if (IsHigherRankSpell(pSanctityAura))
                        pSanctityAura = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Shadow Resistance Aura") != std::string::npos)
                {
                    if (IsHigherRankSpell(pShadowResistanceAura))
                        pShadowResistanceAura = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Frost Resistance Aura") != std::string::npos)
                {
                    if (IsHigherRankSpell(pFrostResistanceAura))
                        pFrostResistanceAura = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Fire Resistance Aura") != std::string::npos)
                {
                    if (IsHigherRankSpell(pFireResistanceAura))
                        pFireResistanceAura = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Exorcism") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.paladin.pExorcism))
                        m_spells.paladin.pExorcism = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Consecration") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.paladin.pConsecration))
                        m_spells.paladin.pConsecration = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Hammer of Wrath") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.paladin.pHammerOfWrath))
                        m_spells.paladin.pHammerOfWrath = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Cleanse") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.paladin.pCleanse))
                        m_spells.paladin.pCleanse = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Purify") != std::string::npos)
                {
                    if (IsHigherRankSpell(pPurify))
                        pPurify = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Divine Shield") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.paladin.pDivineShield))
                        m_spells.paladin.pDivineShield = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Lay on Hands") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.paladin.pLayOnHands))
                        m_spells.paladin.pLayOnHands = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Righteous Fury") != std::string::npos) // post 1.9
                {
                    if (IsHigherRankSpell(m_spells.paladin.pRighteousFury))
                        m_spells.paladin.pRighteousFury = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Seal of Fury") != std::string::npos) // pre 1.9
                {
                    if (IsHigherRankSpell(pSealOfFury))
                        pSealOfFury = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Holy Shock") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.paladin.pHolyShock))
                        m_spells.paladin.pHolyShock = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Divine Favor") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.paladin.pDivineFavor))
                        m_spells.paladin.pDivineFavor = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Holy Wrath") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.paladin.pHolyWrath))
                        m_spells.paladin.pHolyWrath = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Turn Evil") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.paladin.pTurnEvil))
                        m_spells.paladin.pTurnEvil = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Holy Shield") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.paladin.pHolyShield))
                        m_spells.paladin.pHolyShield = pSpellEntry;
                }
                break;
            }
            case CLASS_SHAMAN:
            {
                if (pSpellEntry->SpellName[0].find("Lightning Bolt") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.shaman.pLightningBolt))
                        m_spells.shaman.pLightningBolt = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Chain Lightning") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.shaman.pChainLightning))
                        m_spells.shaman.pChainLightning = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Chain Heal") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.shaman.pChainHeal))
                        m_spells.shaman.pChainHeal = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Nature's Swiftness") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.shaman.pNaturesSwiftness))
                        m_spells.shaman.pNaturesSwiftness = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Earth Shock") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.shaman.pEarthShock))
                        m_spells.shaman.pEarthShock = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Flame Shock") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.shaman.pFlameShock))
                        m_spells.shaman.pFlameShock = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Frost Shock") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.shaman.pFrostShock))
                        m_spells.shaman.pFrostShock = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Purge") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.shaman.pPurge))
                        m_spells.shaman.pPurge = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Stormstrike") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.shaman.pStormstrike))
                        m_spells.shaman.pStormstrike = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Elemental Mastery") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.shaman.pElementalMastery))
                        m_spells.shaman.pElementalMastery = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Lightning Shield") != std::string::npos)
                {
                    // The name is shared with the damage proc the buff fires, and the slot wants
                    // the buff. Asked of the spell rather than of its id, so this holds however
                    // the ranks are numbered.
                    if (pSpellEntry->IsSpellAppliesAura() &&
                        IsHigherRankSpell(m_spells.shaman.pLightningShield))
                        m_spells.shaman.pLightningShield = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Ghost Wolf") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.shaman.pGhostWolf))
                        m_spells.shaman.pGhostWolf = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Cure Disease") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.shaman.pCureDisease))
                        m_spells.shaman.pCureDisease = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Cure Poison") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.shaman.pCurePoison))
                        m_spells.shaman.pCurePoison = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Frostbrand Weapon") != std::string::npos)
                {
                    if (IsHigherRankSpell(pFrostbrandWeapon))
                        pFrostbrandWeapon = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Rockbiter Weapon") != std::string::npos)
                {
                    if (IsHigherRankSpell(pRockbiterWeapon))
                        pRockbiterWeapon = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Windfury Weapon") != std::string::npos)
                {
                    if (IsHigherRankSpell(pWindfuryWeapon))
                        pWindfuryWeapon = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Grace of Air Totem") != std::string::npos)
                {
                    if (IsHigherRankSpell(pGraceOfAirTotem))
                        pGraceOfAirTotem = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Nature Resistance Totem") != std::string::npos)
                {
                    if (IsHigherRankSpell(pNatureResistanceTotem))
                        pNatureResistanceTotem = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Windfury Totem") != std::string::npos)
                {
                    if (IsHigherRankSpell(pWindfuryTotem))
                        pWindfuryTotem = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Windwall Totem") != std::string::npos)
                {
                    if (IsHigherRankSpell(pWindwallTotem))
                        pWindwallTotem = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Tranquil Air Totem") != std::string::npos)
                {
                    if (IsHigherRankSpell(pTranquilAirTotem))
                        pTranquilAirTotem = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Grounding Totem") != std::string::npos)
                {
                    if (IsHigherRankSpell(pGroundingTotem))
                        pGroundingTotem = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Earthbind Totem") != std::string::npos)
                {
                    if (IsHigherRankSpell(pEarthbindTotem))
                        pEarthbindTotem = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Stoneclaw Totem") != std::string::npos)
                {
                    if (IsHigherRankSpell(pStoneclawtotem))
                        pStoneclawtotem = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Stoneskin Totem") != std::string::npos)
                {
                    if (IsHigherRankSpell(pStoneskinTotem))
                        pStoneskinTotem = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Strength of Earth Totem") != std::string::npos)
                {
                    if (IsHigherRankSpell(pStrengthOfEarthTotem))
                        pStrengthOfEarthTotem = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Tremor Totem") != std::string::npos)
                {
                    if (IsHigherRankSpell(pTremorTotem))
                        pTremorTotem = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Fire Nova Totem") != std::string::npos)
                {
                    if (IsHigherRankSpell(pFireNovaTotem))
                        pFireNovaTotem = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Magma Totem") != std::string::npos)
                {
                    if (IsHigherRankSpell(pMagmaTotem))
                        pMagmaTotem = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Searing Totem") != std::string::npos)
                {
                    if (IsHigherRankSpell(pSearingTotem))
                        pSearingTotem = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Flametongue Totem") != std::string::npos)
                {
                    if (IsHigherRankSpell(pFlametongueTotem))
                        pFlametongueTotem = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Frost Resistance Totem") != std::string::npos)
                {
                    if (IsHigherRankSpell(pFrostResistanceTotem))
                        pFrostResistanceTotem = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Fire Resistance Totem") != std::string::npos)
                {
                    if (IsHigherRankSpell(pFireResistanceTotem))
                        pFireResistanceTotem = pSpellEntry;
                }
                // No spell is named "Disease Resistance Totem"; the water totem that cures
                // disease is the cleansing one, so this slot was matching nothing at all.
                else if (pSpellEntry->SpellName[0].find("Disease Cleansing Totem") != std::string::npos)
                {
                    if (IsHigherRankSpell(pDiseaseCleansingTotem))
                        pDiseaseCleansingTotem = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Healing Stream Totem") != std::string::npos)
                {
                    if (IsHigherRankSpell(pHealingStreamTotem))
                        pHealingStreamTotem = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Mana Spring Totem") != std::string::npos)
                {
                    if (IsHigherRankSpell(pManaSpringTotem))
                        pManaSpringTotem = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Poison Cleansing Totem") != std::string::npos)
                {
                    if (IsHigherRankSpell(pPoisonCleansingTotem))
                        pPoisonCleansingTotem = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Mana Tide Totem") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.shaman.pManaTideTotem))
                        m_spells.shaman.pManaTideTotem = pSpellEntry;
                }
                break;
            }
            case CLASS_HUNTER:
            {
                if (pSpellEntry->SpellName[0].find("Aspect of the Cheetah") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.hunter.pAspectOfTheCheetah))
                        m_spells.hunter.pAspectOfTheCheetah = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Aspect of the Hawk") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.hunter.pAspectOfTheHawk))
                        m_spells.hunter.pAspectOfTheHawk = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Aspect of the Monkey") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.hunter.pAspectOfTheMonkey))
                        m_spells.hunter.pAspectOfTheMonkey = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Serpent Sting") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.hunter.pSerpentSting))
                        m_spells.hunter.pSerpentSting = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Arcane Shot") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.hunter.pArcaneShot))
                        m_spells.hunter.pArcaneShot = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Aimed Shot") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.hunter.pAimedShot))
                        m_spells.hunter.pAimedShot = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Multi-Shot") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.hunter.pMultiShot))
                        m_spells.hunter.pMultiShot = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Concussive Shot") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.hunter.pConcussiveShot))
                        m_spells.hunter.pConcussiveShot = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Wing Clip") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.hunter.pWingClip))
                        m_spells.hunter.pWingClip = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Hunter's Mark") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.hunter.pHuntersMark))
                        m_spells.hunter.pHuntersMark = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Mongoose Bite") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.hunter.pMongooseBite))
                        m_spells.hunter.pMongooseBite = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Raptor Strike") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.hunter.pRaptorStrike))
                        m_spells.hunter.pRaptorStrike = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Disengage") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.hunter.pDisengage))
                        m_spells.hunter.pDisengage = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Feign Death") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.hunter.pFeignDeath))
                        m_spells.hunter.pFeignDeath = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Freezing Trap") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.hunter.pFreezingTrap))
                        m_spells.hunter.pFreezingTrap = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Scare Beast") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.hunter.pScareBeast))
                        m_spells.hunter.pScareBeast = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Volley") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.hunter.pVolley))
                        m_spells.hunter.pVolley = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0] == "Rapid Fire")
                {
                    if (IsHigherRankSpell(m_spells.hunter.pRapidFire))
                        m_spells.hunter.pRapidFire = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0] == "Trueshot Aura")
                {
                    if (IsHigherRankSpell(m_spells.hunter.pTrueshotAura))
                        m_spells.hunter.pTrueshotAura = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0] == "Tranquilizing Shot")
                {
                    if (IsHigherRankSpell(m_spells.hunter.pTranquilizingShot))
                        m_spells.hunter.pTranquilizingShot = pSpellEntry;
                }
                break;
            }
            case CLASS_MAGE:
            {
                if (pSpellEntry->SpellName[0].find("Ice Armor") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.mage.pIceArmor))
                        m_spells.mage.pIceArmor = pSpellEntry;
                }
                if (pSpellEntry->SpellName[0].find("Frost Armor") != std::string::npos)
                {
                    if (IsHigherRankSpell(pFrostArmor))
                        pFrostArmor = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Ice Barrier") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.mage.pIceBarrier))
                        m_spells.mage.pIceBarrier = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Mana Shield") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.mage.pManaShield))
                        m_spells.mage.pManaShield = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Fire Ward") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.mage.pFireWard))
                        m_spells.mage.pFireWard = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Arcane Intellect") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.mage.pArcaneIntellect))
                        m_spells.mage.pArcaneIntellect = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Arcane Brilliance") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.mage.pArcaneBrilliance))
                        m_spells.mage.pArcaneBrilliance = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Frostbolt") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.mage.pFrostbolt))
                        m_spells.mage.pFrostbolt = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Fire Blast") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.mage.pFireBlast))
                        m_spells.mage.pFireBlast = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Fireball") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.mage.pFireball))
                        m_spells.mage.pFireball = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Arcane Explosion") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.mage.pArcaneExplosion))
                        m_spells.mage.pArcaneExplosion = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Frost Nova") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.mage.pFrostNova))
                        m_spells.mage.pFrostNova = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Cone of Cold") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.mage.pConeofCold))
                        m_spells.mage.pConeofCold = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Blink") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.mage.pBlink))
                        m_spells.mage.pBlink = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0] == "Polymorph") // Sheep
                {
                    if (IsHigherRankSpell(pPolymorphSheep))
                        pPolymorphSheep = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Polymorph: Cow") != std::string::npos)
                {
                    if (IsHigherRankSpell(pPolymorphCow))
                        pPolymorphCow = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Polymorph: Pig") != std::string::npos)
                {
                    if (IsHigherRankSpell(pPolymorphPig))
                        pPolymorphPig = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Polymorph: Turtle") != std::string::npos)
                {
                    if (IsHigherRankSpell(pPolymorphTurtle))
                        pPolymorphTurtle = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Counterspell") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.mage.pCounterspell))
                        m_spells.mage.pCounterspell = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Presence of Mind") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.mage.pPresenceOfMind))
                        m_spells.mage.pPresenceOfMind = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Arcane Power") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.mage.pArcanePower))
                        m_spells.mage.pArcanePower = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Remove Lesser Curse") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.mage.pRemoveLesserCurse))
                        m_spells.mage.pRemoveLesserCurse = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Scorch") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.mage.pScorch))
                        m_spells.mage.pScorch = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Pyroblast") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.mage.pPyroblast))
                        m_spells.mage.pPyroblast = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Evocation") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.mage.pEvocation))
                        m_spells.mage.pEvocation = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Ice Block") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.mage.pIceBlock))
                        m_spells.mage.pIceBlock = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Blizzard") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.mage.pBlizzard))
                        m_spells.mage.pBlizzard = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Flamestrike") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.mage.pFlamestrike))
                        m_spells.mage.pFlamestrike = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Blast Wave") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.mage.pBlastWave))
                        m_spells.mage.pBlastWave = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Combustion") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.mage.pCombustion))
                        m_spells.mage.pCombustion = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0] == "Cold Snap")
                {
                    if (IsHigherRankSpell(m_spells.mage.pColdSnap))
                        m_spells.mage.pColdSnap = pSpellEntry;
                }
                // Each gem is its own unranked spell, so the level is the only ordering there is.
                else if (pSpellEntry->SpellName[0].find("Conjure Mana ") != std::string::npos &&
                         pSpellEntry->Effect[0] == SPELL_EFFECT_CREATE_ITEM &&
                         pSpellEntry->EffectItemType[0])
                {
                    if (!m_spells.mage.pConjureManaGem ||
                        m_spells.mage.pConjureManaGem->spellLevel < pSpellEntry->spellLevel)
                        m_spells.mage.pConjureManaGem = pSpellEntry;
                }
                break;
            }
            case CLASS_PRIEST:
            {
                if (pSpellEntry->SpellName[0].find("Power Word: Fortitude") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.priest.pPowerWordFortitude))
                        m_spells.priest.pPowerWordFortitude = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Divine Spirit") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.priest.pDivineSpirit))
                        m_spells.priest.pDivineSpirit = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Prayer of Spirit") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.priest.pPrayerofSpirit))
                        m_spells.priest.pPrayerofSpirit = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Prayer of Fortitude") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.priest.pPrayerofFortitude))
                        m_spells.priest.pPrayerofFortitude = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Prayer of Shadow Protection") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.priest.pPrayerofShadowProtection))
                        m_spells.priest.pPrayerofShadowProtection = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Inner Fire") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.priest.pInnerFire))
                        m_spells.priest.pInnerFire = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Shadow Protection") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.priest.pShadowProtection))
                        m_spells.priest.pShadowProtection = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Power Word: Shield") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.priest.pPowerWordShield))
                        m_spells.priest.pPowerWordShield = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Holy Nova") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.priest.pHolyNova))
                        m_spells.priest.pHolyNova = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Holy Fire") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.priest.pHolyFire))
                        m_spells.priest.pHolyFire = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Mind Blast") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.priest.pMindBlast))
                        m_spells.priest.pMindBlast = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Mind Flay") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.priest.pMindFlay))
                        m_spells.priest.pMindFlay = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Shadow Word: Pain") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.priest.pShadowWordPain))
                        m_spells.priest.pShadowWordPain = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Inner Focus") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.priest.pInnerFocus))
                        m_spells.priest.pInnerFocus = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Abolish Disease") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.priest.pAbolishDisease))
                        m_spells.priest.pAbolishDisease = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Dispel Magic") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.priest.pDispelMagic))
                        m_spells.priest.pDispelMagic = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Mana Burn") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.priest.pManaBurn))
                        m_spells.priest.pManaBurn = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Devouring Plague") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.priest.pDevouringPlague))
                        m_spells.priest.pDevouringPlague = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Psychic Scream") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.priest.pPsychicScream))
                        m_spells.priest.pPsychicScream = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Shadowform") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.priest.pShadowform))
                        m_spells.priest.pShadowform = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Vampiric Embrace") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.priest.pVampiricEmbrace))
                        m_spells.priest.pVampiricEmbrace = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Silence") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.priest.pSilence))
                        m_spells.priest.pSilence = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Fade") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.priest.pFade))
                        m_spells.priest.pFade = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Shackle Undead") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.priest.pShackleUndead))
                        m_spells.priest.pShackleUndead = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Smite") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.priest.pSmite))
                        m_spells.priest.pSmite = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Prayer of Healing") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.priest.pPrayerOfHealing))
                        m_spells.priest.pPrayerOfHealing = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Power Infusion") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.priest.pPowerInfusion))
                        m_spells.priest.pPowerInfusion = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Fear Ward") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.priest.pFearWard))
                        m_spells.priest.pFearWard = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Cure Disease") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.priest.pCureDisease))
                        m_spells.priest.pCureDisease = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Desperate Prayer") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.priest.pDesperatePrayer))
                        m_spells.priest.pDesperatePrayer = pSpellEntry;
                }
                break;
            }
            case CLASS_WARLOCK:
            {
                if (pSpellEntry->SpellName[0].find("Demon Armor") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.warlock.pDemonArmor))
                        m_spells.warlock.pDemonArmor = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Demon Skin") != std::string::npos)
                {
                    if (IsHigherRankSpell(pDemonSkin))
                        pDemonSkin = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Death Coil") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.warlock.pDeathCoil))
                        m_spells.warlock.pDeathCoil = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Detect Invisibility") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.warlock.pDetectInvisibility))
                        m_spells.warlock.pDetectInvisibility = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Shadow Ward") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.warlock.pShadowWard))
                        m_spells.warlock.pShadowWard = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Shadow Bolt") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.warlock.pShadowBolt))
                        m_spells.warlock.pShadowBolt = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Corruption") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.warlock.pCorruption))
                        m_spells.warlock.pCorruption = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Conflagrate") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.warlock.pConflagrate))
                        m_spells.warlock.pConflagrate = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Shadowburn") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.warlock.pShadowburn))
                        m_spells.warlock.pShadowburn = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Searing Pain") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.warlock.pSearingPain))
                        m_spells.warlock.pSearingPain = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Immolate") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.warlock.pImmolate))
                        m_spells.warlock.pImmolate = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Rain of Fire") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.warlock.pRainOfFire))
                        m_spells.warlock.pRainOfFire = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Demonic Sacrifice") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.warlock.pDemonicSacrifice))
                        m_spells.warlock.pDemonicSacrifice = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Drain Life") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.warlock.pDrainLife))
                        m_spells.warlock.pDrainLife = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Siphon Life") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.warlock.pSiphonLife))
                        m_spells.warlock.pSiphonLife = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Banish") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.warlock.pBanish))
                        m_spells.warlock.pBanish = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Fear") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.warlock.pFear))
                        m_spells.warlock.pFear = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Howl of Terror") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.warlock.pHowlofTerror))
                        m_spells.warlock.pHowlofTerror = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Curse of Agony") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.warlock.pCurseofAgony))
                        m_spells.warlock.pCurseofAgony = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Curse of the Elements") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.warlock.pCurseoftheElements))
                        m_spells.warlock.pCurseoftheElements = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Curse of Shadow") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.warlock.pCurseofShadow))
                        m_spells.warlock.pCurseofShadow = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Curse of Recklessness") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.warlock.pCurseofRecklessness))
                        m_spells.warlock.pCurseofRecklessness = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Curse of Tongues") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.warlock.pCurseofTongues))
                        m_spells.warlock.pCurseofTongues = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Life Tap") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.warlock.pLifeTap))
                        m_spells.warlock.pLifeTap = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Curse of Doom") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.warlock.pCurseofDoom))
                        m_spells.warlock.pCurseofDoom = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Curse of Exhaustion") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.warlock.pCurseofExhaustion))
                        m_spells.warlock.pCurseofExhaustion = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0] == "Hellfire")
                {
                    if (IsHigherRankSpell(m_spells.warlock.pHellfire))
                        m_spells.warlock.pHellfire = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0] == "Dark Pact")
                {
                    if (IsHigherRankSpell(m_spells.warlock.pDarkPact))
                        m_spells.warlock.pDarkPact = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0] == "Drain Soul")
                {
                    if (IsHigherRankSpell(m_spells.warlock.pDrainSoul))
                        m_spells.warlock.pDrainSoul = pSpellEntry;
                }
                // The stones are separate unranked spells per size, and their ids are not in level
                // order (Healthstone is 5699, below Minor's 6201), so the level decides.
                else if (pSpellEntry->SpellName[0].find("Create Healthstone") != std::string::npos &&
                         pSpellEntry->Effect[0] == SPELL_EFFECT_CREATE_ITEM)
                {
                    if (!m_spells.warlock.pCreateHealthstone ||
                        m_spells.warlock.pCreateHealthstone->spellLevel < pSpellEntry->spellLevel)
                        m_spells.warlock.pCreateHealthstone = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Create Soulstone") != std::string::npos &&
                         pSpellEntry->Effect[0] == SPELL_EFFECT_CREATE_ITEM)
                {
                    if (!m_spells.warlock.pCreateSoulstone ||
                        m_spells.warlock.pCreateSoulstone->spellLevel < pSpellEntry->spellLevel)
                        m_spells.warlock.pCreateSoulstone = pSpellEntry;
                }
                break;
            }
            case CLASS_WARRIOR:
            {
                if (pSpellEntry->SpellName[0].find("Battle Stance") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.warrior.pBattleStance))
                        m_spells.warrior.pBattleStance = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Berserker Stance") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.warrior.pBerserkerStance))
                        m_spells.warrior.pBerserkerStance = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Defensive Stance") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.warrior.pDefensiveStance))
                        m_spells.warrior.pDefensiveStance = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0] == "Charge")
                {
                    if (IsHigherRankSpell(m_spells.warrior.pCharge))
                        m_spells.warrior.pCharge = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Intercept") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.warrior.pIntercept))
                        m_spells.warrior.pIntercept = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Overpower") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.warrior.pOverpower))
                        m_spells.warrior.pOverpower = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Heroic Strike") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.warrior.pHeroicStrike))
                        m_spells.warrior.pHeroicStrike = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Cleave") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.warrior.pCleave))
                        m_spells.warrior.pCleave = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Execute") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.warrior.pExecute))
                        m_spells.warrior.pExecute = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Mortal Strike") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.warrior.pMortalStrike))
                        m_spells.warrior.pMortalStrike = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Bloodthirst") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.warrior.pBloodthirst))
                        m_spells.warrior.pBloodthirst = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Bloodrage") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.warrior.pBloodrage))
                        m_spells.warrior.pBloodrage = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Berserker Rage") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.warrior.pBerserkerRage))
                        m_spells.warrior.pBerserkerRage = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Recklessness") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.warrior.pRecklessness))
                        m_spells.warrior.pRecklessness = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Retaliation") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.warrior.pRetaliation))
                        m_spells.warrior.pRetaliation = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Death Wish") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.warrior.pDeathWish))
                        m_spells.warrior.pDeathWish = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Intimidating Shout") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.warrior.pIntimidatingShout))
                        m_spells.warrior.pIntimidatingShout = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Pummel") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.warrior.pPummel))
                        m_spells.warrior.pPummel = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Rend") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.warrior.pRend))
                        m_spells.warrior.pRend = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Disarm") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.warrior.pDisarm))
                        m_spells.warrior.pDisarm = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Whirlwind") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.warrior.pWhirlwind))
                        m_spells.warrior.pWhirlwind = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Battle Shout") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.warrior.pBattleShout))
                        m_spells.warrior.pBattleShout = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Demoralizing Shout") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.warrior.pDemoralizingShout))
                        m_spells.warrior.pDemoralizingShout = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Challenging Shout") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.warrior.pChallengingShout))
                        m_spells.warrior.pChallengingShout = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Hamstring") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.warrior.pHamstring))
                        m_spells.warrior.pHamstring = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Thunder Clap") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.warrior.pThunderClap))
                        m_spells.warrior.pThunderClap = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Sweeping Strikes") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.warrior.pSweepingStrikes))
                        m_spells.warrior.pSweepingStrikes = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Last Stand") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.warrior.pLastStand))
                        m_spells.warrior.pLastStand = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Shield Block") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.warrior.pShieldBlock))
                        m_spells.warrior.pShieldBlock = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Shield Wall") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.warrior.pShieldWall))
                        m_spells.warrior.pShieldWall = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Shield Bash") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.warrior.pShieldBash))
                        m_spells.warrior.pShieldBash = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Shield Slam") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.warrior.pShieldSlam))
                        m_spells.warrior.pShieldSlam = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Sunder Armor") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.warrior.pSunderArmor))
                        m_spells.warrior.pSunderArmor = pSpellEntry;
                }
                // Exact names for both. "Revenge" would otherwise take the stun that it procs,
                // and a tank that thinks its taunt is a stun has no way to take a boss back.
                else if (pSpellEntry->SpellName[0] == "Revenge")
                {
                    if (IsHigherRankSpell(m_spells.warrior.pRevenge))
                        m_spells.warrior.pRevenge = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0] == "Taunt")
                {
                    if (IsHigherRankSpell(m_spells.warrior.pTaunt))
                        m_spells.warrior.pTaunt = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Concussion Blow") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.warrior.pConcussionBlow))
                        m_spells.warrior.pConcussionBlow = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Piercing Howl") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.warrior.pPiercingHowl))
                        m_spells.warrior.pPiercingHowl = pSpellEntry;
                }
                break;
            }
            case CLASS_ROGUE:
            {
                if (pSpellEntry->SpellName[0].find("Slice and Dice") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.rogue.pSliceAndDice))
                        m_spells.rogue.pSliceAndDice = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Sinister Strike") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.rogue.pSinisterStrike))
                        m_spells.rogue.pSinisterStrike = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Adrenaline Rush") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.rogue.pAdrenalineRush))
                        m_spells.rogue.pAdrenalineRush = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Eviscerate") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.rogue.pEviscerate))
                        m_spells.rogue.pEviscerate = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Stealth") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.rogue.pStealth))
                        m_spells.rogue.pStealth = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Garrote") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.rogue.pGarrote))
                        m_spells.rogue.pGarrote = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Ambush") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.rogue.pAmbush))
                        m_spells.rogue.pAmbush = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Cheap Shot") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.rogue.pCheapShot))
                        m_spells.rogue.pCheapShot = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Premeditation") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.rogue.pPremeditation))
                        m_spells.rogue.pPremeditation = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Backstab") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.rogue.pBackstab))
                        m_spells.rogue.pBackstab = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Hemorrhage") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.rogue.pHemorrhage))
                        m_spells.rogue.pHemorrhage = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Ghostly Strike") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.rogue.pGhostlyStrike))
                        m_spells.rogue.pGhostlyStrike = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Gouge") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.rogue.pGouge))
                        m_spells.rogue.pGouge = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Rupture") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.rogue.pRupture))
                        m_spells.rogue.pRupture = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Expose Armor") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.rogue.pExposeArmor))
                        m_spells.rogue.pExposeArmor = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Kidney Shot") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.rogue.pKidneyShot))
                        m_spells.rogue.pKidneyShot = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Cold Blood") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.rogue.pColdBlood))
                        m_spells.rogue.pColdBlood = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Blade Flurry") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.rogue.pBladeFlurry))
                        m_spells.rogue.pBladeFlurry = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Vanish") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.rogue.pVanish))
                        m_spells.rogue.pVanish = pSpellEntry;
                }
                else if (pSpellEntry->IsFitToFamily<SPELLFAMILY_ROGUE, CF_ROGUE_BLIND>())
                {
                    if (IsHigherRankSpell(m_spells.rogue.pBlind))
                        m_spells.rogue.pBlind = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Preparation") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.rogue.pPreparation))
                        m_spells.rogue.pPreparation = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Evasion") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.rogue.pEvasion))
                        m_spells.rogue.pEvasion = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Riposte") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.rogue.pRiposte))
                        m_spells.rogue.pRiposte = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Kick") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.rogue.pKick))
                        m_spells.rogue.pKick = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Sprint") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.rogue.pSprint))
                        m_spells.rogue.pSprint = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0] == "Feint")
                {
                    if (IsHigherRankSpell(m_spells.rogue.pFeint))
                        m_spells.rogue.pFeint = pSpellEntry;
                }
                // Ranked by level rather than by IsHigherRankSpell, because what the rank
                // text says is beside the point here: the enchant is found by name, and
                // the name of the highest level one the rogue can craft is the answer.
                else if (pSpellEntry->SpellName[0].find("Deadly Poison") != std::string::npos)
                {
                    if (!pKnownDeadlyPoison || pKnownDeadlyPoison->spellLevel < pSpellEntry->spellLevel)
                        pKnownDeadlyPoison = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Instant Poison") != std::string::npos)
                {
                    if (!pKnownInstantPoison || pKnownInstantPoison->spellLevel < pSpellEntry->spellLevel)
                        pKnownInstantPoison = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Crippling Poison") != std::string::npos)
                {
                    if (!pKnownCripplingPoison || pKnownCripplingPoison->spellLevel < pSpellEntry->spellLevel)
                        pKnownCripplingPoison = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Wound Poison") != std::string::npos)
                {
                    if (!pKnownWoundPoison || pKnownWoundPoison->spellLevel < pSpellEntry->spellLevel)
                        pKnownWoundPoison = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Mind-numbing Poison") != std::string::npos)
                {
                    if (!pKnownMindNumbingPoison || pKnownMindNumbingPoison->spellLevel < pSpellEntry->spellLevel)
                        pKnownMindNumbingPoison = pSpellEntry;
                }
                break;
            }
            case CLASS_DRUID:
            {
                if (pSpellEntry->SpellName[0].find("Bear Form") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.druid.pBearForm))
                        m_spells.druid.pBearForm = pSpellEntry;
                }
                else if (pSpellEntry->Id == (768)) // Cat Form
                {
                    if (IsHigherRankSpell(m_spells.druid.pCatForm))
                        m_spells.druid.pCatForm = pSpellEntry;
                }
                else if (pSpellEntry->Id == (783)) // Travel Form
                {
                    if (IsHigherRankSpell(m_spells.druid.pTravelForm))
                        m_spells.druid.pTravelForm = pSpellEntry;
                }
                else if (pSpellEntry->Id == (1066)) // Aquatic Form
                {
                    if (IsHigherRankSpell(m_spells.druid.pAquaticForm))
                        m_spells.druid.pAquaticForm = pSpellEntry;
                }
                else if (pSpellEntry->Id == (24858)) // Moonkin Form
                {
                    if (IsHigherRankSpell(m_spells.druid.pMoonkinForm))
                        m_spells.druid.pMoonkinForm = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Wrath") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.druid.pWrath))
                        m_spells.druid.pWrath = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Moonfire") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.druid.pMoonfire))
                        m_spells.druid.pMoonfire = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Starfire") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.druid.pStarfire))
                        m_spells.druid.pStarfire = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Hurricane") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.druid.pHurricane))
                        m_spells.druid.pHurricane = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Insect Swarm") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.druid.pInsectSwarm))
                        m_spells.druid.pInsectSwarm = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Barkskin") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.druid.pBarkskin))
                        m_spells.druid.pBarkskin = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Nature's Grasp") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.druid.pNaturesGrasp))
                        m_spells.druid.pNaturesGrasp = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Mark of the Wild") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.druid.pMarkoftheWild))
                        m_spells.druid.pMarkoftheWild = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Gift of the Wild") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.druid.pGiftoftheWild))
                        m_spells.druid.pGiftoftheWild = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Thorns") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.druid.pThorns))
                        m_spells.druid.pThorns = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Remove Curse") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.druid.pRemoveCurse))
                        m_spells.druid.pRemoveCurse = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Cure Poison") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.druid.pCurePoison))
                        m_spells.druid.pCurePoison = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Abolish Poison") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.druid.pAbolishPoison))
                        m_spells.druid.pAbolishPoison = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Rebirth") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.druid.pRebirth))
                        m_spells.druid.pRebirth = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Innervate") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.druid.pInnervate))
                        m_spells.druid.pInnervate = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Nature's Swiftness") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.druid.pNaturesSwiftness))
                        m_spells.druid.pNaturesSwiftness = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Entangling Roots") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.druid.pEntanglingRoots))
                        m_spells.druid.pEntanglingRoots = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Hibernate") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.druid.pHibernate))
                        m_spells.druid.pHibernate = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Pounce") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.druid.pPounce))
                        m_spells.druid.pPounce = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Ravage") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.druid.pRavage))
                        m_spells.druid.pRavage = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Claw") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.druid.pClaw))
                        m_spells.druid.pClaw = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Shred") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.druid.pShred))
                        m_spells.druid.pShred = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Rake") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.druid.pRake))
                        m_spells.druid.pRake = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Rip") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.druid.pRip))
                        m_spells.druid.pRip = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Ferocious Bite") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.druid.pFerociousBite))
                        m_spells.druid.pFerociousBite = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Tiger's Fury") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.druid.pTigersFury))
                        m_spells.druid.pTigersFury = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Dash") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.druid.pDash))
                        m_spells.druid.pDash = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Cower") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.druid.pCower))
                        m_spells.druid.pCower = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Faerie Fire (Feral)") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.druid.pFaerieFireFeral))
                        m_spells.druid.pFaerieFireFeral = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Faerie Fire") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.druid.pFaerieFire))
                        m_spells.druid.pFaerieFire = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Growl") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.druid.pGrowl))
                        m_spells.druid.pGrowl = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Challenging Roar") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.druid.pChallengingRoar))
                        m_spells.druid.pChallengingRoar = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Demoralizing Roar") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.druid.pDemoralizingRoar))
                        m_spells.druid.pDemoralizingRoar = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Enrage") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.druid.pEnrage))
                        m_spells.druid.pEnrage = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Frenzied Regeneration") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.druid.pFrenziedRegeneration))
                        m_spells.druid.pFrenziedRegeneration = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Swipe") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.druid.pSwipe))
                        m_spells.druid.pSwipe = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Maul") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.druid.pMaul))
                        m_spells.druid.pMaul = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Bash") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.druid.pBash))
                        m_spells.druid.pBash = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Feral Charge") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.druid.pFeralCharge))
                        m_spells.druid.pFeralCharge = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Prowl") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.druid.pProwl))
                        m_spells.druid.pProwl = pSpellEntry;
                }
                else if (pSpellEntry->SpellName[0].find("Tranquility") != std::string::npos)
                {
                    if (IsHigherRankSpell(m_spells.druid.pTranquility))
                        m_spells.druid.pTranquility = pSpellEntry;
                }
                break;
            }
        }

        for (uint32 i = 0; i < MAX_SPELL_EFFECTS; i++)
        {
            switch (pSpellEntry->Effect[i])
            {
                case SPELL_EFFECT_HEAL:
                    // Only the ones that can actually be aimed at somebody.
                    //
                    // Anything carrying SPELL_EFFECT_HEAL landed in this list, Holy Nova
                    // included, and Holy Nova is an area heal centred on the priest: its
                    // implicit target is the caster's party within its own range, so aiming it
                    // at a named ally does nothing for that ally unless they happen to be
                    // standing on the priest. SelectMostEfficientHealingSpell then picked it on
                    // size alone and a healer spent 171 of ~245 casts on it while the tank it
                    // was trying to heal stood eighteen yards away and died. Real heals - Flash
                    // Heal and Heal - got eleven and seven.
                    //
                    // The non-healer path that deliberately uses Holy Nova as an area spell is
                    // untouched; it names the spell directly rather than going through here.
                    if (pSpellEntry->EffectImplicitTargetA[i] == TARGET_UNIT_FRIEND ||
                        pSpellEntry->EffectImplicitTargetA[i] == TARGET_UNIT_CASTER ||
                        pSpellEntry->EffectImplicitTargetA[i] == TARGET_UNIT_FRIEND_NEAR_CASTER)
                        m_spellListDirectHeal.insert(pSpellEntry);
                    break;
                case SPELL_EFFECT_ATTACK_ME:
                    m_spellListTaunt.push_back(pSpellEntry);
                    break;
                case SPELL_EFFECT_RESURRECT:
                case SPELL_EFFECT_RESURRECT_NEW:
                    // The spell map is unordered, so taking the last one seen left the rank
                    // down to hash order rather than to level.
                    if (IsHigherRankSpell(m_resurrectionSpell))
                        m_resurrectionSpell = pSpellEntry;
                    break;
                case SPELL_EFFECT_APPLY_AURA:
                {
                    switch (pSpellEntry->EffectApplyAuraName[i])
                    {
                        case SPELL_AURA_PERIODIC_HEAL:
                            m_spellListPeriodicHeal.insert(pSpellEntry);
                            break;
                        case SPELL_AURA_MOD_TAUNT:
                            m_spellListTaunt.push_back(pSpellEntry);
                            break;
                    }
                    break;
                }
            }
        }
    }

    // The taunt list is consumed first-castable-first, and it was filled straight out of an
    // unordered spell map, so which rank a tank taunted with came down to hash order. A level 47
    // warrior is logged using Mocking Blow rank 2, a level 26 ability, with rank 3 and rank 4 both
    // available to it. The resurrection slot a dozen lines above this already learned the same
    // lesson and takes the highest rank explicitly; this list never did.
    //
    // Two things are wrong and both are fixed by rebuilding it. A spell carrying both
    // SPELL_EFFECT_ATTACK_ME and SPELL_AURA_MOD_TAUNT was pushed twice, and every rank of every
    // chain was kept when only the top one is ever wanted. Keyed by chain so the ranks collapse
    // without the separate abilities collapsing with them: a tank wants Taunt *and* Mocking Blow,
    // it just does not want four Mocking Blows.
    //
    // Ordering by chain head is for determinism rather than tuning -- the previous order varied
    // from one run to the next, which is its own bug -- though for a warrior it does happen to
    // yield the order a tank would choose: Taunt (355), then Mocking Blow (694), then Challenging
    // Shout (1161).
    if (!m_spellListTaunt.empty())
    {
        std::map<uint32, SpellEntry const*> topRankByChain;
        for (SpellEntry const* pTaunt : m_spellListTaunt)
        {
            uint32 const chain = sSpellMgr.GetFirstSpellInChain(pTaunt->Id);
            auto itr = topRankByChain.find(chain);
            if (itr == topRankByChain.end() || pTaunt->GetRank() > itr->second->GetRank())
                topRankByChain[chain] = pTaunt;
        }

        m_spellListTaunt.clear();
        for (auto const& entry : topRankByChain)
            m_spellListTaunt.push_back(entry.second);
    }

    switch (me->GetClass())
    {
        case CLASS_PALADIN:
        {
            if (pSealOfFury && m_role == ROLE_TANK)
                m_spells.paladin.pSeal = pSealOfFury;
            else if (pSealOfCommand)
                m_spells.paladin.pSeal = pSealOfCommand;
            else
                m_spells.paladin.pSeal = pSealOfRighteousness;

            m_blessings.pMight = pBlessingOfMight;
            m_blessings.pWisdom = pBlessingOfWisdom;
            m_blessings.pKings = pBlessingOfKings;
            m_blessings.pSanctuary = pBlessingOfSanctuary;
            m_blessings.pLight = pBlessingOfLight;

            // A blessing is single target, so which one to cast is a fact about the person
            // receiving it and not about the paladin. This slot is now only the paladin's own
            // blessing and the fallback for a target it cannot classify; SelectBlessingForTarget
            // decides the rest at cast time.
            m_spells.paladin.pBlessingBuff = SelectBlessingForTarget(me);

            // Only one aura runs at a time, so it follows the paladin's own job. The three
            // resistance auras are last resorts rather than choices: they are worth running on
            // specific fights, and drawing one at random is how a raid ended up with Fire
            // Resistance Aura where Devotion should have been.
            SpellEntry const* pPreferredAura = nullptr;
            switch (m_role)
            {
                case ROLE_TANK:
                    pPreferredAura = pDevotionAura;
                    break;
                case ROLE_HEALER:
                    pPreferredAura = pConcentrationAura;
                    break;
                case ROLE_MELEE_DPS:
                    pPreferredAura = pSanctityAura ? pSanctityAura : pRetributionAura;
                    break;
                default:
                    break;
            }

            SpellEntry const* const auraChoices[] = { pPreferredAura, pDevotionAura, pRetributionAura,
                pConcentrationAura, pFireResistanceAura, pFrostResistanceAura, pShadowResistanceAura };
            for (SpellEntry const* pAuraChoice : auraChoices)
            {
                if (pAuraChoice)
                {
                    m_spells.paladin.pAura = pAuraChoice;
                    break;
                }
            }

            if (!m_spells.paladin.pCleanse && pPurify)
                m_spells.paladin.pCleanse = pPurify;

            break;
        }
        case CLASS_SHAMAN:
        {
            m_totems.pWindfury = pWindfuryTotem;
            m_totems.pGraceOfAir = pGraceOfAirTotem;
            m_totems.pNatureResistance = pNatureResistanceTotem;
            m_totems.pWindwall = pWindwallTotem;
            m_totems.pTranquilAir = pTranquilAirTotem;
            m_totems.pStrengthOfEarth = pStrengthOfEarthTotem;
            m_totems.pStoneskin = pStoneskinTotem;
            m_totems.pStoneclaw = pStoneclawtotem;
            m_totems.pTremor = pTremorTotem;
            m_totems.pEarthbind = pEarthbindTotem;
            m_totems.pSearing = pSearingTotem;
            m_totems.pMagma = pMagmaTotem;
            m_totems.pFireNova = pFireNovaTotem;
            m_totems.pFlametongue = pFlametongueTotem;
            m_totems.pFrostResistance = pFrostResistanceTotem;
            m_totems.pManaSpring = pManaSpringTotem;
            m_totems.pHealingStream = pHealingStreamTotem;
            m_totems.pPoisonCleansing = pPoisonCleansingTotem;
            m_totems.pDiseaseCleansing = pDiseaseCleansingTotem;
            m_totems.pFireResistance = pFireResistanceTotem;
            m_totems.pGrounding = pGroundingTotem;

            // What the bot would drop knowing nothing about the situation. SummonShamanTotems asks
            // again per school every time a slot is empty, so this is the resting choice and the
            // diagnostic view rather than a decision frozen for the life of the bot.
            m_spells.shaman.pAirTotem = SelectTotemForSlot(TOTEM_SLOT_AIR);
            m_spells.shaman.pEarthTotem = SelectTotemForSlot(TOTEM_SLOT_EARTH);
            m_spells.shaman.pFireTotem = SelectTotemForSlot(TOTEM_SLOT_FIRE);
            m_spells.shaman.pWaterTotem = SelectTotemForSlot(TOTEM_SLOT_WATER);

            // Windfury for anyone who swings the weapon. For a caster the imbue barely matters,
            // so this mainly needs to stop being a coin toss.
            SpellEntry const* const weaponBuffChoices[] = {
                (m_role == ROLE_MELEE_DPS || m_role == ROLE_TANK) ? pWindfuryWeapon : nullptr,
                pRockbiterWeapon, pFrostbrandWeapon, pWindfuryWeapon };
            for (SpellEntry const* pWeaponBuffChoice : weaponBuffChoices)
            {
                if (pWeaponBuffChoice)
                {
                    m_spells.shaman.pWeaponBuff = pWeaponBuffChoice;
                    break;
                }
            }

            break;
        }
        case CLASS_MAGE:
        {
            if (!m_spells.mage.pIceArmor && pFrostArmor)
                m_spells.mage.pIceArmor = pFrostArmor;

            std::vector<SpellEntry const*> polymorph;
            if (pPolymorphSheep)
                polymorph.push_back(pPolymorphSheep);
            if (pPolymorphCow)
                polymorph.push_back(pPolymorphCow);
            if (pPolymorphPig)
                polymorph.push_back(pPolymorphPig);
            if (pPolymorphTurtle)
                polymorph.push_back(pPolymorphTurtle);
            if (!polymorph.empty())
                m_spells.mage.pPolymorph = SelectRandomContainerElement(polymorph);

            break;
        }
        case CLASS_WARLOCK:
        {
            if (!m_spells.warlock.pDemonArmor && pDemonSkin)
                m_spells.warlock.pDemonArmor = pDemonSkin;

            break;
        }
        case CLASS_ROGUE:
        {
            // Rogues can only craft an item that applies the poison, they don't know the actual poison
            // enchant. The two share a name exactly, so the crafting spell the rogue knows names the
            // enchant to look for.
            //
            // This used to search for the base name and take the highest level match, which sounds
            // equivalent and is not: ranks past the first are named "Deadly Poison II" and upwards, so an
            // exact match on "Deadly Poison" could only ever find rank 1. Every rogue bot in the game has
            // been applying the level 30 poison, and the level 20 Instant Poison, whatever its level.
            auto GetPoisonEnchant = [](SpellEntry const* pKnownPoison) -> SpellEntry const*
            {
                if (!pKnownPoison)
                    return nullptr;

                for (uint32 i = 0; i < sSpellMgr.GetMaxSpellId(); i++)
                {
                    if (SpellEntry const* pSpellEntry = sSpellMgr.GetSpellEntry(i))
                    {
                        if (pSpellEntry->Effect[0] == SPELL_EFFECT_ENCHANT_ITEM_TEMPORARY &&
                            pSpellEntry->SpellName[0] == pKnownPoison->SpellName[0])
                        {
                            return pSpellEntry;
                        }
                    }
                }
                return nullptr;
            };

            // Damage poisons, best first, and chosen rather than rolled for. Both weapons used to
            // take a random pick out of everything known, so a rogue could spend a dungeon with
            // Mind-numbing Poison on one hand and Crippling on the other: two effects that do no
            // damage at all, on a class whose poisons are a real part of its output.
            //
            // Deadly leads where it is known, being the strongest, and Instant takes the off hand
            // behind it. Below thirty only Instant exists and it goes on both.
            SpellEntry const* pBestDamagePoison = nullptr;
            SpellEntry const* pInstant = GetPoisonEnchant(pKnownInstantPoison);

            for (SpellEntry const* pKnownPoison : { pKnownDeadlyPoison, pKnownWoundPoison,
                                                    pKnownInstantPoison })
            {
                if (SpellEntry const* pPoisonSpell = GetPoisonEnchant(pKnownPoison))
                {
                    pBestDamagePoison = pPoisonSpell;
                    break;
                }
            }

            if (pBestDamagePoison)
            {
                m_spells.rogue.pMainHandPoison = pBestDamagePoison;
                m_spells.rogue.pOffHandPoison = pInstant ? pInstant : pBestDamagePoison;
            }
            else
            {
                // Nothing that does damage. A utility poison is still better than a bare weapon.
                for (SpellEntry const* pKnownPoison : { pKnownCripplingPoison,
                                                        pKnownMindNumbingPoison })
                {
                    if (SpellEntry const* pPoisonSpell = GetPoisonEnchant(pKnownPoison))
                    {
                        m_spells.rogue.pMainHandPoison = pPoisonSpell;
                        m_spells.rogue.pOffHandPoison = pPoisonSpell;
                        break;
                    }
                }
            }

            break;
        }
    }
}

// Names every slot the function above fills, so a null one can be seen from the outside.
// An unfilled slot presents as "the bot never uses this spell", which is indistinguishable
// from a rotation bug, and several have sat null for the life of the file on that account.
std::vector<CombatBotBaseAI::SpellSlot> CombatBotBaseAI::GetSpellSlots() const
{
#define SLOT(cls, member) CombatBotBaseAI::SpellSlot{ #member, m_spells.cls.member }

    switch (me->GetClass())
    {
        case CLASS_PALADIN:
            return { SLOT(paladin, pAura), SLOT(paladin, pSeal), SLOT(paladin, pBlessingBuff),
                     SLOT(paladin, pBlessingOfProtection), SLOT(paladin, pBlessingOfFreedom),
                     SLOT(paladin, pBlessingOfSacrifice), SLOT(paladin, pHammerOfJustice),
                     SLOT(paladin, pJudgement), SLOT(paladin, pExorcism), SLOT(paladin, pConsecration),
                     SLOT(paladin, pHammerOfWrath), SLOT(paladin, pCleanse), SLOT(paladin, pDivineShield),
                     SLOT(paladin, pLayOnHands), SLOT(paladin, pRighteousFury), SLOT(paladin, pHolyShock),
                     SLOT(paladin, pDivineFavor), SLOT(paladin, pHolyWrath), SLOT(paladin, pTurnEvil),
                     SLOT(paladin, pHolyShield), SLOT(paladin, pSealOfWisdom), SLOT(paladin, pSealOfLight),
                     SLOT(paladin, pSealOfTheCrusader) };
        case CLASS_SHAMAN:
            return { SLOT(shaman, pLightningBolt), SLOT(shaman, pChainLightning), SLOT(shaman, pEarthShock),
                     SLOT(shaman, pFlameShock), SLOT(shaman, pFrostShock), SLOT(shaman, pPurge),
                     SLOT(shaman, pStormstrike), SLOT(shaman, pElementalMastery), SLOT(shaman, pLightningShield),
                     SLOT(shaman, pGhostWolf), SLOT(shaman, pCureDisease), SLOT(shaman, pCurePoison),
                     SLOT(shaman, pAirTotem), SLOT(shaman, pEarthTotem), SLOT(shaman, pFireTotem),
                     SLOT(shaman, pWaterTotem), SLOT(shaman, pManaTideTotem), SLOT(shaman, pWeaponBuff),
                     SLOT(shaman, pChainHeal), SLOT(shaman, pNaturesSwiftness) };
        case CLASS_HUNTER:
            return { SLOT(hunter, pAspectOfTheCheetah), SLOT(hunter, pAspectOfTheMonkey),
                     SLOT(hunter, pAspectOfTheHawk), SLOT(hunter, pSerpentSting), SLOT(hunter, pArcaneShot),
                     SLOT(hunter, pAimedShot), SLOT(hunter, pMultiShot), SLOT(hunter, pConcussiveShot),
                     SLOT(hunter, pWingClip), SLOT(hunter, pHuntersMark), SLOT(hunter, pMongooseBite),
                     SLOT(hunter, pRaptorStrike), SLOT(hunter, pDisengage), SLOT(hunter, pFeignDeath),
                     SLOT(hunter, pFreezingTrap), SLOT(hunter, pScareBeast), SLOT(hunter, pVolley),
                     SLOT(hunter, pRapidFire), SLOT(hunter, pTrueshotAura), SLOT(hunter, pTranquilizingShot) };
        case CLASS_MAGE:
            return { SLOT(mage, pIceArmor), SLOT(mage, pArcaneIntellect), SLOT(mage, pArcaneBrilliance),
                     SLOT(mage, pIceBarrier), SLOT(mage, pManaShield), SLOT(mage, pFireWard), SLOT(mage, pPolymorph),
                     SLOT(mage, pFrostbolt), SLOT(mage, pFireBlast), SLOT(mage, pFireball),
                     SLOT(mage, pArcaneExplosion), SLOT(mage, pFrostNova), SLOT(mage, pConeofCold),
                     SLOT(mage, pBlink), SLOT(mage, pCounterspell), SLOT(mage, pPresenceOfMind),
                     SLOT(mage, pArcanePower), SLOT(mage, pRemoveLesserCurse), SLOT(mage, pScorch),
                     SLOT(mage, pPyroblast), SLOT(mage, pEvocation), SLOT(mage, pIceBlock),
                     SLOT(mage, pBlizzard), SLOT(mage, pFlamestrike), SLOT(mage, pBlastWave),
                     SLOT(mage, pCombustion), SLOT(mage, pColdSnap), SLOT(mage, pConjureManaGem) };
        case CLASS_PRIEST:
            return { SLOT(priest, pPowerWordFortitude), SLOT(priest, pDivineSpirit),
                     SLOT(priest, pPrayerofSpirit), SLOT(priest, pPrayerofFortitude),
                     SLOT(priest, pPrayerofShadowProtection), SLOT(priest, pInnerFire),
                     SLOT(priest, pShadowProtection), SLOT(priest, pPowerWordShield), SLOT(priest, pHolyNova),
                     SLOT(priest, pHolyFire), SLOT(priest, pMindBlast), SLOT(priest, pMindFlay),
                     SLOT(priest, pShadowWordPain), SLOT(priest, pInnerFocus), SLOT(priest, pAbolishDisease),
                     SLOT(priest, pDispelMagic), SLOT(priest, pManaBurn), SLOT(priest, pDevouringPlague),
                     SLOT(priest, pPsychicScream), SLOT(priest, pShadowform), SLOT(priest, pVampiricEmbrace),
                     SLOT(priest, pSilence), SLOT(priest, pFade), SLOT(priest, pShackleUndead),
                     SLOT(priest, pSmite), SLOT(priest, pPrayerOfHealing), SLOT(priest, pPowerInfusion),
                     SLOT(priest, pFearWard), SLOT(priest, pCureDisease), SLOT(priest, pDesperatePrayer) };
        case CLASS_WARLOCK:
            return { SLOT(warlock, pDemonArmor), SLOT(warlock, pDeathCoil), SLOT(warlock, pDetectInvisibility),
                     SLOT(warlock, pShadowWard), SLOT(warlock, pShadowBolt), SLOT(warlock, pCorruption),
                     SLOT(warlock, pConflagrate), SLOT(warlock, pShadowburn), SLOT(warlock, pSearingPain),
                     SLOT(warlock, pImmolate), SLOT(warlock, pRainOfFire), SLOT(warlock, pDemonicSacrifice),
                     SLOT(warlock, pDrainLife), SLOT(warlock, pSiphonLife), SLOT(warlock, pBanish),
                     SLOT(warlock, pFear), SLOT(warlock, pHowlofTerror), SLOT(warlock, pCurseofAgony),
                     SLOT(warlock, pCurseofDoom), SLOT(warlock, pCurseoftheElements),
                     SLOT(warlock, pCurseofShadow), SLOT(warlock, pCurseofRecklessness),
                     SLOT(warlock, pCurseofTongues), SLOT(warlock, pCurseofExhaustion), SLOT(warlock, pLifeTap),
                     SLOT(warlock, pHellfire), SLOT(warlock, pDarkPact), SLOT(warlock, pDrainSoul),
                     SLOT(warlock, pCreateHealthstone), SLOT(warlock, pCreateSoulstone) };
        case CLASS_WARRIOR:
            return { SLOT(warrior, pBattleStance), SLOT(warrior, pBerserkerStance),
                     SLOT(warrior, pDefensiveStance), SLOT(warrior, pCharge), SLOT(warrior, pIntercept),
                     SLOT(warrior, pOverpower), SLOT(warrior, pHeroicStrike), SLOT(warrior, pCleave),
                     SLOT(warrior, pExecute), SLOT(warrior, pMortalStrike), SLOT(warrior, pBloodthirst),
                     SLOT(warrior, pBloodrage), SLOT(warrior, pBerserkerRage), SLOT(warrior, pRecklessness),
                     SLOT(warrior, pRetaliation), SLOT(warrior, pDeathWish), SLOT(warrior, pIntimidatingShout),
                     SLOT(warrior, pPummel), SLOT(warrior, pRend), SLOT(warrior, pDisarm),
                     SLOT(warrior, pWhirlwind), SLOT(warrior, pBattleShout), SLOT(warrior, pDemoralizingShout),
                     SLOT(warrior, pHamstring), SLOT(warrior, pThunderClap), SLOT(warrior, pSweepingStrikes),
                     SLOT(warrior, pLastStand), SLOT(warrior, pShieldBlock), SLOT(warrior, pShieldWall),
                     SLOT(warrior, pShieldBash), SLOT(warrior, pShieldSlam), SLOT(warrior, pSunderArmor),
                     SLOT(warrior, pRevenge), SLOT(warrior, pTaunt),
                     SLOT(warrior, pConcussionBlow), SLOT(warrior, pPiercingHowl) };
        case CLASS_ROGUE:
            return { SLOT(rogue, pSliceAndDice), SLOT(rogue, pSinisterStrike), SLOT(rogue, pAdrenalineRush),
                     SLOT(rogue, pEviscerate), SLOT(rogue, pStealth), SLOT(rogue, pGarrote),
                     SLOT(rogue, pAmbush), SLOT(rogue, pCheapShot), SLOT(rogue, pPremeditation),
                     SLOT(rogue, pBackstab), SLOT(rogue, pHemorrhage), SLOT(rogue, pGhostlyStrike),
                     SLOT(rogue, pGouge), SLOT(rogue, pRupture), SLOT(rogue, pExposeArmor),
                     SLOT(rogue, pKidneyShot), SLOT(rogue, pColdBlood), SLOT(rogue, pBladeFlurry),
                     SLOT(rogue, pVanish), SLOT(rogue, pBlind), SLOT(rogue, pPreparation),
                     SLOT(rogue, pEvasion), SLOT(rogue, pRiposte), SLOT(rogue, pKick), SLOT(rogue, pSprint),
                     SLOT(rogue, pMainHandPoison), SLOT(rogue, pOffHandPoison), SLOT(rogue, pFeint) };
        case CLASS_DRUID:
            return { SLOT(druid, pBearForm), SLOT(druid, pCatForm), SLOT(druid, pTravelForm),
                     SLOT(druid, pAquaticForm), SLOT(druid, pMoonkinForm), SLOT(druid, pWrath),
                     SLOT(druid, pMoonfire), SLOT(druid, pStarfire), SLOT(druid, pHurricane),
                     SLOT(druid, pInsectSwarm), SLOT(druid, pBarkskin), SLOT(druid, pNaturesGrasp),
                     SLOT(druid, pMarkoftheWild), SLOT(druid, pGiftoftheWild), SLOT(druid, pThorns),
                     SLOT(druid, pRemoveCurse), SLOT(druid, pCurePoison), SLOT(druid, pAbolishPoison),
                     SLOT(druid, pRebirth), SLOT(druid, pFaerieFire), SLOT(druid, pInnervate),
                     SLOT(druid, pNaturesSwiftness), SLOT(druid, pEntanglingRoots), SLOT(druid, pHibernate),
                     SLOT(druid, pProwl), SLOT(druid, pPounce), SLOT(druid, pRavage), SLOT(druid, pClaw),
                     SLOT(druid, pShred), SLOT(druid, pRake), SLOT(druid, pRip), SLOT(druid, pFerociousBite),
                     SLOT(druid, pTigersFury), SLOT(druid, pDash), SLOT(druid, pFaerieFireFeral),
                     SLOT(druid, pCower), SLOT(druid, pGrowl), SLOT(druid, pChallengingRoar),
                     SLOT(druid, pDemoralizingRoar), SLOT(druid, pEnrage), SLOT(druid, pFrenziedRegeneration),
                     SLOT(druid, pSwipe), SLOT(druid, pMaul), SLOT(druid, pBash), SLOT(druid, pFeralCharge),
                     SLOT(druid, pTranquility) };
    }

#undef SLOT

    return {};
}

// Whether using this item is what casts this spell.
static bool ItemAppliesSpell(ItemPrototype const* pProto, SpellEntry const* pSpellEntry)
{
    for (const auto& itemSpell : pProto->Spells)
    {
        if (itemSpell.SpellId == pSpellEntry->Id &&
            itemSpell.SpellTrigger == ITEM_SPELLTRIGGER_ON_USE)
            return true;
    }
    return false;
}

// The item whose use casts this spell, if one exists. A rogue never learns a poison enchant: it
// learns the trade spell that makes the vial, and the vial carries the enchant as its on-use
// spell. So the enchant is all the bot has written down, and the item that applies it has to be
// found by asking what each item does. Only worth doing once, when stocking up.
static ItemPrototype const* FindItemApplyingSpell(SpellEntry const* pSpellEntry)
{
    for (auto const& itr : sObjectMgr.GetItemPrototypeMap())
    {
        if (ItemAppliesSpell(&itr.second, pSpellEntry))
            return &itr.second;
    }
    return nullptr;
}

// The same thing among what the bot is carrying, which is a few dozen slots rather than the whole
// item table, and answers the question that matters at the point of use: is there a vial left.
static Item* FindCarriedItemApplyingSpell(Player const* pPlayer, SpellEntry const* pSpellEntry)
{
    for (int i = INVENTORY_SLOT_ITEM_START; i < INVENTORY_SLOT_ITEM_END; ++i)
    {
        Item* pItem = pPlayer->GetItemByPos(INVENTORY_SLOT_BAG_0, i);
        if (pItem && ItemAppliesSpell(pItem->GetProto(), pSpellEntry))
            return pItem;
    }

    for (int i = INVENTORY_SLOT_BAG_START; i < INVENTORY_SLOT_BAG_END; ++i)
    {
        Bag* pBag = (Bag*)pPlayer->GetItemByPos(INVENTORY_SLOT_BAG_0, i);
        if (!pBag)
            continue;

        for (uint32 j = 0; j < pBag->GetBagSize(); ++j)
        {
            Item* pItem = pBag->GetItemByPos(j);
            if (pItem && ItemAppliesSpell(pItem->GetProto(), pSpellEntry))
                return pItem;
        }
    }

    return nullptr;
}

// A carried item by id. Player has GetItemCount, which answers how many, and GetItemByPos, which
// answers what is in a slot, but nothing that hands back the item itself given its entry.
static Item* FindCarriedItemById(Player const* pPlayer, uint32 itemId)
{
    for (int i = INVENTORY_SLOT_ITEM_START; i < INVENTORY_SLOT_ITEM_END; ++i)
    {
        Item* pItem = pPlayer->GetItemByPos(INVENTORY_SLOT_BAG_0, i);
        if (pItem && pItem->GetEntry() == itemId)
            return pItem;
    }

    for (int i = INVENTORY_SLOT_BAG_START; i < INVENTORY_SLOT_BAG_END; ++i)
    {
        Bag* pBag = (Bag*)pPlayer->GetItemByPos(INVENTORY_SLOT_BAG_0, i);
        if (!pBag)
            continue;

        for (uint32 j = 0; j < pBag->GetBagSize(); ++j)
        {
            Item* pItem = pBag->GetItemByPos(j);
            if (pItem && pItem->GetEntry() == itemId)
                return pItem;
        }
    }

    return nullptr;
}

void CombatBotBaseAI::AddAllSpellReagents()
{
    // m_spells.raw is a view over the class union and nothing else, so walking it alone misses
    // every spell held outside it. That is the totem pool and the blessing pool, and the totem
    // pool is the one that costs something: a shaman totem needs the matching totem item in the
    // bag, the shaman never had one, and Spell::CheckCast answers SPELL_FAILED_ITEM_GONE. One
    // Wailing Caverns run has Searing Totem refused six hundred and forty seven times for it -
    // the fire slot has never worked on any shaman bot, in any fight.
    //
    // Collected into one list rather than stocked by a second loop so that the "have I got one
    // already" test still sees the whole set, and a spell that appears in both pools is only
    // paid for once.
    std::vector<SpellEntry const*> spellsNeedingReagents(std::begin(m_spells.raw.spells),
                                                         std::end(m_spells.raw.spells));
    for (SpellEntry const* pTotem : { m_totems.pWindfury, m_totems.pGraceOfAir,
                                      m_totems.pNatureResistance, m_totems.pWindwall,
                                      m_totems.pTranquilAir, m_totems.pStrengthOfEarth,
                                      m_totems.pStoneskin, m_totems.pStoneclaw, m_totems.pTremor,
                                      m_totems.pEarthbind, m_totems.pSearing, m_totems.pMagma,
                                      m_totems.pFireNova, m_totems.pFlametongue,
                                      m_totems.pFrostResistance, m_totems.pManaSpring,
                                      m_totems.pHealingStream, m_totems.pPoisonCleansing,
                                      m_totems.pDiseaseCleansing, m_totems.pFireResistance,
                                      m_totems.pGrounding })
        spellsNeedingReagents.push_back(pTotem);

    // One reagent per subgroup the party spell is actually cast on. Arcane Brilliance,
    // both prayers and Gift of the Wild are target 37 and spend one item each cast.
    // Ten covers a raid of eight subgroups and one recast of the caster's own party.
    // Prayer of Fortitude and Prayer of Spirit both take Sacred Candle, so those add.
    std::map<uint32, uint32> reagentNeeds;
    for (const auto& pSpell : spellsNeedingReagents)
    {
        if (!pSpell)
            continue;

        bool partyBuff = false;
        for (uint32 effect = 0; effect < MAX_SPELL_EFFECTS; ++effect)
            if (pSpell->EffectImplicitTargetA[effect] == TARGET_UNIT_FRIEND_AND_PARTY)
                partyBuff = true;

        uint32 const perSpell = partyBuff ? 10u : 1u;
        for (const auto& reagent : pSpell->Reagent)
        {
            if (!reagent)
                continue;
            uint32& need = reagentNeeds[reagent];
            if (partyBuff)
                need += perSpell;
            else if (need < perSpell)
                need = perSpell;
        }
    }

    for (auto const& needed : reagentNeeds)
    {
        uint32 const have = me->GetItemCount(needed.first);
        if (have < needed.second)
            AddItemToInventory(needed.first, needed.second - have);
    }

    for (const auto& pSpell : spellsNeedingReagents)
    {
        if (pSpell)
        {
            for (const auto& totem : pSpell->Totem)
            {
                if (totem && !me->HasItemCount(totem, 1))
                    AddItemToInventory(totem);
            }

            // A weapon enchant the bot has picked but never learned comes out of an item, and the
            // item is the thing it is short of. Rogue poisons are the only ones: the vial is a
            // reagent in everything but the field it is filed under, so it is stocked like one,
            // once, and runs out like one. Both hands share the stack when they share a poison.
            if (pSpell->Effect[0] == SPELL_EFFECT_ENCHANT_ITEM_TEMPORARY && !me->HasSpell(pSpell->Id))
            {
                if (ItemPrototype const* pProto = FindItemApplyingSpell(pSpell))
                    if (!me->HasItemCount(pProto->ItemId, 1))
                        AddItemToInventory(pProto->ItemId, pProto->GetMaxStackSize());
            }
        }
    }
}

bool CombatBotBaseAI::AreOthersOnSameTarget(ObjectGuid guid, bool checkMelee, bool checkSpells) const
{
    Group* pGroup = me->GetGroup();
    if (!pGroup)
        return false;

    for (GroupReference* itr = pGroup->GetFirstMember(); itr != nullptr; itr = itr->next())
    {
        if (Player* pMember = itr->getSource())
        {
            // Not self.
            if (pMember == me)
                continue;

            // Not the target itself.
            if (pMember->GetObjectGuid() == guid)
                continue;

            if (pMember->GetTargetGuid() == guid)
            {
                if (checkMelee && pMember->HasUnitState(UNIT_STATE_MELEE_ATTACKING))
                    return true;

                if (checkSpells && pMember->IsNonMeleeSpellCasted())
                    return true;
            }
        }
    }
    return false;
}

// A heal whose only target is the caster, such as Desperate Prayer. It is in the direct heal list
// because a healer does heal itself with it, and aimed at anybody else it lands on the healer.
static bool IsSelfOnlyHeal(SpellEntry const* pSpellEntry)
{
    for (uint32 i = 0; i < MAX_SPELL_EFFECTS; i++)
    {
        if (pSpellEntry->Effect[i] == SPELL_EFFECT_HEAL &&
            pSpellEntry->EffectImplicitTargetA[i] == TARGET_UNIT_CASTER)
            return true;
    }
    return false;
}

bool CombatBotBaseAI::FindAndHealInjuredAlly(float selfHealPercent, float groupHealPercent)
{
    Unit* pTarget = SelectHealTarget(selfHealPercent, groupHealPercent);
    if (!pTarget)
        return false;

    return HealInjuredTarget(pTarget);
}

template <class T>
SpellEntry const* CombatBotBaseAI::SelectMostEfficientHealingSpell(Unit const* pTarget, std::set<SpellEntry const*, T>& spellList) const
{
    // Sized against the hole that will be left once the heals already in flight land. Matching
    // the raw deficit meant every healer reaching the same target sized its spell to the whole
    // hole: Majordomo, fight 59, put 47 Greater Heals out at 61 percent overheal, about one point
    // of healing per point of mana, which emptied the priests in a hundred seconds.
    int32 const missing = int32(pTarget->GetMaxHealth() - pTarget->GetHealth()) - GetIncomingHeals(pTarget);
    return SelectMostEfficientHealingSpell(pTarget, std::max(missing, 1), spellList);
}

static constexpr float CB_GREATER_HEAL_ABOVE_PCT = 70.0f;

template <class T>
SpellEntry const* CombatBotBaseAI::SelectMostEfficientHealingSpell(Unit const* pTarget, int32 missingHealth, std::set<SpellEntry const*, T>& spellList) const
{
    // Greater Heal on a target that is still high is the priest's mana going on a three second cast
    // whose result the next hit makes stale. Eleven of them in one Emperor fight, most on the tank
    // above seventy percent, emptied the priest in seventy five seconds. Kept as the fallback for
    // when nothing else in the book can be cast.
    bool const holdGreaterHeal = pTarget->GetHealthPercent() > CB_GREATER_HEAL_ABOVE_PCT;

    // Among the ranks that fit the hole about as well as the best fit does, the one that heals the
    // most per point of mana. Closest fit alone took whichever spell landed nearest, and on
    // Majordomo, 2026-12-26, that was top-rank Flash Heal and Greater Heal ranks four and five at
    // 2.0 to 2.4 healing per mana while Heal and the lower ranks sat at 2.5 to 4.0 in the same
    // book; the healers were dry at ninety seconds. "About as well" is within a fifth of the hole
    // or 150, whichever is larger, past the best fit's own miss.
    auto pick = [&](bool skipGreaterHeal) -> SpellEntry const*
    {
        struct Option { SpellEntry const* spell; int32 diff; float perMana; };
        std::vector<Option> options;

        // The rank closest to the hole, judged by what each would really heal. The list is ordered
        // by base points, which is no longer the order once spell power is added -- the bonus
        // scales with cast time, so a geared priest's Flash Heal and Heal swap places -- so every
        // entry is weighed rather than stopping at the first one that falls short.
        for (const auto pSpellEntry : spellList)
        {
            if (pTarget != me && IsSelfOnlyHeal(pSpellEntry))
                continue;

            if (skipGreaterHeal && pSpellEntry->SpellName[0] == "Greater Heal")
                continue;

            if (!CanTryToCastSpell(pTarget, pSpellEntry))
                continue;

            int32 const amount = EstimateHealAmount(pTarget, pSpellEntry);
            uint32 const cost = Spell::CalculatePowerCost(pSpellEntry, me, nullptr, nullptr, false);
            float const fitted = float(std::min(amount, missingHealth));
            options.push_back({ pSpellEntry, std::abs(amount - missingHealth),
                                cost ? fitted / float(cost) : fitted });
        }

        if (options.empty())
            return nullptr;

        int32 best = INT32_MAX;
        for (Option const& o : options)
            best = std::min(best, o.diff);
        int32 const slack = best + std::max(150, missingHealth / 5);

        SpellEntry const* pHealSpell = nullptr;
        float bestPerMana = -1.0f;
        int32 bestDiff = INT32_MAX;
        for (Option const& o : options)
            if (o.diff <= slack &&
                (o.perMana > bestPerMana || (o.perMana == bestPerMana && o.diff < bestDiff)))
            {
                pHealSpell = o.spell;
                bestPerMana = o.perMana;
                bestDiff = o.diff;
            }

        return pHealSpell;
    };

    if (holdGreaterHeal)
        if (SpellEntry const* pHealSpell = pick(true))
            return pHealSpell;

    return pick(false);
}

int32 CombatBotBaseAI::EstimateHealAmount(Unit const* pTarget, SpellEntry const* pSpellEntry) const
{
    float total = 0.0f;

    for (uint32 i = 0; i < MAX_SPELL_EFFECTS; i++)
    {
        SpellEffectIndex const eff = SpellEffectIndex(i);
        float const base = float(pSpellEntry->CalculateSimpleValue(eff)) +
                           float(std::max(0, pSpellEntry->EffectDieSides[i] - 1)) / 2.0f;

        switch (pSpellEntry->Effect[i])
        {
            case SPELL_EFFECT_HEAL:
            {
                float const done = me->SpellHealingBonusDone(pTarget, pSpellEntry, eff, base, HEAL);
                total += pTarget->SpellHealingBonusTaken(me, pSpellEntry, eff, done, HEAL);
                break;
            }
            case SPELL_EFFECT_APPLY_AURA:
            case SPELL_EFFECT_PERSISTENT_AREA_AURA:
            case SPELL_EFFECT_APPLY_AREA_AURA_PARTY:
            {
                if (pSpellEntry->EffectApplyAuraName[i] != SPELL_AURA_PERIODIC_HEAL ||
                    !pSpellEntry->EffectAmplitude[i])
                    break;

                int32 const ticks = pSpellEntry->GetDuration() / int32(pSpellEntry->EffectAmplitude[i]);
                if (ticks <= 0)
                    break;

                float const done = me->SpellHealingBonusDone(pTarget, pSpellEntry, eff, base, DOT);
                total += ticks * pTarget->SpellHealingBonusTaken(me, pSpellEntry, eff, done, DOT);
                break;
            }
        }
    }

    return int32(total);
}

int32 CombatBotBaseAI::GetIncomingdamage(Unit const* pTarget) const
{
    int32 damage = 0;
    for (auto const& pAttacker : pTarget->GetAttackers())
        if (pAttacker->CanReachWithMeleeAutoAttack(pTarget))
            damage += int32((pAttacker->GetFloatValue(UNIT_FIELD_MINDAMAGE) + pAttacker->GetFloatValue(UNIT_FIELD_MAXDAMAGE)) / 2);
    return damage;
}

bool CombatBotBaseAI::HealInjuredTarget(Unit* pTarget)
{
    // Put a HoT on the target if only missing a little health.
    if (pTarget->GetHealthPercent() >= 80.0f &&
       !pTarget->HasAuraType(SPELL_AURA_PERIODIC_HEAL))
    {
        if (HealInjuredTargetPeriodic(pTarget))
            return true;
    }

    if (HealInjuredTargetDirect(pTarget))
        return true;

    return false;
}

bool CombatBotBaseAI::HealInjuredTargetPeriodic(Unit* pTarget)
{
    if (SpellEntry const* pHealSpell = SelectMostEfficientHealingSpell(pTarget, m_spellListPeriodicHeal))
    {
        if (CanTryToCastSpell(pTarget, pHealSpell))
        {
            if (DoCastSpell(pTarget, pHealSpell) == SPELL_CAST_OK)
                return true;
        }
    }

    return false;
}

// How much of one target's share of a group heal a member has to be missing to count as needing
// it. Below this the share is mostly overheal, and a group heal that is mostly overheal is the
// most expensive way in the game to top people off.
static constexpr float CB_GROUP_HEAL_USEFUL_SHARE = 0.6f;

// A group heal stops paying for itself once the bar is rationed for the tank, unless almost the
// whole party is hurt.
static constexpr uint32 CB_GROUP_HEAL_MIN_TARGETS = 3;
static constexpr uint32 CB_GROUP_HEAL_RATIONED_MIN_TARGETS = 4;

// Tranquility is a five minute cooldown and ten seconds standing still, so it waits for the party
// to be in real trouble rather than merely scratched.
static constexpr float CB_TRANQUILITY_HEALTH_PERCENT = 50.0f;

// The cheapest known rank of a spell whose estimate still reaches the amount wanted, or the top
// rank when none does. Group heals are held as their top rank only, so this walks the chain down.
static SpellEntry const* SelectRankForHeal(CombatBotBaseAI const* pAI, Player* pCaster, Unit const* pTarget,
                                           SpellEntry const* pTopRank, int32 wanted)
{
    SpellEntry const* pChosen = pTopRank;
    for (uint32 id = pTopRank->Id; id; id = sSpellMgr.GetPrevSpellInChain(id))
    {
        if (!pCaster->HasSpell(id))
            break;

        SpellEntry const* pRank = sSpellMgr.GetSpellEntry(id);
        if (!pRank)
            break;

        if (pAI->EstimateHealAmount(pTarget, pRank) < wanted)
            break;

        pChosen = pRank;
    }
    return pChosen;
}

// The best first target for Chain Heal: the injured member with the most injured members within a
// jump of it, the most hurt breaking ties. A jump goes to the nearest injured unit inside ten yards
// of the last one healed, so neighbours are counted around the candidate rather than the shaman.
Unit* CombatBotBaseAI::SelectChainHealTarget(uint32& injuredNeighbours) const
{
    injuredNeighbours = 0;

    Group* pGroup = me->GetGroup();
    SpellEntry const* pChainHeal = m_spells.shaman.pChainHeal;
    if (!pGroup || !pChainHeal)
        return nullptr;

    float const ceiling = GetManaAdjustedHealPercent(90.0f);

    std::vector<Player*> injured;
    for (GroupReference* itr = pGroup->GetFirstMember(); itr != nullptr; itr = itr->next())
    {
        Player* pMember = itr->getSource();
        if (!pMember || !pMember->IsAlive() || pMember->GetMapId() != me->GetMapId())
            continue;

        if (pMember->GetHealth() + GetIncomingHeals(pMember) >= pMember->GetMaxHealth())
            continue;

        // A jump heals half of the one before it, so a member is worth a jump when it is missing
        // a useful share of that.
        int32 const jump = EstimateHealAmount(pMember, pChainHeal) / 2;
        int32 const missing = int32(pMember->GetMaxHealth() - pMember->GetHealth()) - GetIncomingHeals(pMember);
        if (missing < int32(jump * CB_GROUP_HEAL_USEFUL_SHARE))
            continue;

        injured.push_back(pMember);
    }

    Unit* pBest = nullptr;
    float bestHealth = 100.0f;

    for (Player* pCandidate : injured)
    {
        if (!IsValidHealTarget(pCandidate, ceiling) || IsRationedOutOfHeals(pCandidate) ||
            IsHeldForTankThreat(pCandidate))
            continue;

        uint32 neighbours = 0;
        for (Player* pOther : injured)
        {
            if (pOther != pCandidate && pCandidate->IsWithinDist(pOther, CHAIN_SPELL_JUMP_RADIUS))
                ++neighbours;
        }

        float const health = pCandidate->GetHealthPercent() -
                             (GetEffectiveRole(pCandidate) == ROLE_TANK ? CB_HEAL_TANK_PRIORITY_BONUS : 0.0f);

        if (!pBest || neighbours > injuredNeighbours ||
           (neighbours == injuredNeighbours && health < bestHealth))
        {
            pBest = pCandidate;
            injuredNeighbours = neighbours;
            bestHealth = health;
        }
    }

    return pBest;
}

bool CombatBotBaseAI::TryGroupHeal()
{
    if (m_role != ROLE_HEALER || IsInDuel() || me->IsNonMeleeSpellCasted())
        return false;

    Group* pGroup = me->GetGroup();
    if (!pGroup)
        return false;

    uint32 const minTargets = IsRationingHealsForTank() ? CB_GROUP_HEAL_RATIONED_MIN_TARGETS
                                                        : CB_GROUP_HEAL_MIN_TARGETS;

    // Members of this bot's own party within reach of a heal centred on it, and how many of them
    // are missing a useful share of it. Prayer of Healing and Tranquility both reach the caster's
    // party and nobody else.
    auto surveyParty = [&](SpellEntry const* pSpell, float radius, float belowPercent,
                           uint32& useful, int32& deficit, Unit*& pAnchor)
    {
        useful = 0;
        deficit = 0;
        pAnchor = nullptr;

        for (GroupReference* itr = pGroup->GetFirstMember(); itr != nullptr; itr = itr->next())
        {
            Player* pMember = itr->getSource();
            if (!pMember || !pMember->IsAlive() || pMember->GetSubGroup() != me->GetSubGroup())
                continue;

            if (pMember != me && !me->IsWithinDist(pMember, radius))
                continue;

            int32 const missing = int32(pMember->GetMaxHealth() - pMember->GetHealth()) - GetIncomingHeals(pMember);
            if (missing <= 0)
                continue;

            bool counts = belowPercent > 0.0f
                        ? pMember->GetHealthPercent() < belowPercent
                        : missing >= int32(EstimateHealAmount(pMember, pSpell) * CB_GROUP_HEAL_USEFUL_SHARE);
            if (!counts)
                continue;

            ++useful;
            deficit += missing;
            if (!pAnchor || pMember->GetHealthPercent() < pAnchor->GetHealthPercent())
                pAnchor = pMember;
        }
    };

    auto spellRadius = [](SpellEntry const* pSpell)
    {
        if (pSpell->EffectRadiusIndex[0])
            if (SpellRadiusEntry const* pRadius = sSpellRadiusStore.LookupEntry(pSpell->EffectRadiusIndex[0]))
                return Spells::GetSpellRadius(pRadius);
        return 30.0f;
    };

    switch (me->GetClass())
    {
        case CLASS_PRIEST:
        {
            SpellEntry const* pPrayer = m_spells.priest.pPrayerOfHealing;
            if (!pPrayer || !CanTryToCastSpell(me, pPrayer))
                return false;

            uint32 useful = 0;
            int32 deficit = 0;
            Unit* pAnchor = nullptr;
            surveyParty(pPrayer, spellRadius(pPrayer), 0.0f, useful, deficit, pAnchor);
            if (useful < minTargets || !pAnchor)
                return false;

            SpellEntry const* pRank = SelectRankForHeal(this, me, pAnchor, pPrayer,
                                                        int32(deficit / int32(useful) * 0.9f));
            if (!CanTryToCastSpell(me, pRank))
                pRank = pPrayer;

            return DoCastSpell(me, pRank) == SPELL_CAST_OK;
        }
        case CLASS_SHAMAN:
        {
            SpellEntry const* pChainHeal = m_spells.shaman.pChainHeal;
            if (!pChainHeal)
                return false;

            uint32 neighbours = 0;
            Unit* pTarget = SelectChainHealTarget(neighbours);
            if (!pTarget || !neighbours)
                return false;

            // Somebody dying out of reach of the chain is worth more than the chain.
            if (Unit* pWorst = SelectHealTarget(0.0f, CB_HEAL_EMERGENCY_PERCENT))
                if (pWorst != pTarget && !pTarget->IsWithinDist(pWorst, CHAIN_SPELL_JUMP_RADIUS))
                    return false;

            int32 const missing = int32(pTarget->GetMaxHealth() - pTarget->GetHealth()) - GetIncomingHeals(pTarget);
            SpellEntry const* pRank = SelectRankForHeal(this, me, pTarget, pChainHeal, int32(missing * 0.9f));
            if (!CanTryToCastSpell(pTarget, pRank))
                pRank = pChainHeal;
            if (!CanTryToCastSpell(pTarget, pRank))
                return false;

            return DoCastSpell(pTarget, pRank) == SPELL_CAST_OK;
        }
        case CLASS_DRUID:
        {
            SpellEntry const* pTranquility = m_spells.druid.pTranquility;
            if (!pTranquility || me->GetShapeshiftForm() != FORM_NONE || !me->GetAttackers().empty() ||
                !CanTryToCastSpell(me, pTranquility))
                return false;

            uint32 dying = 0;
            int32 deficit = 0;
            Unit* pAnchor = nullptr;
            surveyParty(pTranquility, spellRadius(pTranquility), CB_TRANQUILITY_HEALTH_PERCENT, dying, deficit, pAnchor);
            if (dying < minTargets)
                return false;

            return DoCastSpell(me, pTranquility) == SPELL_CAST_OK;
        }
    }

    return false;
}

bool CombatBotBaseAI::HealInjuredTargetDirect(Unit* pTarget)
{
    // Far enough down that the question stops being which heal fits and becomes which heal lands.
    //
    // SelectMostEfficientHealingSpell matches heal size against health missing, which is the right
    // objective almost all of the time and exactly the wrong one under burst: the bigger the hole,
    // the bigger the spell it reaches for, and in this game the bigger spell is the slower one. A
    // priest taking three hundred and twenty seven a swing was logged answering with Greater Heal
    // at thirty four percent health -- a three second cast, against something killing it in two --
    // and died partway through it. Flash Heal was available the whole time.
    //
    // And by the size of what is hitting it, not only by percent. Baron Geddon hits a plate tank
    // for 1100 to 2900 a swing; Grav went from 98 to 50 percent on one swing, and five healers
    // answered at fifty percent -- above the emergency line -- with Greater Heal, all landing after
    // the next two swings had killed him. Two swings from dead is an emergency at any percent.
    // Each attacker's average swing net of the target's armor: the raw weapon figure is nearly
    // twice what lands on plate, and against it a tank at eighty five percent read as two swings
    // from dead.
    int32 swing = 0;
    for (Unit const* pAttacker : pTarget->GetAttackers())
        if (pAttacker->CanReachWithMeleeAutoAttack(pTarget))
            swing += int32(pAttacker->CalcArmorReducedDamage(pTarget, uint32(
                (pAttacker->GetFloatValue(UNIT_FIELD_MINDAMAGE) + pAttacker->GetFloatValue(UNIT_FIELD_MAXDAMAGE)) / 2)));
    bool const twoSwingsFromDead = swing > 0 && int32(pTarget->GetHealth()) <= 2 * swing;
    if (pTarget->GetHealthPercent() <= CB_HEAL_EMERGENCY_PERCENT || twoSwingsFromDead)
    {
        if (SpellEntry const* pFastHeal = SelectFastestHealingSpell(pTarget, m_spellListDirectHeal))
        {
            if (DoCastSpell(pTarget, pFastHeal) == SPELL_CAST_OK)
                return true;
        }
    }

    if (SpellEntry const* pHealSpell = SelectMostEfficientHealingSpell(pTarget, m_spellListDirectHeal))
        if (DoCastSpell(pTarget, pHealSpell) == SPELL_CAST_OK)
            return true;

    return false;
}

// The quickest heal in the list that is worth casting at all.
//
// Deliberately ignores overheal. Landing a heal larger than the hole is waste; not landing one is
// a dead healer and then a dead group, and that trade is not close. The floor keeps it from
// answering an emergency with a rank one trickle.
template <class T>
SpellEntry const* CombatBotBaseAI::SelectFastestHealingSpell(Unit const* pTarget,
                                                             std::set<SpellEntry const*, T>& spellList) const
{
    SpellEntry const* pFastest = nullptr;
    uint32 fastestCast = UINT32_MAX;

    int32 const missingHealth = std::max(int32(pTarget->GetMaxHealth() - pTarget->GetHealth()) - GetIncomingHeals(pTarget), 1);
    int32 const floor = missingHealth / 4;

    int32 fastestDiff = INT32_MAX;

    for (const auto pSpellEntry : spellList)
    {
        if (pTarget != me && IsSelfOnlyHeal(pSpellEntry))
            continue;

        if (!CanTryToCastSpell(pTarget, pSpellEntry))
            continue;

        int32 const amount = EstimateHealAmount(pTarget, pSpellEntry);
        if (amount < floor)
            continue;

        // Among equally quick heals -- every rank of Flash Heal is a second and a half -- the one
        // that fits the hole, so an emergency does not also buy the top rank's mana bill.
        uint32 const castTime = pSpellEntry->GetCastTime(me);
        int32 const diff = std::abs(amount - missingHealth);
        if (castTime < fastestCast || (castTime == fastestCast && diff < fastestDiff))
        {
            fastestCast = castTime;
            fastestDiff = diff;
            pFastest = pSpellEntry;
        }
    }

    return pFastest;
}

template <class T>
static float MaxRangeInSpellList(std::set<SpellEntry const*, T> const& spellList)
{
    float range = 0.0f;
    for (SpellEntry const* pSpellEntry : spellList)
    {
        if (SpellRangeEntry const* srange = sSpellRangeStore.LookupEntry(pSpellEntry->rangeIndex))
            range = std::max(range, srange->maxRange);
    }
    return range;
}

// How far this bot can actually heal, taken from the heals it knows rather than assumed. What
// this replaced was a flat thirty yards, which is short of the range of every heal trained in
// the game: Healing Wave reaches forty. The effect was not that a distant ally got a worse
// spell, it was that IsValidHealTarget rejected them outright, so SelectHealTarget returned
// nothing, no heal was attempted, and no failure was recorded anywhere to say why. A tank that
// had charged ahead was left to die well inside its healer's real range and inside its mana.
float CombatBotBaseAI::GetMaxHealSpellRange() const
{
    float const range = std::max(MaxRangeInSpellList(m_spellListDirectHeal),
                                 MaxRangeInSpellList(m_spellListPeriodicHeal));

    // Nothing trained yet still has to be judged by something, and the old number does for that.
    return range > 0.0f ? range : 30.0f;
}

// The health threshold this bot will actually heal to, after rationing against its own mana.
//
// Out of combat none of this applies: mana regenerates freely between pulls and topping the group
// off before the next one is exactly what the bar is for.
float CombatBotBaseAI::GetManaAdjustedHealPercent(float requestedPercent) const
{
    if (!me->IsInCombat() || me->GetPowerType() != POWER_MANA)
        return requestedPercent;

    float const manaPercent = me->GetPowerPercent(POWER_MANA);

    // The ceiling applies at any mana level: a full bar is not a reason to heal somebody who is
    // not hurt. The bands then tighten it further as the bar goes down.
    float cap = CB_HEAL_COMBAT_CEILING_PERCENT;

    if (manaPercent < CB_HEAL_MANA_CRITICAL_PERCENT)
        cap = std::min(cap, CB_HEAL_CRITICAL_CAP_PERCENT);
    else if (manaPercent < CB_HEAL_MANA_CONSERVE_PERCENT)
        cap = std::min(cap, CB_HEAL_CONSERVE_CAP_PERCENT);

    return std::min(requestedPercent, cap);
}

// Whether the last of the mana is being kept for the tank alone.
//
// Only true when there is a tank to keep it for. A healer in a group without one would otherwise
// stop healing entirely at thirty percent mana, which is worse than spending it badly.
bool CombatBotBaseAI::IsRationingHealsForTank() const
{
    if (!me->IsInCombat() || me->GetPowerType() != POWER_MANA)
        return false;

    if (me->GetPowerPercent(POWER_MANA) >= CB_HEAL_MANA_CRITICAL_PERCENT)
        return false;

    Group* pGroup = me->GetGroup();
    if (!pGroup)
        return false;

    for (GroupReference* itr = pGroup->GetFirstMember(); itr != nullptr; itr = itr->next())
    {
        Player* pMember = itr->getSource();
        if (!pMember || pMember == me || !pMember->IsAlive())
            continue;

        if (GetEffectiveRole(pMember) == ROLE_TANK)
            return true;
    }

    return false;
}

// Whether rationing keeps this member from a direct heal right now. The tank never is, and nor is
// anybody close enough to dying that letting them is the bigger cost.
bool CombatBotBaseAI::IsRationedOutOfHeals(Player const* pMember) const
{
    if (!IsRationingHealsForTank())
        return false;

    if (GetEffectiveRole(pMember) == ROLE_TANK)
        return false;

    return pMember->GetHealthPercent() >= CB_HEAL_RATION_DYING_PERCENT;
}

// The living tank on this healer's map whose threat the opening of a pull waits for.
Player* CombatBotBaseAI::GetHealerThreatTank(Player const* pExcept) const
{
    Group* pGroup = me->GetGroup();
    if (!pGroup)
        return nullptr;

    for (GroupReference* itr = pGroup->GetFirstMember(); itr != nullptr; itr = itr->next())
    {
        Player* pMember = itr->getSource();
        if (!pMember || pMember == me || pMember == pExcept || !pMember->IsAlive() ||
            pMember->GetMapId() != me->GetMapId())
            continue;

        if (GetEffectiveRole(pMember) == ROLE_TANK)
            return pMember;
    }

    return nullptr;
}

// Whether this creature is early in its fight and the tank does not yet lead this bot's threat
// on it by a heal's worth. See CB_HEAL_OPENING_WINDOW_SECONDS.
bool CombatBotBaseAI::TankLacksThreatLeadOn(Unit* pEnemy, Player* pTank) const
{
    if (!pEnemy || !pTank || !pEnemy->IsAlive() || !pEnemy->IsCreature())
        return false;

    if (static_cast<Creature*>(pEnemy)->GetCombatTime(false) >= CB_HEAL_OPENING_WINDOW_SECONDS)
        return false;

    ThreatManager& threat = pEnemy->GetThreatManager();
    return threat.getThreat(pTank) < threat.getThreat(me) + CB_HEAL_OPENING_THREAT_MARGIN;
}

// Whether a heal on this member would hand the opening of a pull to the healer. The tank is never
// held, and nor is anybody low enough that losing them costs more than the healer taking a hit.
bool CombatBotBaseAI::IsHeldForTankThreat(Player const* pMember) const
{
    if (m_role != ROLE_HEALER || IsInDuel() || pMember == me ||
        GetEffectiveRole(pMember) == ROLE_TANK)
        return false;

    if (pMember->GetHealthPercent() < CB_HEAL_OPENING_DANGER_PERCENT)
        return false;

    Player* pTank = GetHealerThreatTank(pMember);
    if (!pTank)
        return false;

    HostileReference* pReference = const_cast<Player*>(pMember)->GetHostileRefManager().getFirst();
    while (pReference)
    {
        if (TankLacksThreatLeadOn(pReference->getSourceUnit(), pTank))
            return true;

        pReference = pReference->next();
    }

    return false;
}

// Whether this bot is itself already committed to a heal on that unit.
//
// AreOthersOnSameTarget only ever looked at other group members, so nothing stopped a healer
// stacking its own casts. A heal resolves when the cast finishes, not when it starts, so the
// target's health still reads low on the next tick and the same target wins the comparison again.
// The priest capture has several such pairs two seconds apart against health that had not moved.
bool CombatBotBaseAI::IsAlreadyHealing(ObjectGuid guid) const
{
    for (uint32 i = CURRENT_FIRST_NON_MELEE_SPELL; i < CURRENT_MAX_SPELL; ++i)
    {
        Spell const* pSpell = me->GetCurrentSpell(CurrentSpellTypes(i));
        if (!pSpell || !pSpell->m_spellInfo)
            continue;

        if (!pSpell->m_spellInfo->IsHealSpell())
            continue;

        if (pSpell->m_targets.getUnitTargetGuid() == guid)
            return true;
    }

    return false;
}

bool CombatBotBaseAI::IsValidHealTarget(Unit const* pTarget, float healthPercent) const
{
    return (pTarget->GetHealthPercent() < healthPercent) &&
            me->IsValidHelpfulTarget(pTarget) &&
            me->IsWithinLOSInMap(pTarget) &&
            me->IsWithinDist(pTarget, GetMaxHealSpellRange());
}

Unit* CombatBotBaseAI::SelectHealTarget(float selfHealPercent, float groupHealPercent) const
{
    // A healer's own life is the group's healing, so this one is not rationed.
    if (me->GetHealthPercent() < selfHealPercent)
        return me;

    if (IsInDuel())
        return nullptr;

    float const healPercent = GetManaAdjustedHealPercent(groupHealPercent);

    Unit* pTarget = nullptr;

    // Ranked by health with a tank credited some, rather than by health alone. Kept separate from
    // the health figure so the pet fallback below still compares like with like.
    float bestScore = 100.0f;

    if (Group* pGroup = me->GetGroup())
    {
        for (GroupReference* itr = pGroup->GetFirstMember(); itr != nullptr; itr = itr->next())
        {
            Player* pMember = itr->getSource();
            if (!pMember)
                continue;

            // We already checked self.
            if (pMember == me)
                continue;

            bool const isTank = GetEffectiveRole(pMember) == ROLE_TANK;

            // Down to the last of the bar, and somebody is holding the mobs. Everything else can
            // wait for the tank to live long enough for the fight to end -- unless it is dying.
            if (IsRationedOutOfHeals(pMember) || IsHeldForTankThreat(pMember))
                continue;

            // Skip anyone whose missing health is already covered by heals in flight, this
            // bot's own included. Two things were wrong with what this replaced. It asked
            // whether anyone else was casting at all rather than how much was coming, so a
            // single Renew on a tank at ten percent counted as handled; and it was guarded on
            // `pTarget`, which meant the very first damaged member considered was exempt from
            // the check entirely, so with twelve healers iterating the same group in the same
            // order, all twelve picked the same member. Tanks were exempt on purpose, which is
            // right in a five man and is a dozen healers stacked on one warrior in a raid.
            if (pMember->GetHealth() + GetIncomingHeals(pMember) >= pMember->GetMaxHealth())
                continue;

            // The tank is worth starting on a little sooner, but never above what the caller
            // asked for: a rotation that only wants to heal below half means it.
            float const targetPercent = isTank
                                      ? std::min(groupHealPercent, healPercent + CB_HEAL_TANK_CEILING_BONUS)
                                      : healPercent;

            // Judged on where the member will be once the heals already on their way land, not
            // where it is now. On raw health every healer in a raid picks the same lowest bar in
            // the same tick and the second through fifth heal on it are overheal; and a member at
            // forty percent with a Greater Heal landing on it read as an emergency to the whole
            // raid, which kept every priest off Prayer of Healing for the entire Majordomo fight.
            float const effectivePercent = 100.0f *
                float(pMember->GetHealth() + GetIncomingHeals(pMember)) / float(pMember->GetMaxHealth());

            if (effectivePercent < targetPercent && IsValidHealTarget(pMember, 101.0f))
            {
                float const score = effectivePercent - (isTank ? CB_HEAL_TANK_PRIORITY_BONUS : 0.0f);
                if (score < bestScore)
                {
                    bestScore = score;
                    pTarget = pMember;
                }
            }
        }

        // Pets, only once no player needs the cast and only out of combat. Four of the priest's
        // nineteen casts in the capture went into a crocolisk while its owner's group was losing
        // people, and a pet is the one member of a group that can be resummoned for free.
        if (!pTarget && !me->IsInCombat())
        {
            for (GroupReference* itr = pGroup->GetFirstMember(); itr != nullptr; itr = itr->next())
            {
                Player* pMember = itr->getSource();
                if (!pMember || pMember == me)
                    continue;

                Pet* pPet = pMember->GetPet();
                if (!pPet || IsAlreadyHealing(pPet->GetObjectGuid()))
                    continue;

                if (IsValidHealTarget(pPet, healPercent) &&
                    pPet->GetHealthPercent() < bestScore)
                {
                    bestScore = pPet->GetHealthPercent();
                    pTarget = pPet;
                }
            }
        }
    }

    // The escort, which is in the room and not in the group, so nothing above can see it.
    //
    // Ranked alongside the group rather than ahead of it, because a healer that drops a dying tank
    // to top up an escort at eighty percent loses the fight and then the escort with it. The bonus
    // decides the ties; a player genuinely further down still wins.
    //
    // Rationing does not exclude it. IsRationingHealsForTank exists to stop the last of a healer's
    // mana going anywhere but the one unit holding the fight together, and on an escort event that
    // unit is the escort.
    if (Unit* pEscort = GetGuardedEscort())
    {
        float const escortPercent = std::min(groupHealPercent, healPercent + CB_HEAL_ESCORT_CEILING_BONUS);

        if (pEscort->IsAlive() &&
            pEscort->GetHealth() + GetIncomingHeals(pEscort) < pEscort->GetMaxHealth() &&
            IsValidHealTarget(pEscort, escortPercent))
        {
            float const score = pEscort->GetHealthPercent() - CB_HEAL_ESCORT_PRIORITY_BONUS;
            if (score < bestScore)
            {
                bestScore = score;
                pTarget = pEscort;
            }
        }
    }

    return pTarget;
}

Unit* CombatBotBaseAI::SelectPeriodicHealTarget(float selfHealPercent, float groupHealPercent) const
{
    if (me->GetHealthPercent() < selfHealPercent &&
       !me->HasAuraType(SPELL_AURA_PERIODIC_HEAL))
        return me;

    if (IsInDuel())
        return nullptr;

    float const healPercent = GetManaAdjustedHealPercent(groupHealPercent);
    bool const tankOnly = IsRationingHealsForTank();

    if (Group* pGroup = me->GetGroup())
    {
        for (GroupReference* itr = pGroup->GetFirstMember(); itr != nullptr; itr = itr->next())
        {
            if (Player* pMember = itr->getSource())
            {
                // We already checked self.
                if (pMember == me)
                    continue;

                if (tankOnly && GetEffectiveRole(pMember) != ROLE_TANK)
                    continue;

                if (IsHeldForTankThreat(pMember))
                    continue;

                // Check if we should heal party member.
                if (IsValidHealTarget(pMember, healPercent) &&
                   !pMember->HasAuraType(SPELL_AURA_PERIODIC_HEAL))
                    return pMember;
            }
        }
    }

    // A heal over time is worth more on an escort than on anybody else in the room: it is standing
    // still, it is taking steady damage from adds rather than spikes, and every tick of it lands
    // while the healer is doing something about the adds themselves.
    if (Unit* pEscort = GetGuardedEscort())
    {
        if (pEscort->IsAlive() &&
            IsValidHealTarget(pEscort, std::min(groupHealPercent, healPercent + CB_HEAL_ESCORT_CEILING_BONUS)) &&
           !pEscort->HasAuraType(SPELL_AURA_PERIODIC_HEAL))
            return pEscort;
    }

    return nullptr;
}

// Begin a heal on somebody who does not need one yet, betting that they will by the time it lands.
//
// Aimed at whoever is being hit, which at these levels is nearly always the tank. The spell picked
// is the one that fits the damage expected rather than the damage already taken, so the heal is
// sized for where the target is heading.
bool CombatBotBaseAI::BeginSpeculativeHeal()
{
    if (m_role != ROLE_HEALER || !me->IsInCombat() || IsInDuel())
        return false;

    if (me->IsNonMeleeSpellCasted() || me->GetPowerType() != POWER_MANA)
        return false;

    if (me->GetPowerPercent(POWER_MANA) < CB_HEAL_PRECAST_MIN_MANA_PERCENT)
        return false;

    Group* pGroup = me->GetGroup();
    if (!pGroup)
        return false;

    // The best guess at who the next hit lands on: whoever is being hit now, tank first, and
    // among equals whoever is furthest from full.
    Unit* pTarget = nullptr;
    int32 bestIncoming = 0;
    float bestHealth = 100.0f;

    for (GroupReference* itr = pGroup->GetFirstMember(); itr != nullptr; itr = itr->next())
    {
        Player* pMember = itr->getSource();
        if (!pMember || !pMember->IsAlive())
            continue;

        if (pMember->GetHealthPercent() > CB_HEAL_PRECAST_TRIGGER_PERCENT)
            continue;

        if (!IsValidHealTarget(pMember, 100.0f) || IsHeldForTankThreat(pMember))
            continue;

        int32 const incoming = GetIncomingdamage(pMember);
        if (incoming <= 0)
            continue;

        bool const isTank = GetEffectiveRole(pMember) == ROLE_TANK;
        int32 const weighted = isTank ? incoming * 2 : incoming;

        if (weighted > bestIncoming ||
           (weighted == bestIncoming && pMember->GetHealthPercent() < bestHealth))
        {
            bestIncoming = weighted;
            bestHealth = pMember->GetHealthPercent();
            pTarget = pMember;
        }
    }

    if (!pTarget)
        return false;

    // Size the heal for the health that will be missing when it lands, not for what is missing
    // now, which is the difference between this and simply healing early.
    int32 const expectedMissing = int32(pTarget->GetMaxHealth() - pTarget->GetHealth()) +
                                  GetIncomingdamage(pTarget);

    SpellEntry const* pHealSpell = SelectMostEfficientHealingSpell(pTarget, expectedMissing, m_spellListDirectHeal);
    if (!pHealSpell)
        return false;

    // An instant heal has nothing to gain here: there is no cast for the damage to arrive during,
    // and casting one now simply wastes it on a target that is nearly full.
    if (pHealSpell->GetCastTime(me) <= CB_HEAL_PRECAST_COMMIT_WINDOW_MS)
        return false;

    if (!CanTryToCastSpell(pTarget, pHealSpell))
        return false;

    if (DoCastSpell(pTarget, pHealSpell) != SPELL_CAST_OK)
        return false;

    m_speculativeHealTarget = pTarget->GetObjectGuid();
    return true;
}

// Keep or throw away a speculative heal, decided as late as possible.
//
// Returns true only when the cast was cancelled, which frees the tick to do something else. While
// the cast is still running with time left on it this reports false and leaves it alone: the point
// of the technique is that the cast is already most of the way through when the damage arrives.
bool CombatBotBaseAI::ReconsiderHealInFlight()
{
    if (m_speculativeHealTarget.IsEmpty())
        return false;

    Spell* pSpell = me->GetCurrentSpell(CURRENT_GENERIC_SPELL);
    if (!pSpell || !pSpell->m_spellInfo || !pSpell->m_spellInfo->IsHealSpell())
    {
        // The cast ended on its own, one way or another.
        m_speculativeHealTarget.Clear();
        return false;
    }

    // Not yet. Deciding early would defeat the purpose and would decide on stale health.
    if (pSpell->GetCastedTime() > CB_HEAL_PRECAST_COMMIT_WINDOW_MS)
        return false;

    Unit* pTarget = me->GetMap()->GetUnit(m_speculativeHealTarget);

    bool const stillWanted = pTarget && pTarget->IsAlive() &&
                             pTarget->GetHealthPercent() < GetManaAdjustedHealPercent(100.0f);

    m_speculativeHealTarget.Clear();

    if (stillWanted)
        return false;

    // The damage never came. Cancelling costs nothing: the mana is not taken until the cast
    // completes, so this heal was free to hold and is free to drop.
    me->InterruptSpell(CURRENT_GENERIC_SPELL, false);
    return true;
}

bool CombatBotBaseAI::FindAndPreHealTarget()
{
    // Predicting the next hit is a luxury paid for out of the same bar as answering the last one.
    // Once the bar is down to the conserve band this bot heals damage that has actually landed.
    if (me->IsInCombat() && me->GetPowerType() == POWER_MANA &&
        me->GetPowerPercent(POWER_MANA) < CB_HEAL_MANA_CONSERVE_PERCENT)
        return false;

    Unit* pTarget = me;
    int32 maxIncomingDamage = GetIncomingdamage(me);

    if (!IsInDuel())
    {
        if (Group* pGroup = me->GetGroup())
        {
            for (GroupReference* itr = pGroup->GetFirstMember(); itr != nullptr; itr = itr->next())
            {
                if (Unit* pMember = itr->getSource())
                {
                    // We already checked self.
                    if (pMember == me)
                        continue;

                    // Avoid all healers picking same target.
                    if (pTarget && !IsTankClass(pMember->GetClass()) && AreOthersOnSameTarget(pMember->GetObjectGuid(), false, true))
                        continue;

                    int32 incomingDamage = GetIncomingdamage(pMember);
                    if (!incomingDamage)
                        continue;

                    // Check if we should heal party member.
                    if (incomingDamage > maxIncomingDamage &&
                        IsValidHealTarget(pMember))
                    {
                        maxIncomingDamage = incomingDamage;
                        pTarget = pMember;
                    }
                }
            }
        }
    }

    if (!maxIncomingDamage)
        return false;

    // Add currently missing health too.
    maxIncomingDamage += int32(pTarget->GetMaxHealth() - pTarget->GetHealth());
    if (maxIncomingDamage < int32(pTarget->GetMaxHealth() / 2))
        return false;

    if (SpellEntry const* pHealSpell = SelectMostEfficientHealingSpell(pTarget, maxIncomingDamage, m_spellListDirectHeal))
    {
        if (pHealSpell->GetCastTime(me) > 1000 && CanTryToCastSpell(pTarget, pHealSpell))
        {
            if (DoCastSpell(pTarget, pHealSpell) == SPELL_CAST_OK)
                return true;
        }
    }

    return pTarget;
}

// How far to look for something else to hit before deciding a controlled mob is the whole fight.
// Generous, because the filter underneath it is "already in combat" rather than "nearby", and a
// pack can be spread across a boss room; an unpulled pack at any distance is excluded by that
// filter rather than by this radius.
static constexpr float CB_LAST_ENEMY_SEARCH_RADIUS = 60.0f;

// Everything about a target that has nothing to do with crowd control.
bool CombatBotBaseAI::IsAttackableHostileTarget(Unit const* pTarget) const
{
    return me->IsValidAttackTarget(pTarget) &&
           pTarget->IsVisibleForOrDetect(me, me, false) &&
           !pTarget->IsTotalImmune() &&
           pTarget->GetTransport() == me->GetTransport() &&
           // A Reanimated Corpse in Scholomance drops to one health point, lies flagged dead and
           // cannot be damaged below that for ten seconds before healing to full. Every swing in
           // that window is wasted, and the creature is back on its feet as a target afterwards.
           !(pTarget->IsCreature() && pTarget->IsFeigningDeath()) &&
           !IsFreeablyDominatedPlayer(pTarget);
}

// A player a creature has charmed, in a way the group can undo without hurting them.
//
// For the length of a charm the member is an enemy: a valid attack target, and an attacker on
// every list the defend rules walk, so whatever a dominated tank swings at, the group turns on the
// tank. Removable is the condition rather than charmed. A magic charm comes off to Dispel Magic or
// Purge and a charm by mechanic to Tremor Totem, so the group leaves the member to those. Baroness
// Anastari's Possess (17244) is neither, and her script ends it only once the possessed player is
// below a quarter health, so there hitting them is the answer and they stay a target.
bool CombatBotBaseAI::IsFreeablyDominatedPlayer(Unit const* pUnit)
{
    if (!pUnit || !pUnit->IsPlayer() || !pUnit->GetCharmerGuid().IsCreature())
        return false;

    for (AuraType auraType : { SPELL_AURA_MOD_CHARM, SPELL_AURA_MOD_POSSESS })
    {
        for (Aura const* pAura : pUnit->GetAurasByType(auraType))
        {
            SpellEntry const* pProto = pAura->GetSpellProto();
            // ZG Jin'do: begin
            // Brain Wash (24261) is neither dispellable nor a charm by mechanic, but it ends with
            // the totem that channels it, so the member is still not the thing to kill.
            if (pProto && pProto->Id == 24261)
                return true;
            // ZG Jin'do: end
            if (pProto && (pProto->Dispel == DISPEL_MAGIC || pProto->Mechanic == MECHANIC_CHARM ||
                           pProto->EffectMechanic[pAura->GetEffIndex()] == MECHANIC_CHARM))
                return true;
        }
    }

    return false;
}

// Whether crowd control on this mob is still worth respecting.
//
// Hitting a sheep while there is anything else to attack throws away a cast a player just spent,
// which is why controlled mobs were excluded from targeting outright. But that rule has no end
// condition, and the end condition is the whole point: once the sheep is the only thing left
// alive, the control has already bought the group whatever it was going to buy, and refusing to
// touch it leaves five bots standing in the room waiting out the timer with nothing else to do.
//
// So the rule is not "never attack crowd control", it is "never attack crowd control while there
// is an alternative".
bool CombatBotBaseAI::IsProtectedByCrowdControl(Unit const* pTarget) const
{
    if (IsWaitedOut(pTarget))
        return true;

    if (!pTarget->HasBreakableByDamageCrowdControlAura() && !IsHeldByTactics(pTarget))
        return false;

    if (IsControlMeantToBreak(pTarget))
        return false;

    std::list<Unit*> enemies;
    me->GetEnemyListInRadiusAround(me, CB_LAST_ENEMY_SEARCH_RADIUS, enemies);

    for (Unit const* pEnemy : enemies)
    {
        if (!pEnemy || pEnemy == pTarget || !pEnemy->IsAlive())
            continue;

        // Only what is already fighting. The search returns every unfriendly unit in range, and
        // counting an unpulled pack down the corridor as "something else to hit" would keep the
        // sheep protected until it woke up on its own, which is the behaviour being fixed.
        if (!pEnemy->IsInCombat())
            continue;

        // Another held mob is not an alternative either. Two sheep left standing would otherwise
        // each be spared on account of the other, and the group would wait out both.
        if (pEnemy->HasBreakableByDamageCrowdControlAura() || IsHeldByTactics(pEnemy) || IsWaitedOut(pEnemy))
            continue;

        if (IsAttackableHostileTarget(pEnemy))
            return true;
    }

    return false;
}

bool CombatBotBaseAI::IsValidHostileTarget(Unit const* pTarget) const
{
    return IsAttackableHostileTarget(pTarget) &&
          !IsProtectedByCrowdControl(pTarget);
}

bool CombatBotBaseAI::IsValidDispelTarget(Unit const* pTarget, SpellEntry const* pSpellEntry) const
{
    uint32 dispelMask = 0;
    bool bFoundOneDispell = false;
    // Compute Dispel Mask
    for (uint8 i = 0; i < MAX_EFFECT_INDEX; ++i)
    {
        if (pSpellEntry->Effect[i] != SPELL_EFFECT_DISPEL)
            continue;

        // Create dispel mask by dispel type
        uint32 dispel_type = pSpellEntry->EffectMiscValue[i];
        dispelMask |= Spells::GetDispellMask(DispelType(dispel_type));
    }
    bool friendly_dispel = pTarget && pTarget->IsFriendlyTo(me);

    if (pTarget &&
        // Check immune for offensive dispel
        (!pTarget->IsImmuneToSchoolMask(pSpellEntry->GetSpellSchoolMask()) ||
            friendly_dispel))
    {
        if (!friendly_dispel && !me->IsValidAttackTarget(pTarget))
            return false;

        auto const& auras = pTarget->GetSpellAuraHolderMap();
        for (const auto& aura : auras)
        {
            SpellAuraHolder* holder = aura.second;
            if ((1 << holder->GetSpellProto()->Dispel) & dispelMask)
            {
                if (holder->GetSpellProto()->Dispel == DISPEL_MAGIC ||
                    holder->GetSpellProto()->Dispel == DISPEL_DISEASE ||
                    holder->GetSpellProto()->Dispel == DISPEL_POISON)
                {
                    bool positive = holder->IsPositive();
                    // do not remove positive auras if friendly target
                    // do not remove negative auras if non-friendly target
                    // when removing charm auras ignore hostile reaction from the charm
                    if (!friendly_dispel && !positive && holder->GetSpellProto()->IsCharmSpell())
                        if (CharmInfo *charm = pTarget->GetCharmInfo())
                            if (FactionTemplateEntry const* ft = charm->GetOriginalFactionTemplate())
                                if (FactionTemplateEntry const* ft2 = me->GetFactionTemplateEntry())
                                    if (charm->GetOriginalFactionTemplate()->IsFriendlyTo(*ft2))
                                        bFoundOneDispell = true;
                    if (positive == friendly_dispel)
                        continue;
                }
                bFoundOneDispell = true;
                break;
            }
        }
    }

    if (!bFoundOneDispell)
        return false;

    return true;
}

uint8 CombatBotBaseAI::GetAttackersInRangeCount(float range) const
{
    uint8 count = 0;
    for (const auto& pTarget : me->GetAttackers())
    {
        if (me->GetCombatDistance(pTarget) <= range)
            count++;
    }

    return count;
}

Unit* CombatBotBaseAI::SelectAttackerDifferentFrom(Unit const* pExcept) const
{
    for (const auto& pTarget : me->GetAttackers())
    {
        if (pTarget != pExcept)
            return pTarget;
    }

    return nullptr;
}

// Sum of the positive auras on the spell. Rank text and the powerful-chain order both lie
// often enough that the bonus is the last word. Gift of the Wild is "Rank 2" and is the
// same buff as Mark of the Wild rank 7. Group 1060 lists 16876 before Arcane Intellect
// rank 5 (10157) with the same intellect, then Arcane Brilliance (23028).
static int32 GetPrimaryAuraBonusValue(SpellEntry const* pSpell)
{
    if (!pSpell)
        return 0;

    int32 total = 0;
    for (uint8 i = 0; i < MAX_EFFECT_INDEX; ++i)
    {
        if (pSpell->Effect[i] != SPELL_EFFECT_APPLY_AURA)
            continue;

        int32 const value = pSpell->CalculateSimpleValue(SpellEffectIndex(i));
        if (value > 0)
            total += value;
    }

    return total;
}

bool CombatBotBaseAI::IsValidBuffTarget(Unit const* pTarget, SpellEntry const* pSpellEntry) const
{
    if (!pTarget || !pSpellEntry)
        return false;

    std::vector<uint32> morePowerfulSpells;
    std::vector<uint32> lessPowerfulSpells;
    sSpellMgr.ListMorePowerfulSpells(pSpellEntry->Id, morePowerfulSpells);
    sSpellMgr.ListLessPowerfulSpells(pSpellEntry->Id, lessPowerfulSpells);
    int32 const castBonus = GetPrimaryAuraBonusValue(pSpellEntry);

    auto inList = [](std::vector<uint32> const& spells, uint32 spellId)
    {
        for (uint32 id : spells)
            if (id == spellId)
                return true;
        return false;
    };

    for (const auto& i : pTarget->GetSpellAuraHolderMap())
    {
        if (i.first == pSpellEntry->Id)
            return false;

        // A higher rank of this spell's own chain already covers the cast. A lower
        // rank does not: rank 1 Arcane Intellect used to satisfy IsRankSpellDueToSpell
        // and the upgrade to rank 5 never went out. Brilliance is not in that chain,
        // so this test does not see it. IsHighRankOfSpell walks the chain; rank text
        // does not.
        if (sSpellMgr.IsHighRankOfSpell(i.first, pSpellEntry->Id))
            return false;

        if (sSpellMgr.IsHighRankOfSpell(pSpellEntry->Id, i.first))
            continue;

        SpellEntry const* pAura = sSpellMgr.GetSpellEntry(i.first);
        int32 const auraBonus = GetPrimaryAuraBonusValue(pAura);

        // Same powerful chain, other spell. An equal or larger bonus blocks, whether
        // the aura is later (Brilliance over rank 5) or earlier (rank 5 over Brilliance).
        // A smaller bonus does not. 16876 is earlier than 10157 and matches its
        // intellect, so it blocks; a lower Arcane Intellect rank does not.
        if ((inList(morePowerfulSpells, i.first) || inList(lessPowerfulSpells, i.first)) &&
            auraBonus >= castBonus)
            return false;

        // Same icon and family, and not ordered by the chain walk above. Gift of the
        // Wild is "Rank 2"; Mark of the Wild rank 2 is a much smaller buff. Comparing
        // those rank numbers treated Mark rank 2 as Gift already done.
        if (sSpellMgr.IsRankSpellDueToSpell(pSpellEntry, i.first) && auraBonus >= castBonus)
            return false;
    }

    return true;
}

// Whether somebody else is already putting this buff where it is about to be put.
//
// A raid buff is cast on one member and lands on that member's whole subgroup, so two casters
// picking the same subgroup is not merely one wasted cast: at Prayer of Fortitude's thirty four
// hundred mana it is most of a priest's bar. Five priests scanning the same group in the same
// order in the same second all chose the same first unbuffed member, and did so again on the
// next cooldown, and again: sixty of these went out in one forty-six second trash pull with
// every healer in the raid finishing under twenty percent mana.
//
// Asked about the subgroup rather than the exact target, because that is the unit of effect.
// Matched on the first spell in the chain so a priest holding rank two does not read a rank one
// cast as somebody else's business.
bool CombatBotBaseAI::IsBuffAlreadyIncoming(Player const* pTarget,
                                            SpellEntry const* pSpellEntry) const
{
    Group* pGroup = me->GetGroup();
    if (!pGroup || !pTarget || !pSpellEntry)
        return false;

    uint32 const chain = sSpellMgr.GetFirstSpellInChain(pSpellEntry->Id);
    uint8 const subGroup = pTarget->GetSubGroup();

    for (GroupReference* itr = pGroup->GetFirstMember(); itr != nullptr; itr = itr->next())
    {
        Player* pMember = itr->getSource();
        if (!pMember || pMember == me)
            continue;

        for (uint32 i = CURRENT_FIRST_NON_MELEE_SPELL; i < CURRENT_MAX_SPELL; ++i)
        {
            Spell const* pSpell = pMember->GetCurrentSpell(CurrentSpellTypes(i));
            if (!pSpell || !pSpell->m_spellInfo)
                continue;

            if (sSpellMgr.GetFirstSpellInChain(pSpell->m_spellInfo->Id) != chain)
                continue;

            // A self-cast buff carries no explicit unit target.
            ObjectGuid const castAt = pSpell->m_targets.getUnitTargetGuid();
            Player const* pCastTarget = castAt ? sObjectAccessor.FindPlayer(castAt) : pMember;
            if (pCastTarget && pCastTarget->GetSubGroup() == subGroup)
                return true;
        }
    }

    return false;
}

// Which subgroup a buffer should reach for first, so that several of them spread out instead of
// queueing behind each other. Seeded off the caster's own guid because that is the only thing in
// reach that every bot can compute for itself and no two agree on, and the alternative -- all of
// them starting at subgroup one -- is what produced the pile-up above.
uint8 CombatBotBaseAI::GetBuffSubGroupOrder(uint8 subGroup) const
{
    uint8 const offset = uint8(me->GetGUIDLow() % MAX_RAID_SUBGROUPS);
    return uint8((subGroup + MAX_RAID_SUBGROUPS - offset) % MAX_RAID_SUBGROUPS);
}

Player* CombatBotBaseAI::SelectBuffTarget(SpellEntry const* pSpellEntry) const
{
    Group* pGroup = me->GetGroup();
    if (!pGroup)
        return nullptr;

    // Not while this bot has something to kill.
    //
    // Every class buffs out of the same shape: pick a target, cast, set m_isBuffing, ClearTarget,
    // return -- and the return is above the damage rotation, so a bot with buffs still to hand out
    // spends the fight handing them out. It clears its own target each time, so it never engages,
    // never enters combat, and until the tick line was moved out of UpdateInCombatAI it wrote
    // nothing at all while doing it.
    //
    // Two mages in the same group, same pull, made it plain: one had finished buffing before the
    // pull and cast Fireball, Fireball, Fire Blast; the other was three members into Arcane
    // Intellect when the tank charged, and cast one more buff and no damage for the whole fight.
    // The group's buffs are worth a few seconds before a pull and nothing whatsoever during one.
    //
    // Asked of this bot's own victim rather than the group's combat state, because a bot that has
    // not been given a target yet is exactly the one that should still be topping the buffs up.
    if (Unit const* pVictim = me->GetVictim())
    {
        if (pVictim->IsAlive() && IsValidHostileTarget(pVictim))
            return nullptr;
    }

    // Ranked rather than taken first-past-the-post. First-past-the-post is the same answer for
    // every buffer in the raid, which is how five priests came to cast the same three thousand
    // four hundred mana buff at the same member in the same second.
    Player* pBest = nullptr;
    uint8 bestOrder = 0;

    for (GroupReference* itr = pGroup->GetFirstMember(); itr != nullptr; itr = itr->next())
    {
        Player* pMember = itr->getSource();
        if (!pMember)
            continue;

        if (!me->IsValidHelpfulTarget(pMember) ||
            pMember->IsGameMaster() ||
            !IsValidBuffTarget(pMember, pSpellEntry) ||
            !me->IsWithinLOSInMap(pMember) ||
            !me->IsWithinDist(pMember, 30.0f))
            continue;

        if (IsBuffAlreadyIncoming(pMember, pSpellEntry))
            continue;

        // Own party first, then the guid spread so several buffers do not queue on subgroup 1.
        uint8 const order = (pMember->GetSubGroup() == me->GetSubGroup())
            ? 0
            : uint8(GetBuffSubGroupOrder(pMember->GetSubGroup()) + 1);
        if (!pBest || order < bestOrder)
        {
            pBest = pMember;
            bestOrder = order;
        }
    }

    return pBest;
}

Player* CombatBotBaseAI::SelectBuffTarget(SpellEntry const* pSingleSpellEntry, SpellEntry const* pGroupSpellEntry, SpellEntry const*& pSelectedSpellEntry) const
{
    pSelectedSpellEntry = nullptr;

    if (!pSingleSpellEntry && !pGroupSpellEntry)
        return nullptr;

    if (!pSingleSpellEntry)
    {
        pSelectedSpellEntry = pGroupSpellEntry;
        return SelectBuffTarget(pGroupSpellEntry);
    }

    if (!pGroupSpellEntry)
    {
        pSelectedSpellEntry = pSingleSpellEntry;
        return SelectBuffTarget(pSingleSpellEntry);
    }

    // Counted per subgroup rather than across the raid, because a subgroup is what the group
    // version of one of these spells actually covers: it lands on the target and the target's
    // party, not on everyone. Across a raid the old count answered "more than one member is
    // missing this" with thirty, and then cast the group version at whichever member the group
    // happened to list first -- correct for the five it reached, and re-bought on every cooldown
    // for the other thirty five, who were never in range of it and never would be.
    Player* pBest = nullptr;
    SpellEntry const* pBestSpell = nullptr;
    uint8 bestOrder = 0;

    Group* pGroup = me->GetGroup();
    if (pGroup)
    {
        struct SubGroupNeed
        {
            Player* groupTarget = nullptr;
            Player* singleTarget = nullptr;
            uint8 needsGroup = 0;
        };

        std::map<uint8, SubGroupNeed> perSubGroup;

        for (GroupReference* itr = pGroup->GetFirstMember(); itr != nullptr; itr = itr->next())
        {
            Player* pMember = itr->getSource();
            if (!pMember)
                continue;

            if (!me->IsValidHelpfulTarget(pMember) || pMember->IsGameMaster())
                continue;

            // Either spell being short is enough. Requiring both dropped anyone who still
            // needed the single-target rank when the party spell did not agree, and that
            // person was then never buffed at all.
            bool const needsSingle = IsValidBuffTarget(pMember, pSingleSpellEntry);
            bool const needsGroup = IsValidBuffTarget(pMember, pGroupSpellEntry);
            if (!needsSingle && !needsGroup)
                continue;

            bool const inRange = me->IsWithinLOSInMap(pMember) && me->IsWithinDist(pMember, 30.0f);
            auto& entry = perSubGroup[pMember->GetSubGroup()];
            if (needsGroup)
                ++entry.needsGroup;

            // The party spell covers members who are not in range, so they still count.
            // The cast itself needs one person close enough to receive it.
            if (!inRange)
                continue;

            if (needsGroup && !entry.groupTarget)
                entry.groupTarget = pMember;
            if (needsSingle && !entry.singleTarget)
                entry.singleTarget = pMember;
        }

        for (auto const& itr : perSubGroup)
        {
            Player* pCandidate = nullptr;
            SpellEntry const* pSpell = nullptr;
            if (itr.second.needsGroup > 1 && itr.second.groupTarget)
            {
                pCandidate = itr.second.groupTarget;
                pSpell = pGroupSpellEntry;
            }
            else if (itr.second.singleTarget)
            {
                pCandidate = itr.second.singleTarget;
                pSpell = pSingleSpellEntry;
            }
            else if (itr.second.groupTarget)
            {
                pCandidate = itr.second.groupTarget;
                pSpell = pGroupSpellEntry;
            }

            if (!pCandidate || !pSpell)
                continue;

            if (IsBuffAlreadyIncoming(pCandidate, pSpell))
                continue;

            // Own party first. Brilliance, the prayers and Gift of the Wild only hit the
            // target's subgroup.
            uint8 const order = (itr.first == me->GetSubGroup())
                ? 0
                : uint8(GetBuffSubGroupOrder(itr.first) + 1);
            if (!pBest || order < bestOrder)
            {
                pBest = pCandidate;
                pBestSpell = pSpell;
                bestOrder = order;
            }
        }
    }

    pSelectedSpellEntry = pBestSpell;
    return pBest;
}

bool CombatBotBaseAI::TryCastPartyBuff(SpellEntry const* pSingle, SpellEntry const* pGroup)
{
    SpellEntry const* pBuff = nullptr;
    Player* pTarget = SelectBuffTarget(pSingle, pGroup, pBuff);
    if (!pTarget || !pBuff)
        return false;

    if (CanTryToCastSpell(pTarget, pBuff) &&
        DoCastSpell(pTarget, pBuff) == SPELL_CAST_OK)
        return true;

    // The party spell is the one that runs out of reagent. The same person still gets
    // the top single-target rank rather than being left on the weak one.
    SpellEntry const* pOther = nullptr;
    if (pBuff == pGroup)
        pOther = pSingle;
    else if (pBuff == pSingle)
        pOther = pGroup;

    return pOther && pOther != pBuff &&
           IsValidBuffTarget(pTarget, pOther) &&
           CanTryToCastSpell(pTarget, pOther) &&
           DoCastSpell(pTarget, pOther) == SPELL_CAST_OK;
}

// Whether a debuff this bot could remove is worth the cast and the mana behind it.
//
// IsValidDispelTarget answers a different question - whether anything removable is present at all -
// and answering only that question is what made Dispel Magic a priest's second most cast spell in
// Scarlet Monastery, at a median target health of ninety one percent, while the same healer spent a
// fifth of its ticks below thirty percent mana.
//
// Two kinds of debuff earn a cast: the ones that stop an ally doing its job, and the ones doing
// damage. A movement slow, a stat reduction or an armour debuff is neither. Those are cheaper to
// heal through than to chase, and chasing them against a caster that simply reapplies them is a
// mana race the healer loses every time.
bool CombatBotBaseAI::IsWorthDispelling(Unit const* pTarget, SpellEntry const* pSpellEntry) const
{
    uint32 dispelMask = 0;
    for (uint8 i = 0; i < MAX_EFFECT_INDEX; ++i)
    {
        if (pSpellEntry->Effect[i] == SPELL_EFFECT_DISPEL)
            dispelMask |= Spells::GetDispellMask(DispelType(pSpellEntry->EffectMiscValue[i]));
    }

    // ZG Jin'do: begin
    // Not from someone carrying a debuff they need, whatever else is on them: a dispel does not
    // choose. On 2026-12-28 a druid removing a Withered Mistress's Curse of Blood took Delusions of
    // Jin'do with it twice, and only its carrier can kill his shades.
    for (auto const& aura : pTarget->GetSpellAuraHolderMap())
        if (SpellEntry const* pKept = aura.second ? aura.second->GetSpellProto() : nullptr)
            if (IsKeptDebuff(pKept->Id) && ((1 << pKept->Dispel) & dispelMask))
                return false;
    // ZG Jin'do: end

    for (auto const& aura : pTarget->GetSpellAuraHolderMap())
    {
        SpellAuraHolder const* pHolder = aura.second;
        if (!pHolder || pHolder->IsPositive())
            continue;

        SpellEntry const* pProto = pHolder->GetSpellProto();
        if (!pProto || !((1 << pProto->Dispel) & dispelMask))
            continue;

        // Something already most of the way through its duration will be gone before the cast
        // finishes paying for itself. Permanent auras report a negative duration and are always
        // worth considering, since nothing is going to remove them on its own.
        int32 const left = pHolder->GetAuraDuration();
        if (left >= 0 && left < CB_DISPEL_MIN_REMAINING_MS)
            continue;

        // A mana burn on a body with no mana does nothing (Geddon's Ignite Mana lands on every
        // warrior and rogue in forty five yards). A dispel spent there is one not spent on a healer
        // being drained four hundred every three seconds.
        if (pTarget->GetPowerType() != POWER_MANA)
        {
            bool burnOnly = false;
            for (uint8 i = 0; i < MAX_EFFECT_INDEX; ++i)
                if (pProto->EffectApplyAuraName[i] == SPELL_AURA_POWER_BURN_MANA)
                    burnOnly = true;
            for (uint8 i = 0; i < MAX_EFFECT_INDEX && burnOnly; ++i)
                if (pProto->EffectApplyAuraName[i] != 0 && pProto->EffectApplyAuraName[i] != SPELL_AURA_POWER_BURN_MANA)
                    burnOnly = false;
            if (burnOnly)
                continue;
        }

        // ZG Jeklik: begin
        // Nor is a silence on a body with no mana: Jeklik's Sonic Burst silences every warrior and
        // rogue round her for ten seconds, every twenty, and none of them notices.
        if (pTarget->GetPowerType() != POWER_MANA)
        {
            bool silenceOnly = false;
            for (uint8 i = 0; i < MAX_EFFECT_INDEX; ++i)
                if (pProto->EffectApplyAuraName[i] == SPELL_AURA_MOD_SILENCE)
                    silenceOnly = true;
            for (uint8 i = 0; i < MAX_EFFECT_INDEX && silenceOnly; ++i)
                if (pProto->EffectApplyAuraName[i] != 0 && pProto->EffectApplyAuraName[i] != SPELL_AURA_MOD_SILENCE)
                    silenceOnly = false;
            if (silenceOnly)
                continue;
        }

        // A tank's gets the urgent road (CarriesUrgentDispel); nobody else's is worth a cast.
        if (IsTankOnlyDispelAura(pProto->Id))
            continue;
        // ZG Jeklik: end

        // A movement slow and nothing else is never worth it, a boss's included. Garr's Magma
        // Shackles is one, recast over everyone near him for the whole fight: on 2026-12-24 the
        // five priests cast Dispel Magic 164 times in the first two minutes, 172 Shackles removed,
        // twenty thousand mana and two fifths of their casting time, against more Dispels than
        // heals. Every healer was empty by the hundredth second and the raid wiped on it.
        {
            bool slowOnly = false;
            for (uint8 i = 0; i < MAX_EFFECT_INDEX; ++i)
                if (pProto->EffectApplyAuraName[i] == SPELL_AURA_MOD_DECREASE_SPEED)
                    slowOnly = true;
            for (uint8 i = 0; i < MAX_EFFECT_INDEX && slowOnly; ++i)
                if (pProto->EffectApplyAuraName[i] != 0 && pProto->EffectApplyAuraName[i] != SPELL_AURA_MOD_DECREASE_SPEED)
                    slowOnly = false;
            if (slowOnly)
                continue;
        }

        // Anything a boss puts on the raid that can be dispelled is meant to be. The list below is
        // of aura kinds, and boss debuffs keep falling outside it: Lucifron's Curse doubles every
        // spell's cost, Shazzrah's Curse raises the magic damage taken, Garr's Magma Shackles is a
        // slow, and none of those three kinds was here. Lucifron's Curse went out sixty nine times
        // over forty eight raid members in one kill with not one bot decurse against it, because
        // the curse was judged not worth a cast.
        //
        // Except what the tactics name as never worth it, which a boss also puts out: Kazzak's
        // Thunderclap is a slow on every melee every ten seconds, dispel type magic.
        if (Unit const* pCaster = pTarget->GetMap() ? pTarget->GetMap()->GetUnit(pHolder->GetCasterGuid()) : nullptr)
            if (Creature const* pCreature = pCaster->ToCreature())
            {
                if (IsNeverDispelAura(pCreature->GetEntry(), pProto->Id))
                    continue;
                if (pCreature->IsWorldBoss() || pCreature->GetCreatureInfo()->rank == CREATURE_ELITE_WORLDBOSS)
                    return true;
            }

        for (uint8 i = 0; i < MAX_EFFECT_INDEX; ++i)
        {
            switch (pProto->EffectApplyAuraName[i])
            {
                case SPELL_AURA_PERIODIC_DAMAGE:
                case SPELL_AURA_PERIODIC_DAMAGE_PERCENT:
                case SPELL_AURA_PERIODIC_LEECH:
                case SPELL_AURA_PERIODIC_MANA_LEECH:
                case SPELL_AURA_MOD_STUN:
                case SPELL_AURA_MOD_FEAR:
                case SPELL_AURA_MOD_CONFUSE:
                case SPELL_AURA_MOD_ROOT:
                case SPELL_AURA_MOD_SILENCE:
                case SPELL_AURA_MOD_PACIFY:
                case SPELL_AURA_MOD_PACIFY_SILENCE:
                case SPELL_AURA_MOD_CHARM:
                case SPELL_AURA_MOD_POSSESS:
                // Healing taken cut, which is every heal the healer casts on this member made
                // worth a quarter: Veil of Shadow is minus seventy five percent for fifteen
                // seconds and a curse, so a mage or druid can take it off.
                case SPELL_AURA_MOD_HEALING_PCT:
                // Damage that reaches past the carrier. Lorekeeper Polkelt's Volatile Infection
                // (24928) is a disease whose only aura is a periodic trigger of 24929, eight
                // hundred and seventy five nature to every ally within ten yards of whoever has
                // it, put on his tank every thirty two seconds.
                case SPELL_AURA_PERIODIC_TRIGGER_SPELL:
                // Jandice Barov's Curse of Blood (16098), more damage taken, on everybody within
                // ten yards of her, which with the tank in reach is always the tank.
                case SPELL_AURA_MOD_DAMAGE_TAKEN:
                // Curse of Tongues, half again on every cast. Kirtonos lays it over twenty yards
                // of him, which is the healer's heals arriving late.
                case SPELL_AURA_MOD_CASTING_SPEED_NOT_STACK:
                // Every spell and ability costing more, Lucifron's Curse among them: the healers'
                // mana is gone in half the time.
                case SPELL_AURA_MOD_POWER_COST_SCHOOL_PCT:
                case SPELL_AURA_MOD_POWER_COST_SCHOOL:
                // More magic damage taken: Shazzrah's Curse.
                case SPELL_AURA_MOD_DAMAGE_PERCENT_TAKEN:
                // Mana burned and dealt as damage: Baron Geddon's Ignite Mana, 400 every three
                // seconds for five minutes on everyone within forty five yards of him, which is
                // the healers' mana gone before the fight is.
                case SPELL_AURA_POWER_BURN_MANA:
                    return true;
                default:
                    break;
            }
        }
    }

    return false;
}

// Members another bot has just started dispelling, so the next dispeller picks someone else. Nine
// mages walking the group in the same order all chose its first cursed member, and eight of the nine
// casts found nothing left to remove.
static std::mutex s_dispelClaimLock;
static std::map<ObjectGuid, uint32> s_dispelClaims;   // member -> ms the claim was made
static constexpr uint32 CB_DISPEL_CLAIM_MS = 2000;

// Healers first, then tanks, then everyone else: a cursed healer is the raid's healing at double
// the mana, and a tank is the one whose debuff turns into a death.
static uint32 DispelPriority(CombatBotRoles role)
{
    switch (role)
    {
        case ROLE_HEALER: return 0;
        case ROLE_TANK:   return 1;
        default:          return 2;
    }
}

bool CombatBotBaseAI::CarriesUrgentDispel(Unit const* pTarget, SpellEntry const* pSpellEntry) const
{
    uint32 dispelMask = 0;
    for (uint8 i = 0; i < MAX_EFFECT_INDEX; ++i)
        if (pSpellEntry->Effect[i] == SPELL_EFFECT_DISPEL)
            dispelMask |= Spells::GetDispellMask(DispelType(pSpellEntry->EffectMiscValue[i]));
    if (!dispelMask)
        return false;

    for (auto const& aura : pTarget->GetSpellAuraHolderMap())
    {
        SpellAuraHolder const* pHolder = aura.second;
        if (!pHolder || pHolder->IsPositive())
            continue;
        SpellEntry const* pProto = pHolder->GetSpellProto();
        if (pProto && ((1 << pProto->Dispel) & dispelMask) && IsUrgentDispelAura(pProto->Id))
            return true;
        // ZG Jeklik: begin
        if (pProto && ((1 << pProto->Dispel) & dispelMask) && IsTankOnlyDispelAura(pProto->Id))
            if (Player const* pMember = pTarget->ToPlayer())
                if (GetEffectiveRole(pMember) == ROLE_TANK)
                    return true;
        // ZG Jeklik: end
        // ZG Edge of Madness: begin
        // Urgent only while its caster is in the state that makes it one: Gri'lek's root is a death
        // under Avatar and not worth an emergency heal's place the rest of the time.
        if (pProto && ((1 << pProto->Dispel) & dispelMask))
            if (uint32 const casterAura = GetUrgentDispelCasterAura(pProto->Id))
                if (Unit const* pCaster = pTarget->GetMap() ? pTarget->GetMap()->GetUnit(pHolder->GetCasterGuid()) : nullptr)
                    if (pCaster->HasAura(casterAura))
                        return true;
        // ZG Edge of Madness: end
    }
    return false;
}

// ZG Hakkar: begin
static constexpr uint32 CB_MAP_ZUL_GURUB = 309;
static constexpr uint32 CB_NPC_HAKKAR = 14834;
static constexpr uint32 CB_SPELL_POISONOUS_BLOOD = 24321;

Creature* CombatBotBaseAI::FindFightingHakkar() const
{
    if (!me->IsInWorld() || me->GetMapId() != CB_MAP_ZUL_GURUB)
        return nullptr;

    uint32 const nowMs = WorldTimer::getMSTime();
    if (m_hakkarCheckMs && WorldTimer::getMSTimeDiff(m_hakkarCheckMs, nowMs) < 500)
    {
        if (m_hakkarGuid.IsEmpty())
            return nullptr;
        Creature* pCached = me->GetMap()->GetCreature(m_hakkarGuid);
        return (pCached && pCached->IsAlive() && pCached->IsInCombat()) ? pCached : nullptr;
    }

    m_hakkarCheckMs = nowMs ? nowMs : 1;
    m_hakkarGuid.Clear();
    Creature* pBoss = me->FindNearestCreature(CB_NPC_HAKKAR, 150.0f, true);
    if (!pBoss || !pBoss->IsInCombat())
        return nullptr;
    m_hakkarGuid = pBoss->GetObjectGuid();
    return pBoss;
}
// ZG Hakkar: end

Creature* CombatBotBaseAI::FindMinionKillHealerNear() const
{
    uint32 const nowMs = WorldTimer::getMSTime();
    if (m_minionKillHealerCheckMs && WorldTimer::getMSTimeDiff(m_minionKillHealerCheckMs, nowMs) < 1000)
    {
        if (m_minionKillHealerGuid.IsEmpty() || !me->IsInWorld())
            return nullptr;
        Creature* pCached = me->GetMap()->GetCreature(m_minionKillHealerGuid);
        return (pCached && pCached->IsAlive() &&
                me->IsWithinDist(pCached, GetMinionKillHealerRange())) ? pCached : nullptr;
    }

    m_minionKillHealerCheckMs = nowMs ? nowMs : 1;
    m_minionKillHealerGuid.Clear();
    if (!me->IsInWorld())
        return nullptr;

    for (uint32 entry : GetMinionKillHealerEntries())
        if (Creature* pFound = me->FindNearestCreature(entry, GetMinionKillHealerRange(), true))
        {
            m_minionKillHealerGuid = pFound->GetObjectGuid();
            return pFound;
        }
    return nullptr;
}

Creature* CombatBotBaseAI::FindResistBuffWantNear(uint8 school) const
{
    // Further than the minion range: the raid waits for the pull outside his aggro radius, and the
    // buff goes on there, before anyone is in combat.
    static constexpr float CB_RESIST_BUFF_WANT_RANGE = 150.0f;
    if (!me->IsInWorld())
        return nullptr;
    for (uint32 entry : GetResistBuffEntries())
        if (GetResistBuffSchool(entry) == school)
            if (Creature* pFound = me->FindNearestCreature(entry, CB_RESIST_BUFF_WANT_RANGE, true))
                return pFound;
    return nullptr;
}

Player* CombatBotBaseAI::SelectDispelTarget(SpellEntry const* pSpellEntry) const
{
    Group* pGroup = me->GetGroup();
    if (pGroup)
    {
        float urgencyRadius = 0.0f;
        Unit const* pUrgency = GetDispelUrgencyCentre(urgencyRadius);

        time_t const now = time(nullptr);
        uint32 const nowMs = WorldTimer::getMSTime();
        Player* pBest = nullptr;
        uint32 bestPriority = 0;

        std::lock_guard<std::mutex> claimGuard(s_dispelClaimLock);
        for (auto itr = s_dispelClaims.begin(); itr != s_dispelClaims.end();)
        {
            if (WorldTimer::getMSTimeDiff(itr->second, nowMs) >= CB_DISPEL_CLAIM_MS)
                itr = s_dispelClaims.erase(itr);
            else
                ++itr;
        }

        for (GroupReference* itr = pGroup->GetFirstMember(); itr != nullptr; itr = itr->next())
        {
            if (Player* pMember = itr->getSource())
            {
                if (me->IsValidHelpfulTarget(pMember) &&
                   !pMember->IsGameMaster() &&
                    IsValidDispelTarget(pMember, pSpellEntry) &&
                    me->IsWithinLOSInMap(pMember) &&
                    me->IsWithinDist(pMember, 30.0f))
                {
                    // A debuff that heals the boss for every second it stays goes first, and
                    // past the repeat window below: Twisted Reflection lands every fifteen
                    // seconds on whoever, and the same member twice inside eight is possible.
                    bool const urgent = CarriesUrgentDispel(pMember, pSpellEntry);
                    if (m_dispelUrgentOnly && !urgent)
                        continue;

                    // ZG Hakkar: begin
                    // Poisonous Blood is what turns Blood Siphon round: eight seconds of 200 damage
                    // to Hakkar from whoever carries it, of 1,000 healing to him from whoever does
                    // not. No poison cure takes its target from a carrier, whatever else is on it,
                    // because the cure picks which poison it removes.
                    if (pMember->HasAura(CB_SPELL_POISONOUS_BLOOD) && FindFightingHakkar())
                    {
                        bool curesPoison = false;
                        for (uint8 i = 0; i < MAX_EFFECT_INDEX; ++i)
                            if (pSpellEntry->Effect[i] == SPELL_EFFECT_DISPEL &&
                               (Spells::GetDispellMask(DispelType(pSpellEntry->EffectMiscValue[i])) &
                                (1 << DISPEL_POISON)))
                                curesPoison = true;
                        if (curesPoison)
                            continue;
                    }
                    // ZG Hakkar: end

                    // Out of combat there is nothing better to do with the mana and it will be
                    // back before it is needed, so anything removable goes. In combat the debuff
                    // has to earn the cast.
                    if (!urgent && me->IsInCombat() && !IsWorthDispelling(pMember, pSpellEntry))
                        continue;

                    // One dispel per ally per window. Thirty of one capture's fifty two dispels
                    // were repeats on the same ally inside twenty seconds, which is not a healer
                    // keeping up - it is a healer being farmed by something that recasts faster
                    // than it can clear.
                    auto const last = m_lastDispel.find(pMember->GetObjectGuid());
                    if (!urgent && last != m_lastDispel.end() &&
                        (now - last->second) < CB_DISPEL_REPEAT_SECONDS)
                        continue;

                    if (s_dispelClaims.count(pMember->GetObjectGuid()))
                        continue;

                    uint32 const priority = urgent ? 0 :
                        (pUrgency && pMember->GetDistance(pUrgency, SizeFactor::None) < urgencyRadius)
                        ? 0 : DispelPriority(GetEffectiveRole(pMember)) + 1;
                    if (!pBest || priority < bestPriority)
                    {
                        pBest = pMember;
                        bestPriority = priority;
                        if (priority == 0)
                            break;
                    }
                }
            }
        }

        if (pBest)
        {
            m_lastDispel[pBest->GetObjectGuid()] = now;
            s_dispelClaims[pBest->GetObjectGuid()] = nowMs;
            return pBest;
        }
    }

    return nullptr;
}

// SelectDispelTarget claims its answer before the caller has tried to cast at it: the member is
// off limits to every dispeller for two seconds and to this one for eight. A cast that then does
// not go out -- the global cooldown still running after the last Frostbolt, the member stepped out
// of range, a spell already in flight -- spent both claims on nothing, and in a raid where a boss
// curses forty people at once that is most of the dispels. On Gehennas a quarter of the curses
// were still on after ten seconds with eleven mages in the raid.
void CombatBotBaseAI::ReleaseDispelClaim(Player const* pTarget) const
{
    if (!pTarget)
        return;

    m_lastDispel.erase(pTarget->GetObjectGuid());

    std::lock_guard<std::mutex> claimGuard(s_dispelClaimLock);
    s_dispelClaims.erase(pTarget->GetObjectGuid());
}

// SelectDispelTarget asks for a helpful target, which a charmed member is not, so the one dispel
// that hands the group its tank back was never cast. Dispel Magic and Purge both take a charm off
// a hostile target ahead of anything else on it, provided the caster is friendly to the faction
// the target was charmed out of (Spell::EffectDispel), and both may be aimed at an enemy.
Player* CombatBotBaseAI::SelectDominatedMember(SpellEntry const* pSpellEntry) const
{
    Group* pGroup = me->GetGroup();
    if (!pGroup || !pSpellEntry)
        return nullptr;

    for (GroupReference* itr = pGroup->GetFirstMember(); itr != nullptr; itr = itr->next())
    {
        Player* pMember = itr->getSource();
        if (!pMember || pMember == me || !pMember->IsAlive() || !IsFreeablyDominatedPlayer(pMember))
            continue;

        if (!me->IsWithinDist(pMember, 30.0f) || !me->IsWithinLOSInMap(pMember))
            continue;

        if (IsValidDispelTarget(pMember, pSpellEntry))
            return pMember;
    }

    return nullptr;
}

CombatBotRoles CombatBotBaseAI::GetEffectiveRole(Player const* pTarget) const
{
    if (!pTarget)
        return ROLE_INVALID;

    if (pTarget == me)
        return m_role;

    if (WorldSession const* pSession = pTarget->GetSession())
        if (PlayerBotEntry const* pEntry = pSession->GetBot())
            if (CombatBotBaseAI const* pTargetAI = dynamic_cast<CombatBotBaseAI const*>(pEntry->ai.get()))
                if (pTargetAI->m_role != ROLE_INVALID)
                    return pTargetAI->m_role;

    // A human, or anything not running a combat bot AI, has no role to read. Fall back to what the
    // class alone can settle: whether there is a mana bar worth refilling.
    if (pTarget->GetPowerType() != POWER_MANA)
        return ROLE_MELEE_DPS;

    if (IsHealerClass(pTarget->GetClass()))
        return ROLE_HEALER;

    return IsMeleeWeaponClass(pTarget->GetClass()) ? ROLE_MELEE_DPS : ROLE_RANGE_DPS;
}

// The one tank the group is relying on to hold what it is fighting, out of however many tanks
// the roster happens to contain.
//
// A five man has one tank and needed none of this. A forty man brought four, and with nothing
// naming one of them the target's job, all four fought for it: the Molten Core capture has
// twenty four taunts spent on a single trash giant, split eight, eight, six and two, mostly
// taking it off each other, and a threat list whose top entry rotated between three casters and
// two of the tanks. Threat cannot be held by a committee.
//
// Chosen by the lowest guid rather than by anything about the fight, because every bot has to
// reach the same answer independently on the same tick and the guid is the only thing in reach
// that cannot disagree. Which tank it is matters far less than that they all name the same one.
Player* CombatBotBaseAI::GetGroupMainTank() const
{
    Group* pGroup = me->GetGroup();
    if (!pGroup)
        return (m_role == ROLE_TANK) ? me : nullptr;

    Player* pMain = nullptr;

    for (GroupReference* itr = pGroup->GetFirstMember(); itr != nullptr; itr = itr->next())
    {
        Player* pMember = itr->getSource();
        if (!pMember || !pMember->IsAlive() || pMember->GetMapId() != me->GetMapId())
            continue;

        if (GetEffectiveRole(pMember) != ROLE_TANK)
            continue;

        if (!pMain || pMember->GetGUIDLow() < pMain->GetGUIDLow())
            pMain = pMember;
    }

    return pMain;
}

// Healing already on its way to this unit from the group, this bot's own casts included.
//
// A heal lands when the cast finishes, so for the second and a half in between the target's
// health bar still reads exactly as low as it did when the first healer picked it. With one
// healer that is a wasted cast now and then. With twelve it is twelve casts into the same
// health bar: the Molten Core capture has two hundred and seventy nine thousand healing done
// against seventy thousand damage taken, six healers casting Flash Heal into a target at ninety
// two percent within the same second, and every healer in the raid at three percent mana by the
// end of one trash pull. The wipe that followed was a mana wipe.
//
// Estimated from base points rather than from a real spell calculation, which would mean
// running the caster's own bonuses for a number that only has to be good enough to answer
// "is this deficit already covered". Underestimating is the safe direction: it heals twice.
int32 CombatBotBaseAI::GetIncomingHeals(Unit const* pTarget) const
{
    Group* pGroup = me->GetGroup();
    if (!pGroup)
        return 0;

    ObjectGuid const guid = pTarget->GetObjectGuid();
    int32 incoming = 0;

    for (GroupReference* itr = pGroup->GetFirstMember(); itr != nullptr; itr = itr->next())
    {
        Player* pMember = itr->getSource();
        if (!pMember)
            continue;

        for (uint32 i = CURRENT_FIRST_NON_MELEE_SPELL; i < CURRENT_MAX_SPELL; ++i)
        {
            Spell const* pSpell = pMember->GetCurrentSpell(CurrentSpellTypes(i));
            if (!pSpell || !pSpell->m_spellInfo)
                continue;

            if (!pSpell->m_spellInfo->IsHealSpell())
                continue;

            // A self-cast heal carries no explicit unit target.
            ObjectGuid const castAt = pSpell->m_targets.getUnitTargetGuid()
                                    ? pSpell->m_targets.getUnitTargetGuid()
                                    : pMember->GetObjectGuid();
            if (castAt != guid)
                continue;

            for (uint32 eff = 0; eff < MAX_SPELL_EFFECTS; ++eff)
            {
                if (pSpell->m_spellInfo->Effect[eff] == SPELL_EFFECT_HEAL)
                    incoming += pSpell->m_spellInfo->EffectBasePoints[eff];
            }
        }
    }

    return incoming;
}

SpellEntry const* CombatBotBaseAI::SelectBlessingForTarget(Player const* pTarget) const
{
    if (!pTarget)
        return nullptr;

    CombatBotRoles const targetRole = GetEffectiveRole(pTarget);

    SpellEntry const* choices[7] = {};
    uint32 choiceCount = 0;
    auto const consider = [&](SpellEntry const* pSpellEntry)
    {
        if (!pSpellEntry || choiceCount >= 7)
            return;

        for (uint32 i = 0; i < choiceCount; ++i)
            if (choices[i] == pSpellEntry)
                return;

        choices[choiceCount++] = pSpellEntry;
    };

    // Salvation is the raid's threat budget: thirty percent less threat on everybody who is not
    // holding the boss, which is worth more to a damage dealer than any stat when the tank is the
    // ceiling. In a raid it goes first on every non-tank. In a five man the class blessing goes
    // first, so a second paladin is the one who adds Salvation.
    // A human has no role to read, and GetEffectiveRole calls a warrior a damage dealer, so the
    // stance is asked as well. Salvation on whoever is holding the boss loses the boss.
    ShapeshiftForm const targetForm = pTarget->GetShapeshiftForm();
    bool const looksLikeTank = targetRole == ROLE_TANK || pTarget == GetGroupMainTank() ||
                               targetForm == FORM_DEFENSIVESTANCE || targetForm == FORM_BEAR ||
                               targetForm == FORM_DIREBEAR;

    Group const* pGroup = me->GetGroup();
    bool const salvationFirst = pGroup && pGroup->isRaidGroup();
    SpellEntry const* const pSalvation = looksLikeTank ? nullptr : m_blessings.pSalvation;

    if (salvationFirst)
        consider(pSalvation);

    switch (targetRole)
    {
        case ROLE_TANK:
            consider(m_blessings.pKings);
            consider(m_blessings.pMight);
            // Sanctuary is the tanking blessing and is close to wasted on anyone else.
            consider(m_blessings.pSanctuary);
            consider(m_blessings.pLight);
            break;
        case ROLE_HEALER:
            consider(m_blessings.pWisdom);
            consider(m_blessings.pKings);
            break;
        case ROLE_RANGE_DPS:
            // Hunters are the ranged class whose damage comes off attack power rather than off a
            // mana bar they are trying to make last.
            consider(pTarget->GetClass() == CLASS_HUNTER ? m_blessings.pMight : m_blessings.pWisdom);
            consider(m_blessings.pKings);
            break;
        case ROLE_MELEE_DPS:
        default:
            // A melee druid or a warrior has no use for Wisdom; a melee paladin or shaman does,
            // but Might is still worth more to the swing.
            consider(m_blessings.pMight);
            consider(m_blessings.pKings);
            break;
    }

    consider(pSalvation);

    if (pTarget->GetPowerType() == POWER_MANA)
        consider(m_blessings.pWisdom);
    else
        consider(m_blessings.pMight);
    consider(m_blessings.pLight);

    // The first one nobody else has already put on the target. Blessings of the same kind from two
    // paladins do not stack, so a second paladin taking the same list from the top would only
    // overwrite the first.
    for (uint32 i = 0; i < choiceCount; ++i)
        if (IsValidBuffTarget(pTarget, choices[i]))
            return choices[i];

    return choiceCount ? choices[0] : nullptr;
}

bool CombatBotBaseAI::HasOwnBlessingOn(Unit const* pTarget) const
{
    SpellEntry const* const blessings[] = { m_blessings.pMight, m_blessings.pWisdom, m_blessings.pKings,
                                            m_blessings.pSanctuary, m_blessings.pLight, m_blessings.pSalvation };

    for (auto const& itr : pTarget->GetSpellAuraHolderMap())
    {
        SpellAuraHolder const* pHolder = itr.second;
        if (!pHolder || pHolder->GetCasterGuid() != me->GetObjectGuid())
            continue;

        uint32 const chain = sSpellMgr.GetFirstSpellInChain(pHolder->GetId());
        for (SpellEntry const* pBlessing : blessings)
        {
            if (pBlessing && sSpellMgr.GetFirstSpellInChain(pBlessing->Id) == chain)
                return true;
        }
    }

    return false;
}

Player* CombatBotBaseAI::SelectBlessingTarget(SpellEntry const*& pSelectedSpellEntry) const
{
    pSelectedSpellEntry = nullptr;

    // Unlike the other group buffs there is no single spell to look for, because the blessing a
    // member should be holding depends on that member. So the candidate is picked first and the
    // spell second, which is the reverse of SelectBuffTarget.
    Group* pGroup = me->GetGroup();
    if (!pGroup)
    {
        SpellEntry const* pBlessing = SelectBlessingForTarget(me);
        if (pBlessing && IsValidBuffTarget(me, pBlessing))
        {
            pSelectedSpellEntry = pBlessing;
            return me;
        }

        return nullptr;
    }

    for (GroupReference* itr = pGroup->GetFirstMember(); itr != nullptr; itr = itr->next())
    {
        Player* pMember = itr->getSource();
        if (!pMember)
            continue;

        if (!me->IsValidHelpfulTarget(pMember) ||
            pMember->IsGameMaster() ||
            !me->IsWithinLOSInMap(pMember) ||
            !me->IsWithinDist(pMember, 30.0f))
            continue;

        // One blessing per paladin per target, and a new one replaces the old. Without this a
        // paladin whose first choice had been taken by another went on to its second, cast it over
        // its own first, then found its first missing and cast that back over the second.
        if (HasOwnBlessingOn(pMember))
            continue;

        SpellEntry const* pBlessing = SelectBlessingForTarget(pMember);
        if (pBlessing && IsValidBuffTarget(pMember, pBlessing))
        {
            pSelectedSpellEntry = pBlessing;
            return pMember;
        }
    }

    return nullptr;
}

void CombatBotBaseAI::SummonPetIfNeeded()
{
    // ZG Hakkar: begin
    // UpdatePetCombat dismisses the pet for the fight.
    if (FindFightingHakkar())
        return;
    // ZG Hakkar: end

    // Not next to a creature that every dead pet heals. UpdatePetCombat dismisses the one out.
    if (FindMinionKillHealerNear())
        return;

    // A cast that did not leave a living pet is still true a tick later. Call Pet in particular
    // plays its whistle in SpellGo and only then reports the failure, so the retry is the noise.
    static constexpr time_t CB_PET_SUMMON_RETRY_SEC = 5;

    auto petIsLiving = [this]()
    {
        Pet* pPet = me->GetPet();
        return pPet && pPet->IsAlive();
    };

    auto noteSummonResult = [&]()
    {
        if (petIsLiving())
            m_lastFailedPetSummon = 0;
        else
            m_lastFailedPetSummon = time(nullptr);
    };

    if (m_lastFailedPetSummon && time(nullptr) - m_lastFailedPetSummon < CB_PET_SUMMON_RETRY_SEC)
    {
        // A living pet that arrived during the quiet period is done. A still-missing one waits.
        if (petIsLiving())
            m_lastFailedPetSummon = 0;
        else
            return;
    }

    if (me->GetClass() == CLASS_HUNTER)
    {
        if (me->GetCharmGuid())
            return;

        if (me->GetLevel() < 10)
            return;

        if (petIsLiving())
        {
            m_lastFailedPetSummon = 0;
            return;
        }

        // Dead, on a taxi, or mounted while PetUnsummonAtMount is set. Those are the states
        // where the server refuses to load a current pet. Call Pet is triggered, so the
        // ordinary mounted-spell check does not cancel it, and a dead row still whistles
        // before the effect reports the failure. Stay quiet until a load can succeed.
        if (me->IsPetNeedBeTemporaryUnsummoned())
        {
            m_lastFailedPetSummon = time(nullptr);
            return;
        }

        if (me->GetPetGuid() || sCharacterDatabaseCache.GetCharacterPetByOwner(me->GetGUIDLow()))
        {
            if (Pet* pPet = me->GetPet())
            {
                // Corpse is still in the world. Revive Pet dismisses it and loads the row.
                if (!pPet->IsAlive())
                    me->CastSpell(pPet, SPELL_REVIVE_PET, true);
            }
            else if (CharacterPetCache const* pCache =
                     sCharacterDatabaseCache.GetCharacterPetByOwner(me->GetGUIDLow()))
            {
                // No corpse. Health 0 makes EffectSummonPet send PETTAME_DEAD after Call Pet
                // has already whistled, and the next poll does it again. Revive Pet is the
                // spell that loads a dead hunter pet. A living row is what Call Pet is for.
                if (pCache->currentHealth == 0)
                    me->CastSpell(me, SPELL_REVIVE_PET, true);
                else
                    me->CastSpell(me, SPELL_CALL_PET, true);
            }

            noteSummonResult();
            return;
        }

        uint32 petId = PickRandomValue( PET_WOLF, PET_CAT, PET_BEAR, PET_CRAB, PET_GORILLA, PET_BIRD,
                                        PET_BOAR, PET_BAT, PET_CROC, PET_SPIDER, PET_OWL, PET_STRIDER,
                                        PET_SCORPID, PET_SERPENT, PET_RAPTOR, PET_TURTLE, PET_HYENA );
        if (Creature* pCreature = me->SummonCreature(petId,
            me->GetPositionX(), me->GetPositionY(), me->GetPositionZ(), 0.0f,
            TEMPSUMMON_TIMED_COMBAT_OR_DEAD_DESPAWN, 3000, false, 3000))
        {
            pCreature->SetLevel(me->GetLevel());
            me->CastSpell(pCreature, SPELL_TAME_BEAST, true);
        }
        noteSummonResult();
    }
    else if (me->GetClass() == CLASS_WARLOCK)
    {
        if (me->GetPetGuid() || me->GetCharmGuid())
        {
            m_lastFailedPetSummon = 0;
            return;
        }

        std::vector<uint32> vSummons;
        if (me->HasSpell(SPELL_SUMMON_IMP))
            vSummons.push_back(SPELL_SUMMON_IMP);
        if (me->HasSpell(SPELL_SUMMON_VOIDWALKER))
            vSummons.push_back(SPELL_SUMMON_VOIDWALKER);
        if (me->HasSpell(SPELL_SUMMON_FELHUNTER))
            vSummons.push_back(SPELL_SUMMON_FELHUNTER);
        if (me->HasSpell(SPELL_SUMMON_SUCCUBUS))
            vSummons.push_back(SPELL_SUMMON_SUCCUBUS);
        if (!vSummons.empty())
            me->CastSpell(me, SelectRandomContainerElement(vSummons), true);
        noteSummonResult();
    }
}

void CombatBotBaseAI::LearnArmorProficiencies()
{
    switch (me->GetClass())
    {
        case CLASS_WARRIOR:
        case CLASS_PALADIN:
        {
            if (me->GetLevel() >= 40 && !me->HasSpell(SPELL_PLATE_PROFICIENCY))
                me->LearnSpell(SPELL_PLATE_PROFICIENCY, false, false);
            break;
        }
        case CLASS_HUNTER:
        case CLASS_SHAMAN:
        {
            if (me->GetLevel() >= 40 && !me->HasSpell(SPELL_MAIL_PROFICIENCY))
                me->LearnSpell(SPELL_MAIL_PROFICIENCY, false, false);
            break;
        }
    }
}

// Every weapon and armour proficiency the class can hold. A real level sixty has all of them:
// they are trained for coppers at low level and nothing about a character's history makes one
// of them optional, so listing them by hand would only be a list to get wrong. Found instead
// by their effect, which is what a proficiency spell is.
//
// This is not cosmetic. A proficiency spell is what creates the weapon's skill line, and a
// skill line that does not exist cannot be raised by UpdateSkillsToMaxSkillsForLevel. A
// roster rogue provisioned at level one and set to sixty therefore went into Molten Core with
// Swords at 10 of 300 against a creature whose defense is 315, which is a miss on very nearly
// every swing: the raid's whole melee contingent made six percent of its damage, and its
// tank made three hundred points in ninety-five seconds and so held nothing.
void CombatBotBaseAI::LearnWeaponProficiencies()
{
    for (uint32 i = 0; i < sObjectMgr.GetMaxSkillLineAbilityId(); ++i)
    {
        SkillLineAbilityEntry const* pAbility = sObjectMgr.GetSkillLineAbility(i);
        if (!pAbility)
            continue;

        SpellEntry const* pSpellEntry = sSpellMgr.GetSpellEntry(pAbility->spellId);
        if (!pSpellEntry)
            continue;

        bool isProficiency = false;
        for (uint32 eff = 0; eff < MAX_SPELL_EFFECTS; ++eff)
        {
            if (pSpellEntry->Effect[eff] == SPELL_EFFECT_WEAPON ||
                pSpellEntry->Effect[eff] == SPELL_EFFECT_PROFICIENCY)
            {
                isProficiency = true;
                break;
            }
        }

        if (!isProficiency)
            continue;

        // Plate at forty is the one proficiency in the game that is genuinely level gated, and
        // IsSpellFitByClassAndRace does not read spell level, so this is checked separately.
        if (pSpellEntry->spellLevel > me->GetLevel())
            continue;

        if (!me->IsSpellFitByClassAndRace(pSpellEntry->Id))
            continue;

        if (me->HasSpell(pSpellEntry->Id))
            continue;

        me->LearnSpell(pSpellEntry->Id, false, false);
    }
}

// Bring a character loaded from the database up to what its level says it is.
//
// The generated-bot branch of init does all of this and more, but it also unequips every slot
// and re-rolls the gear, which is exactly what a roster member carrying earned gear must never
// have done to it. So the parts that are not gear are pulled out here and run on the load path
// as well: spellbook, proficiencies, talents and skills. Everything here is idempotent, which
// it has to be, because a roster member is summoned again every raid night.
//
// The order matters in one place. Proficiencies come before the skill update, because learning
// a proficiency is what creates the skill line at a value of one, and the update can only raise
// lines that already exist.
void CombatBotBaseAI::MakeCharacterCurrentForLevel()
{
    LearnClassSpellsForLevel();
    LearnArmorProficiencies();
    LearnWeaponProficiencies();

    // A roster member's level is set to the leader's before the session loads, and LoadFromDB
    // calls InitTalentForLevel afterwards, which refunds any talent the new level cannot pay
    // for. Refunding is all it does, so a member that has ever been levelled down and back up
    // is carrying unspent points and a half-built tree. Re-applying the authored spec is the
    // only thing that spends them, and ApplyPremadeSpecTemplateToPlayer resets before it
    // applies, so this converges on the same build every time rather than accreting.
    //
    // A named spec is re-applied even with nothing unspent, because the name may have changed
    // since the member last logged in: a holy priest moved to shadow on the roster has no free
    // points and would otherwise arrive holy for good.
    if (me->GetFreeTalentPoints() || !m_specName.empty())
        LearnPremadeSpecForClass();

    me->UpdateSkillsToMaxSkillsForLevel();
}

PlayerPremadeSpecTemplate const* CombatBotBaseAI::FindPremadeSpecByName(std::string const& name) const
{
    // Accept an entry id as well as a name, matching what `.character premade spec` takes.
    uint32 const entry = std::strtoul(name.c_str(), nullptr, 10);

    for (const auto& itr : sObjectMgr.GetPlayerPremadeSpecTemplates())
    {
        if (itr.second.requiredClass != me->GetClass())
            continue;

        if (itr.second.name == name || (entry && itr.second.entry == entry))
            return &itr.second;
    }

    return nullptr;
}

// Picks the spec template this bot should be built from, or nullptr to fall back to random
// talents. The ordering is total, so two bots asked for the same thing get the same build.
// That is what lets a roster describe a raid rather than hope the dice cooperate.
PlayerPremadeSpecTemplate const* CombatBotBaseAI::SelectPremadeSpecTemplate() const
{
    // A named spec wins outright. It is also the only way to ask for a build the role enum
    // cannot express, since that enum has no way to tell a fire mage from a frost one.
    if (!m_specName.empty())
    {
        if (PlayerPremadeSpecTemplate const* pNamed = FindPremadeSpecByName(m_specName))
            return pNamed;

        sLog.Out(LOG_BASIC, LOG_LVL_ERROR, "CombatBot: no premade spec '%s' for class %u, falling back",
                 m_specName.c_str(), uint32(me->GetClass()));
    }

    std::vector<PlayerPremadeSpecTemplate const*> vSpecs;
    for (const auto& itr : sObjectMgr.GetPlayerPremadeSpecTemplates())
    {
        if (itr.second.requiredClass != me->GetClass())
            continue;

        // An ordered spec fits any level up to its own, because it is spent down to the budget
        // rather than applied whole. It therefore does not need a template authored for this
        // exact level, which is the only reason a level 45 bot can have a real build at all.
        if (itr.second.level == me->GetLevel() ||
            (itr.second.ordered && itr.second.level >= me->GetLevel()))
            vSpecs.push_back(&itr.second);
    }
    // Use lower level spec template if nothing fits. Note that this under-spends talents,
    // because application only levels a character up to the template level and never spends the
    // difference. It is what a class with no ordered spec still falls back to.
    if (vSpecs.empty())
    {
        // Strictly below, and that is not a preference but a requirement:
        // ApplyPremadeSpecTemplateToPlayer drags a character *up* to an unordered template's level,
        // so handing a level 20 bot the level 60 healer build would make it a level 60 bot. That is
        // why a low level bot cannot simply be given the right tree, and why the roles authored at
        // 19, 29, 39 and 49 are the only ones reachable there.
        for (const auto& itr : sObjectMgr.GetPlayerPremadeSpecTemplates())
        {
            if (itr.second.requiredClass == me->GetClass() &&
                itr.second.level < me->GetLevel())
                vSpecs.push_back(&itr.second);
        }
    }

    if (vSpecs.empty())
        return nullptr;

    // With no role yet, prefer a damage build. Init has to choose a spec before AutoAssignRole
    // can run, because that infers the role from the very talents this is about to grant, so
    // something has to break the tie -- and defaulting to damage beats healing by accident.
    auto isPreferredRole = [this](PlayerPremadeSpecTemplate const* pSpec)
    {
        if (m_role != ROLE_INVALID)
            return pSpec->role == m_role;

        return pSpec->role == ROLE_MELEE_DPS || pSpec->role == ROLE_RANGE_DPS;
    };

    // The build this class is meant to play in its role, by name, which breaks a tie that entry
    // order used to settle by accident. Two ordered level sixty mage builds both fit a level fifty
    // bot, and fire-pve has the lower entry, so every mage came out fire whatever it was for --
    // while the name this function's own table gives a ranged mage, frost-pve, had never been
    // authored at all. Only ever a tie break: a build that fits the role and the level still beats
    // the named default if the default does not.
    CombatBotRoles const defaultRole = m_role != ROLE_INVALID ? m_role
        : (IsMeleeDamageClass(me->GetClass()) ? ROLE_MELEE_DPS : ROLE_RANGE_DPS);
    char const* const pDefaultName = GetDefaultSpecNameForRole(me->GetClass(), defaultRole);
    auto const isDefault = [pDefaultName](PlayerPremadeSpecTemplate const* pSpec)
    {
        return pDefaultName && pSpec->name == pDefaultName;
    };

    // Sorted rather than scanned because the template map is unordered, so ties previously
    // resolved differently from one run to the next. Entry is the final tie break for that reason.
    std::sort(vSpecs.begin(), vSpecs.end(),
        [&isPreferredRole, &isDefault](PlayerPremadeSpecTemplate const* a, PlayerPremadeSpecTemplate const* b)
    {
        bool const aPreferred = isPreferredRole(a);
        if (aPreferred != isPreferredRole(b))
            return aPreferred;

        if (a->level != b->level)
            return a->level > b->level;

        bool const aDefault = isDefault(a);
        if (aDefault != isDefault(b))
            return aDefault;

        return a->entry < b->entry;
    });

    return vSpecs.front();
}

void CombatBotBaseAI::LearnPremadeSpecForClass()
{
    if (PlayerPremadeSpecTemplate const* pSpec = SelectPremadeSpecTemplate())
    {
        sObjectMgr.ApplyPremadeSpecTemplateToPlayer(pSpec->entry, me);

        // Say so when the build does not match the job. The bot still works - its spellbook is
        // filled in by level below and its rotation and gearing both follow m_role, not the
        // template - but its talents are somebody else's, and that is worth one line in the log
        // rather than being discovered from a fight going badly.
        if (m_role != ROLE_INVALID && pSpec->role != m_role)
        {
            sLog.Out(LOG_BASIC, LOG_LVL_ERROR,
                     "CombatBot: '%s' (class %u, level %u) wanted role %s but the only premade spec "
                     "at or below its level is '%s', which is a %s build. Talents will be wrong "
                     "until a %s template is authored for this level.",
                     me->GetName(), uint32(me->GetClass()), me->GetLevel(), GetRoleName(m_role),
                     pSpec->name.c_str(), GetRoleName(pSpec->role), GetRoleName(m_role));
        }

        if (m_role == ROLE_INVALID)
            m_role = pSpec->role;

        // A spec is written at a level and lists what a character had at that level, so applying
        // one to a character of a different level leaves the spellbook describing somebody else.
        // The only warrior specs below sixty are twink builds at 19, 29, 39 and 49, so a level 20
        // tank was handed the level 19 arms twink and finished with two of its thirty-six ability
        // slots filled: no Defensive Stance, no Taunt, no Sunder Armor, none of them a talent and
        // all of them things a real level 20 warrior simply has.
        //
        // Run unconditionally, where this used to be skipped when the levels matched. A template
        // lists spell ids, and an id is a *rank*, so a template with a stale rank in it is wrong
        // for the level it was written at and there is nothing left to catch it. The level sixty
        // fire mage template lists Pyroblast rank 1 and Blast Wave rank 1, and the level sixty
        // warlock lists Siphon Life rank 1; a level sixty bot matched the template level exactly,
        // skipped this, and kept them. Levelling the spellbook here costs a bot nothing it should
        // not already have -- it only ever learns what the level allows -- and it means a wrong
        // row in the template data degrades to a missing talent rather than a broken rotation.
        LearnClassSpellsForLevel();
    }
    else
    {
        // Use gm command to learn spells on trainers and items.
        LearnRandomTalents();
        char args[] = "";
        // Class spells a quest hands out (upstream's learn all_quests), then the trainers.
        ChatHandler(me).HandleLearnAllQuestsCommand(args);
        ChatHandler(me).HandleLearnAllTrainerCommand(args);
        // Not `learn all_items`, which teaches every book in the game. Books are rolled for.
        LearnFarmedDungeonBooks(me);
    }
}

// Every non-talent spell of the bot's class that a character its level would already have. This
// is `.learn all_myspells` with the one thing that command is missing, which is any regard for
// level: run unfiltered it hands a level 20 warrior rank 6 Revenge. Talents are skipped because
// they are the spec's business, and the spec is what this is filling the gaps around.
// Every spell a class trainer teaches, by class. A handful of real class spells carry the generic
// spell family in the client data rather than their class's -- Retaliation, Feign Death, Divine
// Shield, the shaman weapon imbues, Demon Armor, Mage Armor, Rip -- so the family test alone kept
// them from every bot. Their skill lines also hold pet abilities, triggered effects and talent
// passives, which is why this asks the trainers rather than widening the test to the skill line.
static std::unordered_set<uint32> const& ClassTrainerSpells(uint32 classId)
{
    static auto const s_byClass = []()
    {
        std::unordered_map<uint32, std::unordered_set<uint32>> byClass;
        auto const collect = [&byClass](uint32 trainerClass, TrainerSpellData const* pData)
        {
            if (!pData)
                return;

            for (auto const& itr : pData->spellList)
            {
                SpellEntry const* pTeach = sSpellMgr.GetSpellEntry(itr.second.spell);
                if (!pTeach)
                    continue;

                bool teachesOther = false;
                for (uint32 i = 0; i < MAX_EFFECT_INDEX; ++i)
                {
                    if (pTeach->Effect[i] == SPELL_EFFECT_LEARN_SPELL && pTeach->EffectTriggerSpell[i])
                    {
                        byClass[trainerClass].insert(pTeach->EffectTriggerSpell[i]);
                        teachesOther = true;
                    }
                }

                if (!teachesOther)
                    byClass[trainerClass].insert(pTeach->Id);
            }
        };

        for (auto const& itr : sObjectMgr.GetCreatureInfoMap())
        {
            CreatureInfo const* cInfo = itr.second.get();
            if (!cInfo || !(cInfo->npc_flags & UNIT_NPC_FLAG_TRAINER))
                continue;

            // A hunter learns Great Stamina, Growl and the rest from a pet trainer and carries them
            // in its own spellbook, because that is what the beast training window teaches from.
            uint32 trainerClass = 0;
            if (cInfo->trainer_type == TRAINER_TYPE_CLASS)
                trainerClass = cInfo->trainer_class;
            else if (cInfo->trainer_type == TRAINER_TYPE_PETS)
                trainerClass = CLASS_HUNTER;

            if (!trainerClass)
                continue;

            collect(trainerClass, sObjectMgr.GetNpcTrainerSpells(itr.first));
            if (cInfo->trainer_id)
                collect(trainerClass, sObjectMgr.GetNpcTrainerTemplateSpells(cInfo->trainer_id));
        }

        return byClass;
    }();

    static std::unordered_set<uint32> const s_none;
    auto const itr = s_byClass.find(classId);
    return itr != s_byClass.end() ? itr->second : s_none;
}

// A handful of abilities that are neither trained, quested nor racial in the data but are part of
// the class all the same: the passive that goes with each shapeshift form, Reincarnation, and the
// druid's trip to Moonglade.
static bool IsClassBaselineSpell(uint32 spellId)
{
    switch (spellId)
    {
        case 3025:      // Cat Form (Passive)
        case 5421:      // Aquatic Form (Passive)
        case 21178:     // Bear Form (Passive2)
        case 21169:     // Reincarnation
        case 18960:     // Teleport: Moonglade
            return true;
        default:
            return false;
    }
}

static bool IsLegitimateClassSpell(Player const* pPlayer, SkillLineAbilityEntry const* pAbility,
                                   SpellEntry const* pSpellEntry)
{
    uint32 const spellId = pSpellEntry->Id;

    if (ClassTrainerSpells(pPlayer->GetClass()).count(spellId))
        return true;

    if (IsClassBaselineSpell(spellId))
        return true;

    // A racial: priests of one race get Touch of Weakness, another get Shadowguard.
    if (pAbility->racemask && (pAbility->racemask & pPlayer->GetRaceMask()))
        return true;

    return GetQuestRewardSpells().count(spellId) || GetVendorBookSpells().count(spellId);
}

void CombatBotBaseAI::LearnClassSpellsForLevel()
{
    ChrClassesEntry const* pClass = sChrClassesStore.LookupEntry(me->GetClass());
    if (!pClass)
        return;

    for (uint32 i = 0; i < sObjectMgr.GetMaxSkillLineAbilityId(); ++i)
    {
        SkillLineAbilityEntry const* pAbility = sObjectMgr.GetSkillLineAbility(i);
        if (!pAbility)
            continue;

        SpellEntry const* pSpellEntry = sSpellMgr.GetSpellEntry(pAbility->spellId);
        if (!pSpellEntry)
            continue;

        // A spell level of zero marks the server-side and triggered entries rather than a spell
        // available from the first level, so this drops them rather than taking them all.
        if (!pSpellEntry->spellLevel || pSpellEntry->spellLevel > me->GetLevel())
            continue;

        if (pSpellEntry->SpellFamilyName != pClass->spellfamily &&
            !(pSpellEntry->SpellFamilyName == SPELLFAMILY_GENERIC &&
              ClassTrainerSpells(me->GetClass()).count(pSpellEntry->Id)))
            continue;

        if (!me->IsSpellFitByClassAndRace(pSpellEntry->Id))
            continue;

        // Only what a player of this class could have come by. The skill line tables list every
        // raid book rank, every spell a talent triggers and a pile of hidden test spells beside
        // the real ones, and walking them handed a level sixty bot Fireball rank 12 and Greater
        // Heal rank 5 without a single book ever dropping. What a character legitimately has is
        // a trainer's list, a quest's reward, a vendor's book, a racial or a pet trainer's list
        // for a hunter. Books that drop are learned by winning the roll for them, and the ones
        // from the dungeons on farm are granted once this loop is done.
        if (!IsLegitimateClassSpell(me, pAbility, pSpellEntry))
            continue;

        // Talents decide whether the bot has the ability. Its level decides which rank, which is
        // how the game works and was not how this worked.
        //
        // Skipping every talent chain outright left each of them frozen at whatever rank the
        // premade spec happened to list, for the whole of the bot's life. The fire mage template
        // lists Pyroblast rank 1 and Blast Wave rank 1 -- and it is the level *sixty* template --
        // so every fire mage in the game opened with a level 20 nuke on a six second cast. Every
        // Pyroblast in the logs, at bot levels 39 through 47, is rank 1 against a best available
        // rank of 4 or 5. Fireball and Scorch were correct in the same fights, which is what makes
        // this read as a rank problem rather than a rotation one: they are not talents, so they
        // passed this filter and were levelled normally.
        //
        // It is not a mage problem. Hunters take the level 39 template at level 47 and keep Aimed
        // Shot rank 3; Siphon Life, Blast Wave, and by the same mechanism Mortal Strike, Shield
        // Slam, Conflagrate and every other talent-granted rank chain, all stop wherever their
        // template stopped.
        //
        // So the chain is skipped only when the bot holds no rank of it at all, which is the bot
        // that genuinely did not take the talent. Once it holds one, the ranks its level allows
        // are learned like any other spell, and Player::addSpell supersedes the lower one.
        //
        // A rank that is itself a talent point is the exception, and is never learned here. Those
        // ranks chain together exactly like trainer ranks, so a bot holding one point of Frostbite
        // or Improved Shield Bash was handed the rest of the talent for free and ended up over its
        // budget. Only the spec spends talent points.
        if (GetTalentSpellPos(pSpellEntry->Id) || IsTalentEffectPiece(pSpellEntry))
            continue;

        if (GetTalentSpellCost(sSpellMgr.GetFirstSpellInChain(pSpellEntry->Id)) > 0)
        {
            bool holdsLowerRank = false;
            for (uint32 prev = sSpellMgr.GetPrevSpellInChain(pSpellEntry->Id); prev;
                 prev = sSpellMgr.GetPrevSpellInChain(prev))
            {
                if (me->HasSpell(prev))
                {
                    holdsLowerRank = true;
                    break;
                }
            }

            if (!holdsLowerRank)
                continue;
        }

        if (!SpellMgr::IsSpellValid(pSpellEntry, me, false))
            continue;

        me->LearnSpell(pSpellEntry->Id, false);
    }

    LearnFarmedDungeonBooks(me);
}

void CombatBotBaseAI::LearnRandomTalents()
{
    if (!me->GetFreeTalentPoints())
        return;

    std::vector<uint32> talentTabsForClass;
    for (uint32 talentTab = 0; talentTab < sTalentTabStore.GetNumRows(); ++talentTab)
    {
        TalentTabEntry const* talentTabInfo = sTalentTabStore.LookupEntry(talentTab);
        if (!talentTabInfo)
            continue;

        if ((me->GetClassMask() & talentTabInfo->ClassMask) == 0)
            continue;

        talentTabsForClass.push_back(talentTab);
    }

    if (talentTabsForClass.empty())
        return;

    uint32 chosenTab = SelectRandomContainerElement(talentTabsForClass);

    std::map<uint32 /*row*/, std::vector<std::pair<uint32 /*talent id*/, uint32 /*ranks*/>>> possibleTalents;
    for (uint32 talentId = 0; talentId < sTalentStore.GetNumRows(); ++talentId)
    {
        TalentEntry const* talentInfo = sTalentStore.LookupEntry(talentId);
        if (!talentInfo)
            continue;

        if (talentInfo->TalentTab != chosenTab)
            continue;

        uint32 ranks;
        for (ranks = 0; ranks < MAX_TALENT_RANK && talentInfo->RankID[ranks]; ++ranks);
        possibleTalents[talentInfo->Row].push_back({ talentId, ranks });
    }

    if (possibleTalents.empty())
        return;

    auto seed = std::chrono::system_clock::now().time_since_epoch().count();
    for (auto& itrRow : possibleTalents)
    {
        std::shuffle(itrRow.second.begin(), itrRow.second.end(), std::default_random_engine(seed));
        for (auto const& itrTalent: itrRow.second)
        {
            for (uint32 rank = 0; rank < itrTalent.second; ++rank)
            {
                if (me->LearnTalent(itrTalent.first, rank))
                {
                    if (!me->GetFreeTalentPoints())
                        return;
                }
                else
                    break;
            }
        }
    }
}

void CombatBotBaseAI::EquipPremadeGearTemplate()
{
    std::vector<PlayerPremadeGearTemplate const*> vGear;
    for (const auto& itr : sObjectMgr.GetPlayerPremadeGearTemplates())
    {
        if (itr.second.requiredClass == me->GetClass() &&
            itr.second.level <= me->GetLevel())
        {
            if (!vGear.empty())
            {
                if (vGear.front()->level < itr.second.level)
                    vGear.clear();
                else if (vGear.front()->level > itr.second.level)
                    continue;
            }
            vGear.push_back(&itr.second);
        }
    }

    if (!vGear.empty())
    {
        std::vector<PlayerPremadeGearTemplate const*> vGear2;

        // Try to find a role appropriate gear template.
        if (m_role != ROLE_INVALID)
        {
            for (const auto itr : vGear)
            {
                if (itr->role == m_role)
                    vGear2.push_back(itr);
            }
        }

        PlayerPremadeGearTemplate const* pGear;
        if (vGear2.empty())
            pGear = SelectRandomContainerElement(vGear);
        else
            pGear = SelectRandomContainerElement(vGear2);

        sObjectMgr.ApplyPremadeGearTemplateToPlayer(pGear->entry, me);
    }
}

inline uint32 GetPrimaryItemStatForClassAndRole(uint8 playerClass, uint8 role)
{
    switch (playerClass)
    {
        case CLASS_WARRIOR:
        {
            return ITEM_MOD_STRENGTH;
        }
        case CLASS_PALADIN:
        {
            return ((role == ROLE_HEALER) ? ITEM_MOD_INTELLECT : ITEM_MOD_STRENGTH);
        }
        case CLASS_HUNTER:
        case CLASS_ROGUE:
        {
            return ITEM_MOD_AGILITY;
        }
        case CLASS_SHAMAN:
        case CLASS_DRUID:
        {
            return ((role == ROLE_MELEE_DPS || role == ROLE_TANK) ? ITEM_MOD_AGILITY : ITEM_MOD_INTELLECT);
        }
        case CLASS_PRIEST:
        case CLASS_MAGE:
        case CLASS_WARLOCK:
        {
            return ITEM_MOD_INTELLECT;
        }
    }
    return ITEM_MOD_STAMINA;
}

// The weapon for a slot, chosen on what a weapon is for rather than by lot.
//
// Every slot was filled by SelectRandomContainerElement, a uniform pick across everything eligible,
// which for armour is defensible - the primary stat filter has already run and one green chest is
// much like another - and for a weapon is not. Weapon damage is the largest single term in a melee
// character's output and it varies by a factor of two across the greens of any one level band, so
// a warrior's damage was decided by a coin toss it then carried for the rest of the run. The stat
// weights know this perfectly well, valuing weapon dps at fourteen against strength's five, but
// they only ever saw the one item the roll had already produced: OptimizeEquipment rearranges what
// a bot is carrying and cannot conjure the weapon it should have been given.
//
// Not the single best, though. The top few by damage, picked between, so warriors turning up with
// good weapons does not mean every warrior turning up with the same one.
ItemPrototype const* CombatBotBaseAI::SelectWeaponForSlot(
    std::vector<ItemPrototype const*> const& candidates, uint8 slot) const
{
    if (slot != EQUIPMENT_SLOT_MAINHAND && slot != EQUIPMENT_SLOT_OFFHAND)
        return nullptr;

    auto weaponDps = [](ItemPrototype const* pProto) -> float
    {
        if (!pProto || pProto->Class != ITEM_CLASS_WEAPON || pProto->Delay <= 0)
            return 0.0f;

        float damage = 0.0f;
        for (uint32 i = 0; i < MAX_ITEM_PROTO_DAMAGES; ++i)
            damage += (pProto->Damage[i].DamageMin + pProto->Damage[i].DamageMax) * 0.5f;

        return damage / (float(pProto->Delay) / 1000.0f);
    };

    // A rogue's damage runs through Backstab and its openers, and all three of those want a dagger
    // in the hand doing the stabbing. Handing it the highest damage axe in the band is a downgrade
    // dressed as an upgrade: the swing is bigger and Backstab, Ambush and Garrote are all gone.
    bool const wantsDagger = me->GetClass() == CLASS_ROGUE &&
                             slot == EQUIPMENT_SLOT_MAINHAND;

    // A tank that takes a two-hander has nowhere to put a shield, and the slot is filled here
    // before anything gets to notice.
    bool const refuseTwoHand = (m_role == ROLE_TANK) && IsShieldClass(me->GetClass());

    std::vector<ItemPrototype const*> ranked;
    for (ItemPrototype const* pProto : candidates)
    {
        if (weaponDps(pProto) <= 0.0f)
            continue;

        if (refuseTwoHand && pProto->InventoryType == INVTYPE_2HWEAPON)
            continue;

        if (wantsDagger && pProto->SubClass != ITEM_SUBCLASS_WEAPON_DAGGER)
            continue;

        ranked.push_back(pProto);
    }

    // A rogue with no dagger in the band is better off with the best of whatever there is than
    // with nothing in its hand at all.
    if (ranked.empty() && wantsDagger)
    {
        for (ItemPrototype const* pProto : candidates)
            if (weaponDps(pProto) > 0.0f)
                ranked.push_back(pProto);
    }

    if (ranked.empty())
        return nullptr;

    std::sort(ranked.begin(), ranked.end(),
        [&weaponDps](ItemPrototype const* a, ItemPrototype const* b)
        {
            float const da = weaponDps(a);
            float const db = weaponDps(b);
            if (da != db)
                return da > db;

            // Ties settled on id so two bots offered the same choice do not disagree by accident.
            return a->ItemId < b->ItemId;
        });

    // Then quality, among the weapons that are close enough on damage for it to be free.
    //
    // Ranking on weapon damage alone is why a level forty two rogue turns up with no blue in
    // either hand: inside a five level item band a green and a blue dagger have nearly the same
    // damage per second, because that is set by the item level, and everything that actually
    // separates them -- the agility, the stamina, the crit -- is in the stats this never read.
    // So the sort was decided by hundredths of a point of damage and then by item id, and the
    // blue lost on the tie-break.
    //
    // Within a few percent of the best damage on offer they are the same weapon as far as the
    // swing is concerned, and the one carrying the stats is strictly better. Outside that band
    // damage still wins, so this never hands a rogue a pretty dagger that hits for less.
    float const bestDps = weaponDps(ranked.front());
    float const dpsFloor = bestDps * (1.0f - CB_WEAPON_QUALITY_DPS_TOLERANCE);

    std::vector<ItemPrototype const*> contenders;
    for (ItemPrototype const* pProto : ranked)
    {
        if (weaponDps(pProto) < dpsFloor)
            break;

        contenders.push_back(pProto);
    }

    std::stable_sort(contenders.begin(), contenders.end(),
        [](ItemPrototype const* a, ItemPrototype const* b)
        {
            return a->Quality > b->Quality;
        });

    size_t const pool = std::min<size_t>(contenders.size(), CB_WEAPON_TOP_CHOICES);
    return contenders[urand(0, uint32(pool) - 1)];
}

// The same as the weapon choice for every other slot of a member dressed by its weights: how far
// below the best score an item may fall and still be worn, and how many such items one character
// picks between. Wide enough that two priests stop matching, narrow enough that neither is dressed
// badly for it. Measured on the roster at 58: inside 12% only a third of slots had a second item,
// because the runner-up averages 73% of the best, so 12% changed almost nothing.
static constexpr float CB_GEAR_SCORE_TOLERANCE = 0.30f;
static constexpr uint32 CB_GEAR_TOP_CHOICES = 4;

// Of a levelling member's slots, the share that hold a blue rather than a green. Nox, a hand-geared
// level 58 mage, is eight and eight.
static constexpr uint32 CB_GEAR_RARE_SHARE_PERCENT = 50;

// What a max level member is dressed from when it is not asked to be the raid's best geared
// character: the pre-raid set. Blue at most, and item level 64 at most. The five man dungeon blues
// -- Stratholme, Scholomance, the Blackrock Spires, Dire Maul, Blackrock Depths -- cluster at item
// levels 58 to 63, and 64 adds the Timbermaw and Argent Dawn reputation pieces, which the
// reputation check still gates. Past that the blues are Zul'Gurub and the epics are Molten Core,
// Blackwing Lair, Ahn'Qiraj and Naxxramas, which the pool reached unaided because the ceilings
// that hold a levelling member down all lift at max level. Nox, hand geared in exactly this band,
// peaks at item level 63.
static constexpr uint32 CB_PRERAID_MAX_ITEM_LEVEL = 64;

// A number that belongs to one character and one slot, the same on every redress. Salted so that
// separate decisions about the same slot do not move together.
static uint32 CharacterSlotSeed(Player const* pPlayer, uint8 slot, uint32 salt)
{
    uint32 seed = pPlayer->GetGUIDLow() * 2654435761u ^ (uint32(slot) + 1) * 40503u ^ salt * 0x9E3779B9u;
    seed ^= seed >> 15;
    seed *= 2246822519u;
    seed ^= seed >> 13;
    return seed;
}

// How far below the best scoring weapon another may fall and still be carried, for a member
// dressed by its weights. Tighter than the armour tolerance: the weapon is most of a melee
// character's damage, and the fourth best weapon of the band is a real step down where the fourth
// best pair of boots is not.
static constexpr float CB_WEAPON_SCORE_TOLERANCE = 0.10f;

// What a weapon is worth to this character in particular, on top of what is printed on it.
//
// The weights score the item, and the item is the same in every hand. The character is not: an orc
// swings an axe with five more points of skill than anything else, and a warrior with Axe
// Specialization crits with one five percent more often. Ranked on the item alone, a level 58 orc
// with both was handed a 3.7 speed mace with spirit on it, because the swing was slightly bigger,
// over the axes his talents were spent on. All three are auras the character already carries,
// keyed on the weapon's subclass, so they are read from the character rather than from the class.
static void AddWeaponMastery(Player const* pPlayer, ItemPrototype const* pProto, ResolvedStats& stats)
{
    if (pProto->Class != ITEM_CLASS_WEAPON)
        return;

    uint32 const subClassMask = 1u << pProto->SubClass;
    auto fitsWeapon = [subClassMask](Aura const* pAura)
    {
        SpellEntry const* pSpell = pAura->GetSpellProto();
        return pSpell->EquippedItemClass == ITEM_CLASS_WEAPON &&
               (pSpell->EquippedItemSubClassMask & subClassMask);
    };

    for (Aura const* pAura : pPlayer->GetAurasByType(SPELL_AURA_MOD_CRIT_PERCENT))
        if (fitsWeapon(pAura))
            stats.crit += int32(pAura->GetModifier()->m_amount);

    uint32 const skill = pProto->GetProficiencySkill();
    for (AuraType const type : { SPELL_AURA_MOD_SKILL, SPELL_AURA_MOD_SKILL_TALENT })
        for (Aura const* pAura : pPlayer->GetAurasByType(type))
            if (skill && uint32(pAura->GetMiscValue()) == skill)
                stats.weapon_skill += int32(pAura->GetModifier()->m_amount);

    float damagePct = 0.0f;
    for (Aura const* pAura : pPlayer->GetAurasByType(SPELL_AURA_MOD_DAMAGE_PERCENT_DONE))
        if (fitsWeapon(pAura))
            damagePct += pAura->GetModifier()->m_amount;
    stats.avg_hit *= 1.0f + damagePct / 100.0f;
    stats.dps *= 1.0f + damagePct / 100.0f;
    stats.ranged_avg_hit *= 1.0f + damagePct / 100.0f;
    stats.ranged_dps *= 1.0f + damagePct / 100.0f;
}

// The weapon for a member dressed by its weights. SelectWeaponForSlot ranks on damage per second,
// which is the right question for a random bot and the wrong one here: it reads none of the
// strength, crit and hit on the weapon, and nothing of the speed, while the spec's weights value
// all of them, the size of each swing among them, which is what Mortal Strike, Whirlwind and
// Overpower add their damage to. So the same rules about what may be held, then the weights, then
// what the character's own talents and race make of each kind of weapon.
static ItemPrototype const* SelectWeaponByWeights(Player* pPlayer, CombatBotRoles role,
    std::vector<ItemPrototype const*> const& candidates, uint8 slot, StatWeights const& weights)
{
    if (slot != EQUIPMENT_SLOT_MAINHAND && slot != EQUIPMENT_SLOT_OFFHAND)
        return nullptr;

    // Only a dagger spec, whose Backstab and Ambush need one in the main hand. A sword or mace
    // rogue strikes with whatever is there, and a forced dagger is its weakest Sinister Strike.
    bool const wantsDagger = pPlayer->GetClass() == CLASS_ROGUE && slot == EQUIPMENT_SLOT_MAINHAND &&
                             weights.spec.find("dagger") != std::string::npos;
    bool const refuseTwoHand = (role == ROLE_TANK && CombatBotBaseAI::IsShieldClass(pPlayer->GetClass())) ||
                               !pPlayer->GetAurasByType(SPELL_AURA_MOD_OFFHAND_DAMAGE_PCT).empty();

    auto eligible = [&](bool requireDagger)
    {
        std::vector<ItemPrototype const*> out;
        for (ItemPrototype const* pProto : candidates)
        {
            if (pProto->Class != ITEM_CLASS_WEAPON || pProto->Delay <= 0)
                continue;
            if (refuseTwoHand && pProto->InventoryType == INVTYPE_2HWEAPON)
                continue;
            if (requireDagger && pProto->SubClass != ITEM_SUBCLASS_WEAPON_DAGGER)
                continue;
            out.push_back(pProto);
        }
        return out;
    };

    std::vector<ItemPrototype const*> weapons = eligible(wantsDagger);
    if (weapons.empty() && wantsDagger)
        weapons = eligible(false);
    if (weapons.empty())
        return nullptr;

    std::vector<std::pair<float, ItemPrototype const*>> scored;
    scored.reserve(weapons.size());
    for (ItemPrototype const* pProto : weapons)
    {
        ResolvedStats stats = sItemEvaluator.ResolveItem(pProto);
        AddWeaponMastery(pPlayer, pProto, stats);
        scored.emplace_back(sItemEvaluator.Score(stats, weights), pProto);
    }

    std::sort(scored.begin(), scored.end(),
        [](std::pair<float, ItemPrototype const*> const& a, std::pair<float, ItemPrototype const*> const& b)
        {
            if (a.first != b.first)
                return a.first > b.first;
            return a.second->ItemId < b.second->ItemId;
        });

    float const bestScore = scored.front().first;
    size_t contenders = 1;
    if (bestScore > 0.0f)
    {
        float const floor = bestScore * (1.0f - CB_WEAPON_SCORE_TOLERANCE);
        while (contenders < scored.size() && contenders < CB_WEAPON_TOP_CHOICES &&
               scored[contenders].first >= floor)
            ++contenders;
    }

    // Weighted by rank and seeded on the character, as the armour is.
    uint32 ticket = CharacterSlotSeed(pPlayer, slot, 2) % uint32(contenders * (contenders + 1) / 2);
    size_t pick = 0;
    while (ticket >= contenders - pick)
    {
        ticket -= uint32(contenders - pick);
        ++pick;
    }
    ItemPrototype const* pChosen = scored[pick].second;

    auto scoreAt = [&scored](size_t i) { return i < scored.size() ? scored[i].first : 0.0f; };
    auto idAt = [&scored](size_t i) { return i < scored.size() ? scored[i].second->ItemId : 0u; };
    sLog.Out(LOG_BASIC, LOG_LVL_MINIMAL,
             "[BotGear] bot='%s' slot=%u weapon pool=%u contenders=%u top=%u:%.1f,%u:%.1f,%u:%.1f,%u:%.1f picked=%u",
             pPlayer->GetName(), uint32(slot), uint32(scored.size()), uint32(contenders),
             idAt(0), scoreAt(0), idAt(1), scoreAt(1), idAt(2), scoreAt(2), idAt(3), scoreAt(3),
             pChosen->ItemId);
    return pChosen;
}

void CombatBotBaseAI::EquipRandomGearInEmptySlots(StatWeights const* pBestFor, bool topTier)
{
    LearnArmorProficiencies();

    // Weapons as well as armour. Only the roster's load path learned these, so a `.partybot add`
    // warrior knew no bow, gun or crossbow, every ranged candidate failed the skill test below,
    // and its tank went to Drakkisath with nothing to pull with and walked into his room to do it.
    LearnWeaponProficiencies();

    // PvP gear is never chosen for a roster member, because SatisfyItemRequirements grants the
    // honor rank it asks for and a saved character would carry that rank for good.
    bool const onlyPvE = pBestFor || urand(0, 1) != 0;
    uint8 const honorRank = onlyPvE ? 0 : urand(5, 18);

    // Two pools per slot. `itemsPerSlot` is what the bot should wear: the right armour
    // class, the right stat. `fallbackPerSlot` is everything it *can* wear, and exists so
    // that a slot is never left empty while something legal for it is sitting in the pool.
    //
    // A slot that comes up empty is worse than a slot filled imperfectly, and both of the
    // filters below can empty one: the armour-class rule can, at a level where the class's
    // own armour barely exists yet, and the item-level band can, in the gaps where a slot
    // simply has nothing itemised. Neither is a reason to send a tank in bare-chested.
    std::map<uint32 /*slot*/, std::vector<ItemPrototype const*>> itemsPerSlot;
    std::map<uint32 /*slot*/, std::vector<ItemPrototype const*>> fallbackPerSlot;

    // A quest pays out once, and pays out one of its choices. The pool is filtered on whether an
    // item can be had at all, which needs no claims; which quests are spent is only known slot
    // by slot, so that test is made again at the pick. Gear already worn spends its quests first.
    std::set<uint32> const noClaimedQuests;
    std::set<uint32> claimedQuests;
    for (uint8 slot = EQUIPMENT_SLOT_START; slot < EQUIPMENT_SLOT_END; ++slot)
        if (Item* pWorn = me->GetItemByPos(INVENTORY_SLOT_BAG_0, slot))
            if (uint32 const questId = sItemEvaluator.SourceQuestOf(me, pWorn->GetProto(), claimedQuests))
                claimedQuests.insert(questId);

    for (auto const& itr : sObjectMgr.GetItemPrototypeMap())
    {
        ItemPrototype const* pProto = &itr.second;

        // Only items that have already been discovered by someone, or for a member dressed by
        // its weights, anything the world actually hands out.
        if (pBestFor ? !sItemEvaluator.HasSource(pProto->ItemId) : !pProto->Discovered)
            continue;

        // Skip unobtainable items
        if (pProto->HasExtraFlag(ITEM_EXTRA_NOT_OBTAINABLE))
            continue;

        // Only gear and weapons
        if (pProto->Class != ITEM_CLASS_WEAPON && pProto->Class != ITEM_CLASS_ARMOR)
            continue;

        // No tabards and shirts
        if (pProto->InventoryType == INVTYPE_TABARD || pProto->InventoryType == INVTYPE_BODY)
            continue;

        if (pProto->SourceQuestRaces && !(pProto->SourceQuestRaces & me->GetRaceMask()))
            continue;

        if (pProto->SourceQuestClasses && !(pProto->SourceQuestClasses & me->GetClassMask()))
            continue;

        if (pProto->SourceQuestLevel < 0)
        {
            // Avoid higher level items with no level requirement
            if (!pProto->RequiredLevel && pProto->ItemLevel > me->GetLevel())
                continue;
        }
        else
        {
            // Item is from a high level quest
            if (uint32(pProto->SourceQuestLevel) > me->GetLevel())
                continue;
        }

        uint32 const levelDifference = sWorld.getConfig(CONFIG_UINT32_PARTY_BOT_RANDOM_GEAR_LEVEL_DIFFERENCE);
        uint32 const maxLevel = sWorld.getConfig(CONFIG_UINT32_MAX_PLAYER_LEVEL);
        bool const levelling = me->GetLevel() < maxLevel;

        // Avoid low level items. Not when choosing by score: the weights already prefer the newer
        // item wherever it is better, and where it is not -- a blue from ten levels back against
        // the green of today -- the floor was only ever throwing the right answer away.
        if (!pBestFor && (pProto->ItemLevel + levelDifference) < me->GetLevel())
            continue;

        // Avoid high level items, by whatever route they arrived. The two checks above bound the
        // item level of gear that carries no level requirement and is not a quest reward, and
        // nothing else. A quest item is judged solely on the level needed to accept the quest,
        // and SourceQuestLevel holds the lowest such level across every quest that awards it, so
        // a single low entry point leaves an item available for the rest of the game. That is how
        // a level 12 bot ended up wearing Arena Grand Master: an item level 55 trinket, no level
        // requirement, from a quest whose minimum level is zero. The ceiling lifts at max level,
        // where raid gear outruns the character level it is worn at by design.
        if (levelling && pProto->ItemLevel > (me->GetLevel() + levelDifference))
            continue;

        // A member dressed by its weights stops at its own level. The five levels of headroom
        // above are what let a level 58 priest arrive in Scholomance and Stratholme blues of item
        // level 63, which no character of 58 has had the chance to collect.
        if (pBestFor && !topTier && levelling && pProto->ItemLevel > me->GetLevel())
            continue;

        // SatisfyItemRequirements meets a level requirement by granting the level, so a member
        // offered a piece five levels up is promoted to wear it. A character is dressed for the
        // level it is, never levelled to fit what it is given.
        if (pBestFor && pProto->RequiredLevel > me->GetLevel())
            continue;

        // A max level member is a character that has run the dungeons and not yet the raids. The
        // ceilings above and below lift at max level, so without this the pool is every drop in
        // the game and the best scoring piece in each slot is a Naxxramas epic. `top` is the way
        // to ask for that, for the member the raid leans on.
        if (pBestFor && !topTier && !levelling &&
            (pProto->Quality > ITEM_QUALITY_RARE || pProto->ItemLevel > CB_PRERAID_MAX_ITEM_LEVEL))
            continue;

        // Epic stays out while levelling. The primary stat filter below drops every candidate
        // that lacks the class's main stat, and no white item in this client carries one, so the
        // pool is already uncommon and above before anything is rolled. Left without a ceiling
        // the roll lands on rare and epic often enough that a levelling bot barely takes damage
        // from what it is levelling against.
        if (levelling && pProto->Quality > ITEM_QUALITY_RARE)
            continue;

        // Rare is different, and the blanket ban on it was costing real damage. A character that
        // has reached the low forties and is running dungeons has blues in several slots; a bot
        // capped at green does not, and the gap shows up hardest on weapons, where the whole of a
        // melee bot's damage is the weapon it swings. The two settings this reads have been in
        // the distributed config all along with nothing behind them.
        //
        // Weapons take the allowance outright once the level is reached, armour rolls for it.
        // One weapon decides a melee class's damage and the roll is made once per slot, so
        // leaving that to chance means a rogue whose entire contribution turns on a coin flip;
        // armour is spread over a dozen slots, where a percentage produces the intended mix of
        // mostly greens with a few blues rather than a full set of them.
        if (levelling && pProto->Quality == ITEM_QUALITY_RARE)
        {
            if (me->GetLevel() < sWorld.getConfig(CONFIG_UINT32_PARTY_BOT_RANDOM_GEAR_RARE_LEVEL))
                continue;

            // A member dressed by its weights is meant to look like a character that has run the
            // dungeons of its level, which is a set of blues; the roll is for the random bot.
            if (!pBestFor && pProto->Class != ITEM_CLASS_WEAPON &&
                !roll_chance_u(sWorld.getConfig(CONFIG_UINT32_PARTY_BOT_RANDOM_GEAR_RARE_CHANCE)))
                continue;
        }

        if (me->CanUseItem(pProto, onlyPvE) != EQUIP_ERR_OK)
            continue;

        if (pProto->RequiredHonorRank > honorRank)
            continue;

        if (pProto->RequiredReputationFaction && uint32(me->GetReputationRank(pProto->RequiredReputationFaction)) < pProto->RequiredReputationRank)
            continue;

        // Cosmetic armour is never worn by anybody, healers included. A dress is an
        // INVTYPE_ROBE with no armour class, no armour and no stats, and it was only ever a
        // candidate because the test it used to face compared proficiency skills and a
        // cosmetic piece has none to compare.
        if (ItemEvaluator::IsCosmeticArmor(pProto))
            continue;

        if (uint8 const setClass = ItemEvaluator::ItemSetClass(pProto->ItemSet))
            if (setClass != me->GetClass())
                continue;

        if (!sItemEvaluator.CanObtain(me, pProto, noClaimedQuests))
            continue;

        // The wrong armour class does not disqualify an item here, it demotes it. Refusing it
        // outright is what put a level 40 warrior in an empty chest slot: its highest
        // proficiency is plate, plate at that level is three statless breastplates, and the
        // primary stat filter then had nothing to keep.
        //
        // Healers are held to it as well. Exempting them is what dressed a restoration shaman
        // in cloth from head to foot, and a healer of a mail class has mail with intellect on
        // it at every level that has mail at all.
        bool const preferred = ItemEvaluator::IsUsableArmorClass(me, pProto);

        if (uint32 skill = pProto->GetProficiencySkill())
        {
            // Fist weapons use unarmed skill calculations, but we must query fist weapon skill presence to use this item
            if (pProto->SubClass == ITEM_SUBCLASS_WEAPON_FIST)
                skill = SKILL_FIST_WEAPONS;
            if (!me->GetSkillValue(skill))
                continue;
        }

        uint8 slots[4];
        pProto->GetAllowedEquipSlots(slots, me->GetClass(), me->CanDualWield());

        for (uint8 slot : slots)
        {
            if (slot >= EQUIPMENT_SLOT_START && slot < EQUIPMENT_SLOT_END &&
                !me->GetItemByPos(INVENTORY_SLOT_BAG_0, slot))
            {
                // Offhand checks
                if (slot == EQUIPMENT_SLOT_OFFHAND)
                {
                    // Only allow shield in offhand for tanks
                    if (pProto->InventoryType != INVTYPE_SHIELD &&
                        m_role == ROLE_TANK && IsShieldClass(me->GetClass()))
                        continue;

                    // Only equip holdables on mana users
                    if (pProto->InventoryType == INVTYPE_HOLDABLE &&
                        m_role != ROLE_HEALER && m_role != ROLE_RANGE_DPS)
                        continue;
                }

                if (preferred)
                    itemsPerSlot[slot].push_back(pProto);
                fallbackPerSlot[slot].push_back(pProto);

                // Unique item
                if (pProto->MaxCount == 1)
                    break;
            }
        }
    }

    // 1. Remove items that don't have our primary stat from the list
    // 2. Remove non-pvp items if we have a pvp item available
    //
    // Run over both pools, because the fallback is picked from directly when the preferred
    // pool comes up empty and a fallback chosen without these two passes would be a random
    // green rather than the best of what is left.
    uint32 const primaryStat = GetPrimaryItemStatForClassAndRole(me->GetClass(), m_role);
    auto narrowPool = [primaryStat](std::vector<ItemPrototype const*>& pool)
    {
        bool hasPrimaryStatItem = false;

        for (auto const& pItem : pool)
        {
            for (auto const& stat : pItem->ItemStat)
            {
                if (stat.ItemStatType == primaryStat && stat.ItemStatValue > 0)
                {
                    hasPrimaryStatItem = true;
                    break;
                }
            }

            if (hasPrimaryStatItem)
                break;
        }

        if (hasPrimaryStatItem)
        {
            pool.erase(std::remove_if(pool.begin(), pool.end(),
            [primaryStat](ItemPrototype const* & pItem)
            {
                bool itemHasPrimaryStat = false;
                for (auto const& stat : pItem->ItemStat)
                {
                    if (stat.ItemStatType == primaryStat && stat.ItemStatValue > 0)
                    {
                        itemHasPrimaryStat = true;
                        break;
                    }
                }

                return !itemHasPrimaryStat;
            }),
                pool.end());
        }

        bool hasPvpItem = false;

        for (auto const& pItem : pool)
        {
            if (pItem->RequiredHonorRank)
            {
                hasPvpItem = true;
                break;
            }
        }

        if (hasPvpItem)
        {
            pool.erase(std::remove_if(pool.begin(), pool.end(),
                [](ItemPrototype const* & pItem)
            {
                return pItem->RequiredHonorRank == 0;
            }),
                pool.end());
        }
    };

    for (auto& itr : itemsPerSlot)
        narrowPool(itr.second);
    for (auto& itr : fallbackPerSlot)
        narrowPool(itr.second);

    // Walked over the fallback pool, which holds every slot the preferred pool holds and the
    // ones it had to give up on, so a slot that the armour-class rule or the level band
    // emptied is still reached and still filled.
    for (auto const& itr : fallbackPerSlot)
    {
        uint8 const slot = itr.first;

        // Don't equip offhand if using 2 handed weapon
        if (slot == EQUIPMENT_SLOT_OFFHAND)
        {
            if (Item* pMainHandItem = me->GetItemByPos(INVENTORY_SLOT_BAG_0, EQUIPMENT_SLOT_MAINHAND))
                if (pMainHandItem->GetProto()->InventoryType == INVTYPE_2HWEAPON)
                    continue;
        }

        // What is still open to this slot once the earlier slots have been filled. Nothing the
        // character already owns: none of these items is marked unique, and a second copy of a
        // quest ring is a second run of a quest that only pays out once. Nothing from a quest
        // an earlier pick has spent.
        auto stillAvailable = [this, &claimedQuests](std::vector<ItemPrototype const*> const& from)
        {
            std::vector<ItemPrototype const*> open;
            for (ItemPrototype const* pCandidate : from)
                if (!me->HasItemCount(pCandidate->ItemId, 1, true) &&
                    sItemEvaluator.CanObtain(me, pCandidate, claimedQuests))
                    open.push_back(pCandidate);
            return open;
        };

        auto const preferredItr = itemsPerSlot.find(slot);
        std::vector<ItemPrototype const*> pool;
        if (preferredItr != itemsPerSlot.end())
            pool = stillAvailable(preferredItr->second);
        bool const havePreferred = !pool.empty();
        if (!havePreferred)
            pool = stillAvailable(itr.second);

        if (pool.empty())
            continue;

        // A levelling character has blues in some slots and greens in the rest, and which is which
        // is its own history. Decided per slot on the guid, so it holds across a redress, and only
        // where a green exists to take the slot instead.
        // A melee character's weapon is most of its damage, and the one piece of gear it will have
        // gone out of its way for. So its weapon slots are blue wherever a blue exists, and never
        // left to the coin that decides the rest. Shields are armour and stay with the coin.
        bool weaponTakesRare = false;
        if (pBestFor && (m_role == ROLE_MELEE_DPS || m_role == ROLE_TANK) &&
            (slot == EQUIPMENT_SLOT_MAINHAND || slot == EQUIPMENT_SLOT_OFFHAND))
        {
            std::vector<ItemPrototype const*> rares;
            for (ItemPrototype const* pCandidate : pool)
                if (pCandidate->Class == ITEM_CLASS_WEAPON && pCandidate->Quality >= ITEM_QUALITY_RARE)
                    rares.push_back(pCandidate);
            if (!rares.empty())
            {
                pool.swap(rares);
                weaponTakesRare = true;
            }
        }

        bool const levellingMember = pBestFor && !topTier &&
            me->GetLevel() < sWorld.getConfig(CONFIG_UINT32_MAX_PLAYER_LEVEL);
        if (levellingMember && !weaponTakesRare &&
            CharacterSlotSeed(me, slot, 1) % 100 >= CB_GEAR_RARE_SHARE_PERCENT)
        {
            std::vector<ItemPrototype const*> greens;
            for (ItemPrototype const* pCandidate : pool)
                if (pCandidate->Quality <= ITEM_QUALITY_UNCOMMON)
                    greens.push_back(pCandidate);
            if (!greens.empty())
                pool.swap(greens);
        }

        // A caster's weapon is a stat stick, and ranking by swing damage would hand a priest the
        // hardest hitting mace in the band. The weights know what it is for.
        bool const casterWeapon = pBestFor && (m_role == ROLE_HEALER ||
            (m_role == ROLE_RANGE_DPS && me->GetClass() != CLASS_HUNTER));

        ItemPrototype const* pProto = nullptr;
        if (pBestFor && (m_role == ROLE_MELEE_DPS || m_role == ROLE_TANK))
            pProto = SelectWeaponByWeights(me, m_role, pool, slot, *pBestFor);
        else if (!casterWeapon)
            pProto = SelectWeaponForSlot(pool, slot);
        // Not the single best, but one of the few that are nearly as good, chosen by the character
        // rather than by lot. Taking the best outright made every priest a copy of every other
        // priest, slot for slot, which no guild has ever looked like: real characters got there by
        // different dungeons and different luck. Seeded on the guid, so two characters of a spec
        // differ while one character redressed twice comes out the same.
        if (!pProto && pBestFor)
        {
            std::vector<std::pair<float, ItemPrototype const*>> scored;
            scored.reserve(pool.size());
            for (ItemPrototype const* pCandidate : pool)
                scored.emplace_back(sItemEvaluator.UpgradeDelta(me, pCandidate, nullptr, *pBestFor), pCandidate);

            std::sort(scored.begin(), scored.end(),
                [](std::pair<float, ItemPrototype const*> const& a, std::pair<float, ItemPrototype const*> const& b)
                {
                    if (a.first != b.first)
                        return a.first > b.first;
                    return a.second->ItemId < b.second->ItemId;
                });

            float const bestScore = scored.front().first;
            size_t contenders = 1;
            if (bestScore > 0.0f && !topTier)
            {
                float const floor = bestScore * (1.0f - CB_GEAR_SCORE_TOLERANCE);
                while (contenders < scored.size() && contenders < CB_GEAR_TOP_CHOICES &&
                       scored[contenders].first >= floor)
                    ++contenders;
            }

            // Weighted by rank, so the best is still the likeliest piece and the fourth the least.
            uint32 ticket = CharacterSlotSeed(me, slot, 0) % uint32(contenders * (contenders + 1) / 2);
            size_t pick = 0;
            while (ticket >= contenders - pick)
            {
                ticket -= uint32(contenders - pick);
                ++pick;
            }
            pProto = scored[pick].second;

            auto scoreAt = [&scored](size_t i) { return i < scored.size() ? scored[i].first : 0.0f; };
            sLog.Out(LOG_BASIC, LOG_LVL_MINIMAL,
                     "[BotGear] bot='%s' slot=%u pool=%u contenders=%u top=%.1f,%.1f,%.1f,%.1f picked=%u",
                     me->GetName(), uint32(slot), uint32(scored.size()), uint32(contenders),
                     scoreAt(0), scoreAt(1), scoreAt(2), scoreAt(3), pProto->ItemId);
        }
        if (!pProto)
            pProto = SelectRandomContainerElement(pool);
        if (!pProto)
            continue;

        if (!havePreferred && IsCombatLogged())
        {
            sLog.Out(LOG_BASIC, LOG_LVL_MINIMAL,
                     "[BotCombat] gear bot='%s' slot=%u had nothing of its own armour class in "
                     "band, taking '%s' (%u) rather than leaving the slot empty",
                     me->GetName(), uint32(slot), pProto->Name1, pProto->ItemId);
        }

        if (uint32 const questId = sItemEvaluator.SourceQuestOf(me, pProto, claimedQuests))
            claimedQuests.insert(questId);

        me->SatisfyItemRequirements(pProto);
        me->StoreNewItemInBestSlots(pProto->ItemId, 1);
    }
}

void CombatBotBaseAI::AutoEquipGear(uint32 option)
{
    switch (option)
    {
        case PLAYER_BOT_AUTO_EQUIP_STARTING_GEAR:
            me->AddStartingItems();
            break;
        case PLAYER_BOT_AUTO_EQUIP_RANDOM_GEAR:
            EquipRandomGearInEmptySlots();
            break;
        case PLAYER_BOT_AUTO_EQUIP_PREMADE_GEAR:
            EquipPremadeGearTemplate();
            break;
    }

    UpdateVisualHonorRankBasedOnItems();
}

// Mirrors CanTryToCastSpell's checks, in its order, and names the one that said no.
// Kept next to it deliberately: if that function grows a gate, this one is wrong until it
// grows the same gate, and the log quietly starts reporting "ok" for a refused spell.
char const* CombatBotBaseAI::DescribeCastRefusal(Unit const* pTarget, SpellEntry const* pSpellEntry) const
{
    if (!pSpellEntry || !pTarget)
        return "no_spell";

    if (m_preventCasting)
        return "prevented";

    if (!me->IsSpellReady(pSpellEntry))
        return "cooldown";

    if (me->HasGCD(pSpellEntry))
        return "gcd";

    if (pSpellEntry->TargetAuraState &&
       !pTarget->HasAuraState(AuraState(pSpellEntry->TargetAuraState)))
        return "target_aurastate";

    if (pSpellEntry->CasterAuraState &&
       !me->HasAuraState(AuraState(pSpellEntry->CasterAuraState)))
        return "caster_aurastate";

    uint32 const powerCost = Spell::CalculatePowerCost(pSpellEntry, me);
    Powers const powerType = Powers(pSpellEntry->powerType);

    if (powerType == POWER_HEALTH)
        return (me->GetHealth() <= powerCost) ? "health_cost" : "ok";

    if (me->GetPower(powerType) < powerCost)
        return "power";

    return "ok";
}

bool CombatBotBaseAI::RefuseCast(SpellEntry const* pSpell, char const* reason) const
{
    // A spell on cooldown is the rotation working, and it outnumbered every other reason in the
    // first fights recorded, pushing the useful ones out of the line.
    if (!strcmp(reason, "cooldown"))
        return false;
    if (m_tickSkips.size() < 6)
    {
        bool seen = false;
        for (auto const& skip : m_tickSkips)
            seen = seen || skip.first == pSpell;
        if (!seen)
            m_tickSkips.emplace_back(pSpell, reason);
    }
    if (m_ledger.active)
    {
        char key[96];
        snprintf(key, sizeof(key), "%s:%s", pSpell->SpellName[0].c_str(), reason);
        ++m_ledger.skips[key];
    }
    return false;
}

std::string CombatBotBaseAI::TakeTickSkips() const
{
    std::string out;
    for (auto const& skip : m_tickSkips)
    {
        if (!out.empty())
            out += ',';
        out += skip.first->SpellName[0];
        out += ':';
        out += skip.second;
    }
    m_tickSkips.clear();
    return out;
}

void CombatBotBaseAI::NoteTactic(char const* rule, Unit const* pTarget) const
{
    if (!m_ledger.active || !pTarget)
        return;
    uint32& count = m_ledger.tactics[std::make_pair(rule, pTarget->GetEntry())];
    // Named once per rule and creature per fight; the fightsum line carries the count.
    if (count++ == 0 && IsCombatLogged())
        sLog.Out(LOG_BASIC, LOG_LVL_MINIMAL,
                 "[BotCombat] tactic bot='%s' role=%s rule=%s target='%s' entry=%u",
                 me->GetName(), GetRoleName(m_role), rule, pTarget->GetName(), pTarget->GetEntry());
}

char const* CombatBotBaseAI::DescribeCurrentPath(float& shortBy) const
{
    shortBy = 0.0f;
    float x, y, z;
    if (me->GetMotionMaster()->GetCurrentMovementGeneratorType() != POINT_MOTION_TYPE ||
        !me->GetMotionMaster()->GetDestination(x, y, z))
        return "-";

    PathInfo path(me);
    path.calculate(x, y, z, false);
    uint32 const type = path.getPathType();
    float ex, ey, ez;
    path.getActualEndPosition(ex, ey, ez);
    shortBy = std::sqrt((ex - x) * (ex - x) + (ey - y) * (ey - y) + (ez - z) * (ez - z));
    if (type & PATHFIND_NOPATH)
        return "nopath";
    if (type & PATHFIND_INCOMPLETE)
        return "incomplete";
    if (type & PATHFIND_SHORTCUT)
        return "shortcut";
    if (type & PATHFIND_NOT_USING_PATH)
        return "nomesh";
    return "normal";
}

bool CombatBotBaseAI::CanTryToCastSpell(Unit const* pTarget, SpellEntry const* pSpellEntry) const
{
    if (m_preventCasting)
        return false;

    if (!me->IsSpellReady(pSpellEntry))
        return RefuseCast(pSpellEntry, "cooldown");

    if (me->HasGCD(pSpellEntry))
        return false;

    // An immune target is a refusal that never changes, so offering the spell again next tick
    // is the same wasted global cooldown over and over. The rotations already know this in
    // prose - the rogue's finisher list carries a note that bosses are immune to Kidney Shot -
    // but nothing acted on it, so the cast went out, cost its resource, and did nothing.
    // Creature overrides this with the mechanic, school and effect immunities from
    // creature_template, which is where boss immunities actually live.
    if (pTarget != me && pTarget->IsImmuneToSpell(pSpellEntry, false))
        return RefuseCast(pSpellEntry, "immune");

    // Nor into a reflection. Majordomo puts Magic Reflection (20619, SPELL_AURA_REFLECT_SPELLS 50)
    // on all eight of his adds for ten seconds every thirty, and a Frostbolt or Shadow Bolt sent
    // into it comes back on the caster half the time. Melee, Shoot and heals are unaffected.
    if (pTarget != me && pTarget->GetTotalAuraModifier(SPELL_AURA_REFLECT_SPELLS) >= 25 &&
        pSpellEntry->IsReflectableSpell(me, pTarget))
        return RefuseCast(pSpellEntry, "reflect");

    if (pSpellEntry->TargetAuraState &&
       !pTarget->HasAuraState(AuraState(pSpellEntry->TargetAuraState)))
        return RefuseCast(pSpellEntry, "targetstate");

    if (pSpellEntry->CasterAuraState &&
        !me->HasAuraState(AuraState(pSpellEntry->CasterAuraState)))
        return RefuseCast(pSpellEntry, "casterstate");

    uint32 const powerCost = Spell::CalculatePowerCost(pSpellEntry, me);
    Powers const powerType = Powers(pSpellEntry->powerType);

    if (powerType == POWER_HEALTH)
    {
        if (me->GetHealth() <= powerCost)
            return RefuseCast(pSpellEntry, "health");
        return true;
    }

    // Requirements that cannot become true by trying again, checked here rather than discovered
    // in CheckCast. A rotation is a list, a refused spell falls through to the next entry, and a
    // spell refused for a reason that never changes is offered again on every tick for the whole
    // instance. Two of these were live in the Molten Core captures, both of them a hundred
    // percent failure rate and both invisible as anything but noise in the log:
    //
    //   Backstab needs a dagger in the main hand, and the rogues are a swords build. Thirty
    //   eight attempts, thirty eight refusals with SPELL_FAILED_EQUIPPED_ITEM_CLASS_MAINHAND,
    //   and the energy spent on nothing because the rotation had already decided this was the
    //   ability worth spending on.
    //
    //   Nature's Grasp is outdoors only and Molten Core is a cave. One druid produced two
    //   hundred and thirty nine refusals in under a minute -- several a second, every one
    //   written to the log -- and the flood buried everything else that run was capturing.
    if (!me->HasItemFitToSpellReqirements(pSpellEntry))
        return RefuseCast(pSpellEntry, "item");

    // Guarded the same way Spell::CheckCast guards it, so the two cannot disagree about a
    // server with the indoor check switched off.
    if ((pSpellEntry->Attributes & (SPELL_ATTR_ONLY_OUTDOORS | SPELL_ATTR_ONLY_INDOORS)) &&
        !me->IsGameMaster() &&
        sWorld.getConfig(CONFIG_BOOL_VMAP_INDOOR_CHECK) &&
        VMAP::VMapFactory::createOrGetVMapManager()->isLineOfSightCalcEnabled())
    {
        bool const outdoors = me->GetTerrain()->IsOutdoors(
            me->GetPositionX(), me->GetPositionY(), me->GetPositionZ());

        if ((pSpellEntry->Attributes & SPELL_ATTR_ONLY_OUTDOORS) && !outdoors)
            return RefuseCast(pSpellEntry, "indoors");

        if ((pSpellEntry->Attributes & SPELL_ATTR_ONLY_INDOORS) && outdoors)
            return RefuseCast(pSpellEntry, "outdoors");
    }

    if (me->GetPower(powerType) < powerCost)
        return RefuseCast(pSpellEntry, "power");

    if (pTarget->IsImmuneToSpell(pSpellEntry, false))
        return RefuseCast(pSpellEntry, "immune");

    // What the target is, rather than what it resists.
    //
    // TargetCreatureType is a targeting restriction and not an immunity, so IsImmuneToSpell above
    // never looks at it, and until now nothing else did either outside four hand-guarded crowd
    // control sites. Shackle Undead was attempted 176 times in one Wailing Caverns run and failed
    // 176 times, there being no undead in the instance, and Sap and Banish were not even among the
    // four that were guarded. Every heal, buff, dispel and resurrection a bot casts carries a mask
    // of zero, so this only ever refuses the spells that genuinely have a species in mind.
    if (uint32 const allowedTypes = pSpellEntry->TargetCreatureType)
    {
        if (!(pTarget->GetCreatureTypeMask() & allowedTypes))
            return RefuseCast(pSpellEntry, "creaturetype");
    }

    // Per-effect immunity, which is where taunt immunity lives.
    //
    // A taunt is nothing but its effect, so a creature flagged CREATURE_IMMUNITY_TAUNT is not
    // immune to the spell by school or by mechanic and the check above waves it through: the tank
    // spends the cooldown, the log records a successful cast, and the mob does not turn. The same
    // holds for the stat and cast-speed immunities, and for any mechanic carried on the effect
    // rather than on the spell.
    //
    // Refused only when every effect the spell has is blocked, so a nuke that also applies a
    // debuff the target ignores is still cast for the nuke.
    if (pTarget->ToCreature())
    {
        bool hasAnyEffect = false;
        bool anyEffectLands = false;

        for (uint32 i = 0; i < MAX_SPELL_EFFECTS; ++i)
        {
            if (!pSpellEntry->Effect[i])
                continue;

            hasAnyEffect = true;

            if (!pTarget->IsImmuneToSpellEffect(pSpellEntry, SpellEffectIndex(i), false))
            {
                anyEffectLands = true;
                break;
            }
        }

        if (hasAnyEffect && !anyEffectLands)
            return RefuseCast(pSpellEntry, "effectimmune");
    }

    if (pSpellEntry->GetErrorAtShapeshiftedCast(me->GetShapeshiftForm()) != SPELL_CAST_OK)
        return RefuseCast(pSpellEntry, "form");

    // An aura already on the target used to end the matter outright, and that one line was the
    // single largest cap on bot damage in the file. It has no notion of duration and none of
    // stacks, so every damage over time effect had to fall off completely before it could be cast
    // again - and then only be noticed on some later tick - and Sunder Armor stopped dead at one
    // stack when five is the entire point of it. The same held for Serpent Sting, Corruption,
    // Immolate, Curse of Agony and every self buff the bot lets lapse before renewing.
    //
    // Three cases, in order.
    //
    // Ahead of all of them: a spell whose damage lands the moment it is cast, and whose aura is a
    // side effect rather than the reason to cast it. Frostbolt is the example that matters. Its
    // slow is incidental, its damage is the mage's entire job, and the duration rule below was
    // reading that slow as though it were a damage over time effect - so a frost mage was refused
    // its own main nuke for the five to nine seconds the slow was up and fell through to fire.
    // Measured on a level 35 frost bot: twenty one Fireballs, fourteen Fire Blasts and thirteen
    // Scorches against twelve Frostbolts, one or two per fresh mob and then none until the next.
    //
    // A periodic effect disqualifies the exemption, because that is the case the duration rule is
    // for: Immolate deals damage on impact and then ticks, and recasting it early does throw away
    // ticks already paid for.
    bool const isPeriodic = pSpellEntry->HasAura(SPELL_AURA_PERIODIC_DAMAGE) ||
                            pSpellEntry->HasAura(SPELL_AURA_PERIODIC_LEECH);

    bool const isDirectDamage = pSpellEntry->HasEffect(SPELL_EFFECT_SCHOOL_DAMAGE) ||
                                pSpellEntry->HasEffect(SPELL_EFFECT_WEAPON_DAMAGE) ||
                                pSpellEntry->HasEffect(SPELL_EFFECT_WEAPON_DAMAGE_NOSCHOOL) ||
                                pSpellEntry->HasEffect(SPELL_EFFECT_NORMALIZED_WEAPON_DMG);

    if (pSpellEntry->IsSpellAppliesAura() && !(isDirectDamage && !isPeriodic))
    {
        if (SpellAuraHolder* pHolder = pTarget->GetSpellAuraHolder(pSpellEntry->Id))
        {
            uint32 const maxStacks = pSpellEntry->GetStackAmount();
            int32 const duration = pHolder->GetAuraDuration();

            // A stacking debuff that carries no damage of its own is Sunder Armor and its like:
            // what it buys is the group's melee damage while it climbs, and the bot's own threat
            // every time it lands including at full stacks, which is what the tank's rotation
            // already says it wants from it. Nothing is thrown away by recasting one, because
            // there are no remaining ticks to throw away.
            //
            // A stacking effect that does tick - Deadly Poison - is not in that class and falls
            // through to the duration rule below once its stack is full, because recasting it
            // early does discard ticks already paid for.
            if (maxStacks > 1 && !isPeriodic)
            {
                // fall through and cast
            }
            // Room left on the stack.
            else if (maxStacks > 1 && pHolder->GetStackAmount() < maxStacks)
            {
                // fall through and cast
            }
            // A permanent aura is never worth recasting. Duration is reported as -1 for those,
            // and reapplying one costs a global cooldown for nothing at all.
            else if (duration < 0)
                return false;
            // About to expire, so renewing it now costs at most the tail of one tick and saves
            // the gap that would otherwise open between it dropping and the bot noticing.
            // Deliberately not earlier than that: refreshing a fresh dot throws away everything
            // already paid for, which is the opposite mistake and just as expensive.
            else if (uint32(duration) > CB_AURA_REFRESH_WINDOW_MS)
                return false;
        }
    }

    // Asked of the spell, which knows the three range indices that do not mean what the number in
    // the range store says. Reading maxRange straight, as this did, is right for the ordinary case
    // and wrong for exactly the abilities a tank lives on: warrior Taunt carries rangeIndex 2,
    // SPELL_RANGE_IDX_COMBAT, which is not a distance at all but a request for the dynamic melee
    // reach between those two units, and the same is true of Sunder Armor, Revenge and Heroic
    // Strike. Comparing against the store's nominal figure for that index is more permissive than
    // the check the cast itself will make, so the bot cleared its own test and then failed the real
    // one: four Taunts in half an hour died with SPELL_FAILED_OUT_OF_RANGE, each one a tank
    // standing still doing nothing on the tick it had just lost its target.
    if (me != pTarget && pSpellEntry->EffectImplicitTargetA[0] != TARGET_UNIT_CASTER)
    {
        if (!pSpellEntry->IsTargetInRange(me, pTarget))
            return false;
    }

    return true;
}

char const* CombatBotBaseAI::GetRoleName(CombatBotRoles role)
{
    switch (role)
    {
        case ROLE_TANK:      return "tank";
        case ROLE_HEALER:    return "healer";
        case ROLE_MELEE_DPS: return "melee";
        case ROLE_RANGE_DPS: return "ranged";
        default:             return "none";
    }
}

bool CombatBotBaseAI::IsCombatLogged() const
{
    if (!sWorld.getConfig(CONFIG_BOOL_PARTY_BOT_COMBAT_LOG))
        return false;

    // Every role, having started as tank and healer only. Narrowing it kept the lines readable
    // while those two were the question, and then made the next question unanswerable: asked why
    // the group's damage was low, the log had nothing at all to say about the bots dealing it.
    return GetRole() != ROLE_INVALID;
}

void CombatBotBaseAI::LogCombatCast(Unit const* pTarget, SpellEntry const* pSpellEntry, SpellCastResult result) const
{
    if (!me || !pTarget || !pSpellEntry)
        return;

    // Rage and energy are held at ten times the number the client shows, and a log read against
    // a rotation's rage costs is worthless in the wrong unit.
    Powers const powerType = me->GetPowerType();
    uint32 power = me->GetPower(powerType);
    if (powerType == POWER_RAGE || powerType == POWER_ENERGY)
        power /= 10;

    sLog.Out(LOG_BASIC, LOG_LVL_MINIMAL,
             "[BotCombat] cast bot='%s' role=%s lvl=%u hp=%.0f pw=%u target='%s' thp=%.0f "
             "spell='%s'(%u) result=%s(%u)",
             me->GetName(), GetRoleName(GetRole()), me->GetLevel(),
             me->GetHealthPercent(), power,
             pTarget->GetName(), pTarget->GetHealthPercent(),
             pSpellEntry->SpellName[0].c_str(), pSpellEntry->Id,
             result == SPELL_CAST_OK ? "ok" : "fail", uint32(result));
}

SpellCastResult CombatBotBaseAI::DoCastSpell(Unit* pTarget, SpellEntry const* pSpellEntry)
{
    if (m_preventCasting)
        return SPELL_FAILED_DONT_REPORT;

    // SetFacingToObject gives up immediately on a unit that is moving, and a tank taking a
    // target back is moving almost by definition, because the run to the new mob is the whole
    // of what taking it back looks like. So nothing turned, the arc check inside the cast
    // rejected it, and Taunt and Sunder Armor failed with SPELL_FAILED_UNIT_NOT_INFRONT during
    // exactly the seconds the group had lost the target and needed them.
    //
    // Setting the orientation outright is the way out for a bot: there is no client sending it
    // a facing to respect, and the movespline SetFacingToObject would launch is both unwanted
    // mid-chase and the reason it refuses in the first place.
    //
    // It has to be set on both paths, which it was not, and the path it was missing from is the
    // one a stationary caster takes every cast. SetFacingToObject writes the new angle into
    // m_movementInfo and leaves m_position alone, and it is m_position that HasInArc reads, so
    // the branch that looked like it turned the bot turned only the copy the client is told
    // about. Casts kept failing with SPELL_FAILED_UNIT_NOT_INFRONT after the turn: seventy eight
    // of them in one Wailing Caverns run, every one from a bot standing still.
    //
    // So face for the client's benefit where that is allowed, and set the orientation for the
    // arc check's benefit always. Only when the bot really is not facing the target, so a bot
    // already running at its target is left alone.
    if (me != pTarget && !me->HasInArc(pTarget))
    {
        me->SetFacingToObject(pTarget);
        me->SetOrientation(me->GetAngle(pTarget));
        me->SendHeartBeat();
    }

    if (me->IsMounted())
        me->RemoveSpellsCausingAura(SPELL_AURA_MOUNTED);

    me->SetTargetGuid(pTarget->GetObjectGuid());
    auto result = me->CastSpell(pTarget, pSpellEntry, false);

    // Every ability a bot uses arrives here, so this one line is the whole rotation, in order,
    // with the reason for anything that did not land. Recorded after the cast so that the
    // failure code is the real one rather than a guess at which gate would have stopped it.
    if (IsCombatLogged())
        LogCombatCast(pTarget, pSpellEntry, result);

    if (m_ledger.active && result != SPELL_FAILED_DONT_REPORT)
    {
        char key[96];
        if (result == SPELL_CAST_OK)
            snprintf(key, sizeof(key), "%s ok", pSpellEntry->SpellName[0].c_str());
        else
            snprintf(key, sizeof(key), "%s fail(%u)", pSpellEntry->SpellName[0].c_str(), uint32(result));
        ++m_ledger.casts[key];
    }

    if ((result == SPELL_FAILED_MOVING ||
        result == SPELL_CAST_OK) &&
        (pSpellEntry->GetCastTime(me) > 0) &&
        (me->IsMoving() || !me->IsStopped()))
        me->StopMoving();

    if ((result == SPELL_FAILED_NEED_AMMO_POUCH ||
        result == SPELL_FAILED_ITEM_NOT_READY) &&
        pSpellEntry->Reagent[0])
    {
        // Whatever was in the first backpack slot used to be destroyed here to make room,
        // unread and unconditionally. It fires on a cast failure, which is to say during
        // exactly the moments when nobody is looking at inventories, and a bot that keeps
        // what it earns cannot afford it. A reagent that will not fit is now simply a
        // reagent that will not fit.
        AddItemToInventory(pSpellEntry->Reagent[0]);
    }

    return result;
}

// Answers whether the item is actually in the bags now. It used to return nothing, and full
// bags were a silent no-op that every caller treated as success. AddHunterAmmo was the worst
// of them: it emptied a backpack slot, failed to store the ammo, set the ammo field anyway,
// and then failed every shot, which brought it straight back here to empty the next slot.
bool CombatBotBaseAI::AddItemToInventory(uint32 itemId, uint32 count)
{
    ItemPosCountVec dest;
    uint8 msg = me->CanStoreNewItem(NULL_BAG, NULL_SLOT, dest, itemId, count);
    if (msg != EQUIP_ERR_OK)
        return false;

    Item* pItem = me->StoreNewItem(dest, itemId, true, Item::GenerateItemRandomPropertyId(itemId));
    if (!pItem)
        return false;

    pItem->SetCount(count);
    return true;
}

// Permanent enchants on everything worn that takes one.
//
// Written straight into the item's permanent enchantment slot rather than applied by casting an
// enchanting spell, so there is no enchanter, no skill requirement, no reagent and no item level
// check. Idempotent: a slot that already carries a permanent enchant is left alone, so this can be
// called again after any gear change without stripping or stacking anything.
void CombatBotBaseAI::ApplyProvisionEnchants()
{
    uint32 const level = me->GetLevel();

    auto enchantSlot = [&](uint8 slot, uint32 enchantId)
    {
        if (!enchantId)
            return;

        Item* pItem = me->GetItemByPos(INVENTORY_SLOT_BAG_0, slot);
        if (!pItem || pItem->GetEnchantmentId(PERM_ENCHANTMENT_SLOT))
            return;

        me->ApplyEnchantment(pItem, PERM_ENCHANTMENT_SLOT, false);
        pItem->SetEnchantment(PERM_ENCHANTMENT_SLOT, enchantId, 0, 0);
        me->ApplyEnchantment(pItem, PERM_ENCHANTMENT_SLOT, true);
    };

    // Weapons. Which enchant a weapon wants depends on whether it is being swung or cast with,
    // and that is a question about the bot rather than about the item: a shaman's mace and a
    // priest's mace are the same item put to opposite uses.
    bool const casterWeapon = (m_role == ROLE_HEALER) ||
                              (m_role == ROLE_RANGE_DPS && !IsMeleeWeaponClass(me->GetClass()));

    for (uint8 slot : { EQUIPMENT_SLOT_MAINHAND, EQUIPMENT_SLOT_OFFHAND })
    {
        Item* pWeapon = me->GetItemByPos(INVENTORY_SLOT_BAG_0, slot);
        if (!pWeapon || !pWeapon->GetProto())
            continue;

        ItemPrototype const* pProto = pWeapon->GetProto();

        // A shield in the off hand is armour and wants the shield enchant, not a weapon one.
        if (pProto->Class == ITEM_CLASS_ARMOR)
        {
            if (pProto->SubClass == ITEM_SUBCLASS_ARMOR_SHIELD)
                enchantSlot(slot, GetBotArmorEnchant(EQUIPMENT_SLOT_OFFHAND, me->GetClass(), m_role, level));
            continue;
        }

        if (pProto->Class != ITEM_CLASS_WEAPON)
            continue;

        // A caster weapon enchant is the two-hand intellect one, so only put it on a two-hander.
        bool const twoHand = pProto->InventoryType == INVTYPE_2HWEAPON;
        if (casterWeapon && !twoHand)
            continue;

        // Nothing goes on a bow or a wand: the enchant applies to the weapon that swings.
        if (!casterWeapon && !GetBotWeaponStone(pProto->SubClass, level))
            continue;

        enchantSlot(slot, GetBotWeaponEnchant(level, casterWeapon));
    }

    // Armour is where a real character is inconsistent. The weapon is the thing anybody bothers
    // with, because it is the thing that scales everything else; bracers and boots get done when
    // somebody happens to have the mats. So roll for each of these rather than guaranteeing them,
    // which also stops five bots looking like they came off the same production line.
    for (uint8 slot : { EQUIPMENT_SLOT_CHEST, EQUIPMENT_SLOT_WRISTS,
                        EQUIPMENT_SLOT_FEET, EQUIPMENT_SLOT_BACK })
    {
        if (!roll_chance_i(CB_ARMOR_ENCHANT_CHANCE))
            continue;

        enchantSlot(slot, GetBotArmorEnchant(slot, me->GetClass(), m_role, level));
    }

    // What actually landed, once, at spawn. Everything else about a bot's preparation is visible
    // in the combat log as casts; this happens before any of that and would otherwise be knowable
    // only by inspecting the character in game.
    if (sWorld.getConfig(CONFIG_BOOL_PARTY_BOT_COMBAT_LOG))
    {
        uint32 enchanted = 0;
        for (uint8 slot = EQUIPMENT_SLOT_START; slot < EQUIPMENT_SLOT_END; ++slot)
            if (Item* pItem = me->GetItemByPos(INVENTORY_SLOT_BAG_0, slot))
                if (pItem->GetEnchantmentId(PERM_ENCHANTMENT_SLOT))
                    ++enchanted;

        Item* pMainHand = me->GetItemByPos(INVENTORY_SLOT_BAG_0, EQUIPMENT_SLOT_MAINHAND);

        // Which of the eighteen slots actually came out with something in them. Counted and
        // then named, because "the bot is naked" and "the bot is wearing the wrong thing" look
        // identical from outside and the difference is the whole diagnosis. This has already
        // cost two rebuilds spent guessing.
        uint32 filled = 0;
        std::string empties;
        for (uint8 slot = EQUIPMENT_SLOT_START; slot < EQUIPMENT_SLOT_END; ++slot)
        {
            if (me->GetItemByPos(INVENTORY_SLOT_BAG_0, slot))
                ++filled;
            else
            {
                if (!empties.empty())
                    empties += ",";
                empties += std::to_string(uint32(slot));
            }
        }

        sLog.Out(LOG_BASIC, LOG_LVL_MINIMAL,
                 "[BotCombat] provision bot='%s' role=%s lvl=%u filled=%u/%u slots enchanted=%u, "
                 "weapon enchant=%u, empty slots=[%s]",
                 me->GetName(), GetRoleName(m_role), level, filled,
                 uint32(EQUIPMENT_SLOT_END - EQUIPMENT_SLOT_START), enchanted,
                 pMainHand ? pMainHand->GetEnchantmentId(PERM_ENCHANTMENT_SLOT) : 0,
                 empties.c_str());
    }
}

// Teach a rogue its poisons and hand it the vials.
//
// Poisons are not trainer spells. They come off a quest chain at twenty, so nothing that learns
// class spells by level picks them up, and of the premade rogue templates only the 29, 39 and 60
// ones list the Poisons skill at all - the level 19 template, which is what a rogue running an
// early dungeon is built from, teaches neither the skill nor a single poison. The result is a
// rogue that has never in its life applied one, and poisons are a real part of a rogue's damage.
//
// Learned rather than granted as items because the selection above reads the trade spell the
// rogue knows and finds the enchant by name from it, so an unlearned poison is invisible however
// many vials are in the bags.
void CombatBotBaseAI::LearnRoguePoisons()
{
    if (me->GetClass() != CLASS_ROGUE)
        return;

    uint32 const level = me->GetLevel();

    // Instant Poison is the first of them and it is a level twenty spell.
    if (level < CB_POISON_MIN_LEVEL)
        return;

    // The skill itself, which is what makes a vial applicable at all.
    if (!me->HasSpell(CB_SPELL_POISONS_SKILL))
        me->LearnSpell(CB_SPELL_POISONS_SKILL, false, false);

    struct RoguePoison { uint32 spellId; uint32 itemId; uint32 minLevel; };

    static RoguePoison const poisons[] =
    {
        { CB_SPELL_INSTANT_POISON,  CB_ITEM_INSTANT_POISON,  20 },
        { CB_SPELL_DEADLY_POISON,   CB_ITEM_DEADLY_POISON,   30 },
        { CB_SPELL_WOUND_POISON,    CB_ITEM_WOUND_POISON,    32 },
    };

    for (RoguePoison const& poison : poisons)
    {
        if (level < poison.minLevel)
            continue;

        if (!me->HasSpell(poison.spellId))
            me->LearnSpell(poison.spellId, false, false);

        // A vial is consumed per application, so a stack rather than one.
        if (!me->HasItemCount(poison.itemId, 1))
            AddItemToInventory(poison.itemId, CB_POISON_STACK_SIZE);
    }

    // Blinding Powder, for the same reason as the vials: without it the spell exists and cannot be
    // cast, and nothing says so.
    //
    // Blind is the rogue's entry in the crowd control table and one of only three controls in the
    // game with no creature type restriction, which makes it the answer to anything the polymorph
    // family refuses -- a Servant of Antu'sul among them. It also takes a reagent, so a bot that
    // was never given one fails the cast check every time and simply never controls anything. The
    // combat log reads as a rogue that does not know the spell.
    // Level rather than HasSpell, because the spell is not learned yet when this runs.
    // StockProvisionConsumables is called before MakeCharacterCurrentForLevel, so asking whether
    // the rogue knows Blind here always answered no, the powder was never handed over, and every
    // Blind afterwards failed its reagent check in silence. The combat log for that reads exactly
    // like a rogue with no crowd control at all, which is how it went unnoticed.
    if (level >= CB_BLIND_MIN_LEVEL && !me->HasItemCount(CB_ITEM_BLINDING_POWDER, 1))
        AddItemToInventory(CB_ITEM_BLINDING_POWDER, CB_BLINDING_POWDER_STACK);
}

// Put the consumables in the bags. Drinking them is UseProvisionConsumables' job, and happens out
// of combat so the cast time is paid where it costs nothing.
void CombatBotBaseAI::StockProvisionConsumables()
{
    uint32 const level = me->GetLevel();

    LearnRoguePoisons();

    for (auto const& choice : GetBotConsumables(me->GetClass(), m_role, level))
    {
        if (!choice.IsForLevel(level))
            continue;

        if (!me->HasItemCount(choice.itemId, 1))
            AddItemToInventory(choice.itemId, 1);
    }

    // Potions, which are the one thing here that gets drunk in the fight. A stack rather than one,
    // because unlike a scroll they are spent every pull that goes long.
    if (uint32 const healthPotion = GetBotHealthPotion(level))
        if (!me->HasItemCount(healthPotion, 1))
            AddItemToInventory(healthPotion, CB_POTION_STACK_SIZE);

    bool const usesMana = me->GetPowerType() == POWER_MANA;
    if (usesMana)
        if (uint32 const manaPotion = GetBotManaPotion(level))
            if (!me->HasItemCount(manaPotion, 1))
                AddItemToInventory(manaPotion, CB_POTION_STACK_SIZE);

    // Fire protection sits in the bag even when this pull will not use it. The fight that drinks
    // it (Onyxia, at 65% and again at 40%) must not be the first time a bot discovers it is short.
    if (uint32 const firePotion = GetBotFireProtectionPotion(level))
        if (!me->HasItemCount(firePotion, 1))
            AddItemToInventory(firePotion, CB_POTION_STACK_SIZE);

    // A rune restores on the healthstone's cooldown rather than the potion's, so a mana user that
    // carries one gets a second mana recovery per fight. One is all the shared cooldown allows.
    if (usesMana)
        if (uint32 const runeId = GetBotManaRune(level))
            if (!me->HasItemCount(runeId, 1))
                AddItemToInventory(runeId, 1);

    // Flasks persist through death, so one is enough. Only raiders at the cap are handed them.
    Group const* pGroup = me->GetGroup();
    if (pGroup && pGroup->isRaidGroup())
        if (uint32 const flaskId = GetBotFlask(me->GetClass(), m_role, level))
            if (!me->HasItemCount(flaskId, 1))
                AddItemToInventory(flaskId, 1);

    // The weapon stone competes for the temporary enchantment slot, which is where a rogue's
    // poison goes. A poison is worth more than six damage, so a rogue carries no stone.
    if (me->GetClass() == CLASS_ROGUE)
        return;

    if (Item* pWeapon = me->GetItemByPos(INVENTORY_SLOT_BAG_0, EQUIPMENT_SLOT_MAINHAND))
    {
        if (ItemPrototype const* pProto = pWeapon->GetProto())
        {
            if (pProto->Class == ITEM_CLASS_WEAPON)
            {
                if (uint32 const stoneId = GetBotWeaponStone(pProto->SubClass, level))
                    if (!me->HasItemCount(stoneId, 1))
                        AddItemToInventory(stoneId, 1);
            }
        }
    }
}

// Drink or apply one carried consumable whose effect is not already running, and report having
// done so, so the caller spends the tick on it rather than continuing down its rotation.
//
// One per call on purpose. These have cast times and the whole point of doing this out of combat
// is that there is no hurry, so a bot works through its list over successive ticks rather than
// trying to fire five item spells into the same moment.
bool CombatBotBaseAI::UseProvisionConsumables()
{
    if (me->IsInCombat() || me->IsMounted() || me->IsNonMeleeSpellCasted())
        return false;

    uint32 const level = me->GetLevel();

    // A hunter's quiver, refilled between pulls. Stocking only on a summon gave each hunter one
    // two hundred arrow stack for the whole night: Thorn reached Molten Core's Flame Imps with
    // nineteen left, never had Auto Shot running, and dealt nothing. Topped up to a full quiver's
    // worth once it falls under half of one, and no more often than every thirty seconds, since
    // AddHunterAmmo walks the item table and bags that are full would otherwise have it do so
    // every tick.
    if (me->GetClass() == CLASS_HUNTER)
    {
        static uint32 const CB_AMMO_REFILL_BELOW = 600;
        static uint32 const CB_AMMO_REFILL_TO = 1000;
        static uint32 const CB_AMMO_REFILL_KEY = 0xFFFFFFFE;
        uint32 const now = WorldTimer::getMSTime();
        auto const last = m_consumableTriedAt.find(CB_AMMO_REFILL_KEY);
        if (last == m_consumableTriedAt.end() || WorldTimer::getMSTimeDiff(last->second, now) >= 30000)
        {
            uint32 const ammoId = me->GetUInt32Value(PLAYER_AMMO_ID);
            uint32 const before = ammoId ? me->GetItemCount(ammoId) : 0;
            if (before < CB_AMMO_REFILL_BELOW)
            {
                m_consumableTriedAt[CB_AMMO_REFILL_KEY] = now;
                // AddHunterAmmo picks and equips the right ammo, but stops as soon as any of it
                // is in the bags, so the stacks after the first are added here.
                if (!ammoId || !before)
                    AddHunterAmmo();
                uint32 const refillId = me->GetUInt32Value(PLAYER_AMMO_ID);
                ItemPrototype const* pAmmo = refillId ? sObjectMgr.GetItemPrototype(refillId) : nullptr;
                for (uint32 i = 0; pAmmo && i < 6 && me->GetItemCount(refillId) < CB_AMMO_REFILL_TO; ++i)
                    if (!AddItemToInventory(refillId, pAmmo->GetMaxStackSize()))
                        break;
                uint32 const afterId = me->GetUInt32Value(PLAYER_AMMO_ID);
                if (IsCombatLogged())
                    sLog.Out(LOG_BASIC, LOG_LVL_MINIMAL,
                             "[BotCombat] consumable bot='%s' ammo refill %u -> %u (item %u)",
                             me->GetName(), before, afterId ? me->GetItemCount(afterId) : 0, afterId);
            }
        }
    }

    // Same rule as the summon stock, for a bot already in the world when the potion was added.
    if (uint32 const firePotion = GetBotFireProtectionPotion(level))
        if (!me->HasItemCount(firePotion, 1))
            AddItemToInventory(firePotion, CB_POTION_STACK_SIZE);

    auto useItem = [&](uint32 itemId, bool onWeapon, uint8 weaponSlot = EQUIPMENT_SLOT_MAINHAND) -> bool
    {
        ItemPrototype const* pProto = sObjectMgr.GetItemPrototype(itemId);
        if (!pProto)
            return false;

        SpellCastTargets targets;

        if (onWeapon)
        {
            Item* pWeapon = me->GetItemByPos(INVENTORY_SLOT_BAG_0, weaponSlot);
            if (!pWeapon || pWeapon->GetEnchantmentId(TEMP_ENCHANTMENT_SLOT))
                return false;

            targets.setItemTarget(pWeapon);
        }
        else
        {
            // Already buffed by this item, so there is nothing to gain and a charge to lose.
            for (uint32 i = 0; i < MAX_ITEM_PROTO_SPELLS; ++i)
                if (pProto->Spells[i].SpellId && me->HasAura(pProto->Spells[i].SpellId))
                    return false;

            targets.setUnitTarget(me);
        }

        // Stocking only happens on a summon, so an hour-long elixir drunk once was gone for the
        // rest of the session. Handed over again here, when its effect is missing and none is left.
        Item* pItem = FindCarriedItemById(me, itemId);
        if (!pItem && AddItemToInventory(itemId, 1))
            pItem = FindCarriedItemById(me, itemId);
        if (!pItem)
            return false;

        // CastItemUseSpell reports nothing, so a use the game refuses -- an elixir another of its
        // kind blocks -- reads as done, and was retried every tick ahead of everything below it.
        // Keyed by hand as well, so the stone just put on one weapon does not hold back the other.
        uint32 const triedKey = onWeapon ? itemId | (uint32(weaponSlot) << 24) : itemId;
        uint32 const now = WorldTimer::getMSTime();
        auto const tried = m_consumableTriedAt.find(triedKey);
        if (tried != m_consumableTriedAt.end())
        {
            uint32 const since = WorldTimer::getMSTimeDiff(tried->second, now);
            if (since < CB_CONSUMABLE_RETRY_MS)
                return false;
            if (since < 3 * CB_CONSUMABLE_RETRY_MS && IsCombatLogged())
                sLog.Out(LOG_BASIC, LOG_LVL_MINIMAL,
                         "[BotCombat] consumable bot='%s' item=%u had no effect last time, retrying",
                         me->GetName(), itemId);
        }
        m_consumableTriedAt[triedKey] = now;

        me->CastItemUseSpell(pItem, targets);
        return true;
    };

    for (auto const& choice : GetBotConsumables(me->GetClass(), m_role, level))
    {
        if (!choice.IsForLevel(level))
            continue;

        if (useItem(choice.itemId, choice.appliesToWeapon))
            return true;
    }

    if (me->GetClass() == CLASS_ROGUE)
        return false;

    for (uint8 slot : { EQUIPMENT_SLOT_MAINHAND, EQUIPMENT_SLOT_OFFHAND })
        if (Item* pWeapon = me->GetItemByPos(INVENTORY_SLOT_BAG_0, slot))
            if (ItemPrototype const* pProto = pWeapon->GetProto())
                if (pProto->Class == ITEM_CLASS_WEAPON)
                    if (uint32 const stoneId = GetBotWeaponStone(pProto->SubClass, level))
                        if (useItem(stoneId, true, slot))
                            return true;

    return false;
}

void CombatBotBaseAI::AddHunterAmmo()
{
    if (Item* pWeapon = me->GetItemByPos(INVENTORY_SLOT_BAG_0, EQUIPMENT_SLOT_RANGED))
    {
        if (ItemPrototype const* pWeaponProto = pWeapon->GetProto())
        {
            if (pWeaponProto->Class == ITEM_CLASS_WEAPON)
            {
                uint32 ammoType;
                switch (pWeaponProto->SubClass)
                {
                    case ITEM_SUBCLASS_WEAPON_GUN:
                        ammoType = ITEM_SUBCLASS_BULLET;
                        break;
                    case ITEM_SUBCLASS_WEAPON_BOW:
                    case ITEM_SUBCLASS_WEAPON_CROSSBOW:
                        ammoType = ITEM_SUBCLASS_ARROW;
                        break;
                    default:
                        return;
                }

                ItemPrototype const* pAmmoProto = nullptr;
                for (auto const& itr : sObjectMgr.GetItemPrototypeMap())
                {
                    ItemPrototype const* pProto = &itr.second;

                    if (pProto->Class == ITEM_CLASS_PROJECTILE &&
                        pProto->SubClass == ammoType &&
                        pProto->RequiredLevel <= me->GetLevel() &&
                        (!pAmmoProto || pAmmoProto->ItemLevel < pProto->ItemLevel) &&
                        me->CanUseAmmo(pProto->ItemId) == EQUIP_ERR_OK)
                    {
                        pAmmoProto = pProto;
                    }
                }

                if (pAmmoProto)
                {
                    // Already carrying the right thing, so leave it alone. This is called once
                    // when a bot spawns now instead of every time a shot runs dry, and a
                    // summoned roster member arrives with a quiver it has been saving.
                    if (me->HasItemCount(pAmmoProto->ItemId, 1))
                    {
                        me->SetAmmo(pAmmoProto->ItemId);
                        return;
                    }

                    // Only ever clears out ammo it is replacing. Emptying the first bag slot
                    // whatever sits in it is survivable for a bot conjured seconds ago and is
                    // not for one that keeps what it earns.
                    Item* pFirstSlot = me->GetItemByPos(INVENTORY_SLOT_BAG_0, INVENTORY_SLOT_ITEM_START);
                    if (pFirstSlot && pFirstSlot->GetProto()->Class == ITEM_CLASS_PROJECTILE)
                        me->DestroyItem(INVENTORY_SLOT_BAG_0, INVENTORY_SLOT_ITEM_START, true);

                    // Only claim the ammo once it is really there. Setting the field over
                    // ammo that failed to store leaves a hunter whose every shot fails for
                    // want of ammo it is convinced it has.
                    if (AddItemToInventory(pAmmoProto->ItemId, pAmmoProto->GetMaxStackSize()))
                        me->SetAmmo(pAmmoProto->ItemId);
                }
            }
        }
    }
}

// How this bot scores gear, or nothing if no row resolves for its class at all.
//
// Shared by the two questions that need the same answer: whether to wear something already in the
// bags, and whether something on a corpse is worth rolling for. Scoring a drop on one set of weights
// and then re-scoring it on another after winning it is how a bot ends up rolling for gear it then
// declines to wear.
// The weight row a class of this role should be geared against, when nobody has named one.
//
// Class and role together, because role alone cannot answer it. The four names this replaced -
// "tank", "healer", "fury", "shadow-pve" - are warrior and priest specs, and only warriors and
// priests have rows under them. Every other class missed the lookup entirely and fell through to
// ItemEvaluator's last resort, which is the alphabetically first row for the class: a resto shaman
// was geared to "elemental-pve" and a feral druid to "balance-pve", both of them caster rows, so a
// healer and a cat were both being handed spell power.
//
// Names are the ones that actually exist in raidguild_stat_weight, checked against it rather than
// guessed, so a miss here means a genuinely unauthored combination rather than a typo.
char const* CombatBotBaseAI::GetDefaultSpecNameForRole(uint8 classId, CombatBotRoles role)
{
    switch (classId)
    {
        case CLASS_WARRIOR:
            if (role == ROLE_TANK)      return "protection-pve";
            if (role == ROLE_MELEE_DPS) return "fury";
            break;
        case CLASS_PALADIN:
            if (role == ROLE_TANK)      return "protection-pve";
            if (role == ROLE_HEALER)    return "holy-pve";
            if (role == ROLE_MELEE_DPS) return "retribution-pve";
            break;
        case CLASS_HUNTER:
            if (role == ROLE_RANGE_DPS) return "mm-sv-pve";
            break;
        case CLASS_ROGUE:
            if (role == ROLE_MELEE_DPS) return "combat-swords-pve";
            break;
        case CLASS_PRIEST:
            if (role == ROLE_HEALER)    return "holy-pve";
            if (role == ROLE_RANGE_DPS) return "shadow-pve";
            break;
        case CLASS_SHAMAN:
            if (role == ROLE_HEALER)    return "resto-pve";
            if (role == ROLE_MELEE_DPS) return "enhancement-pve";
            if (role == ROLE_RANGE_DPS) return "elemental-pve";
            break;
        case CLASS_MAGE:
            if (role == ROLE_RANGE_DPS) return "frost-pve";
            break;
        case CLASS_WARLOCK:
            if (role == ROLE_RANGE_DPS) return "sm-ruin-pve";
            break;
        case CLASS_DRUID:
            if (role == ROLE_TANK)      return "feral-bear-pve";
            if (role == ROLE_HEALER)    return "resto-swiftmend-pve";
            if (role == ROLE_MELEE_DPS) return "feral-cat-pve";
            if (role == ROLE_RANGE_DPS) return "balance-pve";
            break;
    }

    return nullptr;
}

StatWeights const* CombatBotBaseAI::GetStatWeights() const
{
    // Prefer the roster's authored spec; otherwise the class and role together decide it.
    std::string spec = m_specName;
    if (spec.empty())
    {
        if (char const* pDefault = GetDefaultSpecNameForRole(me->GetClass(), m_role))
            spec = pDefault;
    }

    return sItemEvaluator.GetWeights(me->GetClass(), spec);
}

// What one point of resistance is worth below a set's target. Chosen to beat a tank's stamina (4)
// and a damage dealer's main stat by a margin, so that the set takes a resistance piece over the
// everyday one in its slot until the target is met, and the cap then hands every remaining slot
// back to the everyday weights.
//
// Sixteen, not eight: eight tied a protection warrior's defense (8) and lost to its dodge (28 a
// percent), so Grav's fire set kept Medallion of Steadfast Might (12 defense, 1% dodge) over
// Drakefire Amulet (+15 fire) and stopped at 111 of 255. On the kill of 2026-12-26, 103,000 of the
// 132,000 he took from Ragnaros was fire, so below the target a point of resistance (about 0.24
// percent of that fire) is worth several points of defense (about 0.16 percent of 29,000 melee).
static float const RESIST_SET_POINT_WEIGHT = 16.0f;

static void ApplyResistWant(StatWeights& w, uint8 school, float target)
{
    switch (school)
    {
        case SPELL_SCHOOL_FIRE:   w.fire_res = RESIST_SET_POINT_WEIGHT; w.fire_res_cap = target; break;
        case SPELL_SCHOOL_NATURE: w.nat_res = RESIST_SET_POINT_WEIGHT; w.nat_res_cap = target; break;
        case SPELL_SCHOOL_FROST:  w.frost_res = RESIST_SET_POINT_WEIGHT; w.frost_res_cap = target; break;
        default: break;
    }
}

static int32 ResistOf(ResolvedStats const& s, uint8 school)
{
    switch (school)
    {
        case SPELL_SCHOOL_FIRE:   return s.fire_res;
        case SPELL_SCHOOL_NATURE: return s.nat_res;
        case SPELL_SCHOOL_FROST:  return s.frost_res;
        default:                  return 0;
    }
}

float CombatBotBaseAI::ResistSetUpgrade(ItemPrototype const* pProto, uint8 school, float target, float* pWorth) const
{
    StatWeights const* pBase = GetStatWeights();
    if (!pBase || !pProto || pProto->Class == ITEM_CLASS_WEAPON)
        return 0.0f;

    ResolvedStats const candidate = sItemEvaluator.ResolveItem(pProto);
    if (ResistOf(candidate, school) <= 0)
        return 0.0f;

    StatWeights w = *pBase;
    ApplyResistWant(w, school, target);
    float const candidateScore = sItemEvaluator.Score(candidate, w);
    if (pWorth)
        *pWorth = candidateScore;

    uint8 slots[4] = { NULL_SLOT, NULL_SLOT, NULL_SLOT, NULL_SLOT };
    pProto->GetAllowedEquipSlots(slots, me->GetClass(), me->CanDualWield());
    auto fits = [&slots](ItemPrototype const* pOwned, Player const* pPlayer)
    {
        uint8 theirs[4] = { NULL_SLOT, NULL_SLOT, NULL_SLOT, NULL_SLOT };
        pOwned->GetAllowedEquipSlots(theirs, pPlayer->GetClass(), pPlayer->CanDualWield());
        for (uint8 a : slots)
            for (uint8 b : theirs)
                if (a != NULL_SLOT && a == b)
                    return true;
        return false;
    };

    // Everything owned that could go in the same slot, worn or carried, scored as the set would --
    // copies of this very item included. Skipping them is what let Hylix, wearing Girdle of
    // Prophecy, judge two more copies as +90.6 to his fire set on 2026-12-23: the baseline was his
    // best other belt. A copy owned scores the same as the drop, so a second one gains nothing,
    // and for a ring or trinket it takes its place among the two that are worn.
    std::vector<float> owned;
    auto consider = [&](Item* pItem)
    {
        if (!pItem || !pItem->GetProto())
            return;
        if (fits(pItem->GetProto(), me))
            owned.push_back(sItemEvaluator.Score(sItemEvaluator.ResolveItem(pItem->GetProto(), pItem), w));
    };
    for (uint8 slot = EQUIPMENT_SLOT_START; slot < EQUIPMENT_SLOT_END; ++slot)
        consider(me->GetItemByPos(INVENTORY_SLOT_BAG_0, slot));
    for (uint8 slot = INVENTORY_SLOT_ITEM_START; slot < INVENTORY_SLOT_ITEM_END; ++slot)
        consider(me->GetItemByPos(INVENTORY_SLOT_BAG_0, slot));
    for (uint8 bag = INVENTORY_SLOT_BAG_START; bag < INVENTORY_SLOT_BAG_END; ++bag)
        if (Bag* pBag = dynamic_cast<Bag*>(me->GetItemByPos(INVENTORY_SLOT_BAG_0, bag)))
            for (uint32 i = 0; i < pBag->GetBagSize(); ++i)
                consider(pBag->GetItemByPos(uint8(i)));

    std::sort(owned.begin(), owned.end(), std::greater<float>());
    // A ring or a trinket has two slots, so it has to beat the second best to earn one.
    bool const paired = pProto->InventoryType == INVTYPE_FINGER || pProto->InventoryType == INVTYPE_TRINKET;
    size_t const index = paired ? 1 : 0;
    float const baseline = owned.size() > index ? owned[index] : 0.0f;
    return std::max(0.0f, candidateScore - baseline);
}

// Whether a roster member should be rid of an item it is carrying rather than wearing. Runs after
// the equip pass, so anything it could wear has already been weighed and left in the bags.
// Selling cannot be undone, which is why anything rare or better that the member can use is
// kept whatever the score says, and why green resistance gear is kept for the resistance sets.
static char const* GetReasonToSell(Player* pPlayer, CombatBotRoles role, ItemPrototype const* pProto)
{
    if (!pProto->SellPrice)
        return nullptr;

    if (pProto->Quality == ITEM_QUALITY_POOR)
        return "junk";

    if (pProto->Class != ITEM_CLASS_WEAPON && pProto->Class != ITEM_CLASS_ARMOR)
        return nullptr;

    if (pProto->Quality >= ITEM_QUALITY_LEGENDARY)
        return nullptr;

    // A profession's tool (Mining Pick, Blacksmith Hammer, Skinning Knife) is a weapon to the item
    // table and worthless to the evaluator, but a spell the member knows cannot be cast without
    // it. Ragnar sold both of his the moment he logged in.
    for (auto const& kv : pPlayer->GetSpellMap())
    {
        if (kv.second.state == PLAYERSPELL_REMOVED)
            continue;
        if (SpellEntry const* pSpell = sSpellMgr.GetSpellEntry(kv.first))
            for (uint32 totem : pSpell->Totem)
                if (totem == pProto->ItemId)
                    return nullptr;
    }

    // Worth keeping until the level comes, which for a roster member it will.
    InventoryResult const usable = pPlayer->CanUseItem(pProto);
    if (usable == EQUIP_ERR_CANT_EQUIP_LEVEL_I)
        return nullptr;

    if (usable != EQUIP_ERR_OK)
        return "cannot use it";

    if (ItemEvaluator::IsCosmeticArmor(pProto))
        return nullptr;

    // Resistance gear is kept before the armour class is asked: a resistance set is dressed from
    // any armour class, and on 2026-12-26 Grav sold the leather Fireguard Shoulders (+22 fire) for
    // 4g as "wrong armour class" a minute after they were handed to him for his fire set.
    if (pProto->HolyRes || pProto->FireRes || pProto->NatureRes || pProto->FrostRes ||
        pProto->ShadowRes || pProto->ArcaneRes)
        return nullptr;

    if (role != ROLE_HEALER && !ItemEvaluator::IsUsableArmorClass(pPlayer, pProto))
        return "wrong armour class";

    if (pProto->Quality >= ITEM_QUALITY_RARE)
        return nullptr;

    return "not worth wearing";
}

static void SellUnwantedItems(Player* pPlayer, CombatBotRoles role)
{
    struct Sale { uint8 bag; uint8 slot; Item* pItem; char const* reason; };
    std::vector<Sale> sales;

    auto consider = [&](uint8 bag, uint8 slot, Item* pItem)
    {
        if (!pItem || !pItem->GetProto())
            return;
        if (char const* reason = GetReasonToSell(pPlayer, role, pItem->GetProto()))
            sales.push_back({ bag, slot, pItem, reason });
    };

    for (uint8 slot = INVENTORY_SLOT_ITEM_START; slot < INVENTORY_SLOT_ITEM_END; ++slot)
        consider(INVENTORY_SLOT_BAG_0, slot, pPlayer->GetItemByPos(INVENTORY_SLOT_BAG_0, slot));

    for (uint8 bag = INVENTORY_SLOT_BAG_START; bag < INVENTORY_SLOT_BAG_END; ++bag)
    {
        Bag* pBag = dynamic_cast<Bag*>(pPlayer->GetItemByPos(INVENTORY_SLOT_BAG_0, bag));
        if (!pBag)
            continue;
        for (uint8 slot = 0; slot < pBag->GetBagSize(); ++slot)
            consider(bag, slot, pBag->GetItemByPos(slot));
    }

    // Collected first and destroyed after, so no walk ever reads a slot it has just emptied.
    for (Sale const& sale : sales)
    {
        ItemPrototype const* pProto = sale.pItem->GetProto();
        uint32 const count = sale.pItem->GetCount();
        uint32 const price = pProto->SellPrice * count;

        sLog.Out(LOG_BASIC, LOG_LVL_MINIMAL, "[RaidGuild] %s sells '%s' (%u) x%u for %u copper: %s",
            pPlayer->GetName(), pProto->Name1, pProto->ItemId, count, price, sale.reason);

        pPlayer->DestroyItem(sale.bag, sale.slot, true);
        pPlayer->ModifyMoney(price);
    }
}

void CombatBotBaseAI::EquipOrUseNewItem()
{
    // A spell book in the bags is read, and used up the way a player's would be. This is what
    // winning the greed roll for one comes to: the item arrives here through OnReceivedItem like
    // any other, and the spell is the prize. A book the bot cannot use, or already knows, stays
    // where it is for the vendor pass to deal with.
    bool learnedBook = false;
    auto const readBook = [this, &learnedBook](Item* pItem)
    {
        if (!pItem)
            return;

        ItemPrototype const* pProto = pItem->GetProto();
        uint32 const spellId = GetBookSpellForBot(me, pProto);
        if (!spellId)
            return;

        me->LearnSpell(spellId, false);
        me->DestroyItemCount(pProto->ItemId, 1, true);
        learnedBook = true;

        sLog.Out(LOG_BASIC, LOG_LVL_MINIMAL, "[BotCombat] book bot='%s' reads '%s' (%u) and learns spell %u",
                 me->GetName(), pProto->Name1, pProto->ItemId, spellId);
    };

    for (uint8 i = INVENTORY_SLOT_ITEM_START; i < INVENTORY_SLOT_ITEM_END; ++i)
        readBook(me->GetItemByPos(INVENTORY_SLOT_BAG_0, i));
    for (uint8 bag = INVENTORY_SLOT_BAG_START; bag < INVENTORY_SLOT_BAG_END; ++bag)
    {
        Bag* pBag = static_cast<Bag*>(me->GetItemByPos(INVENTORY_SLOT_BAG_0, bag));
        if (!pBag)
            continue;
        for (uint8 slot = 0; slot < pBag->GetBagSize(); ++slot)
            readBook(pBag->GetItemByPos(slot));
    }

    // The rotation is built from the spellbook, so a new rank means nothing until it is rebuilt.
    if (learnedBook)
    {
        ResetSpellData();
        PopulateSpellData();
        AddAllSpellReagents();
    }

    // Learn any proficiency a new piece of gear asks for before asking whether it can be
    // worn. CanEquipItem answers no while it is missing and a bot that can never wear what
    // it earns is pointless.
    auto learnProficiency = [this](Item* pItem)
    {
        if (!pItem || !pItem->GetProto())
            return;
        if (uint32 proficiencySpellId = pItem->GetProto()->GetProficiencySpell())
            if (!me->HasSpell(proficiencySpellId))
                me->LearnSpell(proficiencySpellId, false, false);
    };

    for (uint8 i = EQUIPMENT_SLOT_START; i < EQUIPMENT_SLOT_END; ++i)
        learnProficiency(me->GetItemByPos(INVENTORY_SLOT_BAG_0, i));
    for (uint8 i = INVENTORY_SLOT_ITEM_START; i < INVENTORY_SLOT_ITEM_END; ++i)
        learnProficiency(me->GetItemByPos(INVENTORY_SLOT_BAG_0, i));

    StatWeights equipWeights;
    StatWeights const* pWeights = GetStatWeights();
    uint8 resistSchool = 0;
    float resistTarget = 0.0f;
    if (pWeights && GetResistSetWant(resistSchool, resistTarget))
    {
        equipWeights = *pWeights;
        ApplyResistWant(equipWeights, resistSchool, resistTarget);
        pWeights = &equipWeights;
    }

    if (pWeights)
    {
        // A tank of a class that can hold a shield must hold one. The evaluator cannot work this
        // out from stat weights, because block and armour rarely outscore a two-hander's damage,
        // and the abilities lost are not stats at all.
        bool const requireShield = (m_role == ROLE_TANK) && IsShieldClass(me->GetClass());
        // Any armour class while a resistance set is on, as for healers: a resist set is worn for
        // one fight and its pieces come in whatever weight they come in. Grav's fire set on
        // 2026-12-26 came to about a hundred against a 255 target, with no shoulders at all,
        // while Fireguard Shoulders (leather, +22 fire, +28 stamina) sat unworn in a rogue's bags.
        sItemEvaluator.OptimizeEquipment(me, *pWeights, requireShield, m_role == ROLE_HEALER || resistTarget > 0.0f);

        // Roster members only. They keep what they carry for good, so what they will never wear
        // has to go somewhere, and a generated bot is gone at the end of the session anyway.
        RaidGuildMember const* pMember = sRaidGuildMgr.FindMember(me->GetName());
        if (pMember && pMember->guid == me->GetGUIDLow())
            SellUnwantedItems(me, m_role);
        return;
    }

    // No weight row for this class and spec yet. Equip whatever still fits without
    // destroying anything, so a bot whose weights have not been authored still progresses
    // and never loses gear doing so. Choosing between usable items is the evaluator's job
    // and this path is only the escape hatch until the next migration fills the gap.
    // Which backpack slots held something when this started. A swap now puts the displaced
    // item back into the bags rather than destroying it, and it lands in a slot that was
    // free, so a loop reading the bags as it walks them would find it further along and
    // swap it straight back in. Deciding up front what to consider is what stops that.
    bool occupied[INVENTORY_SLOT_ITEM_END - INVENTORY_SLOT_ITEM_START] = { false };
    for (int i = INVENTORY_SLOT_ITEM_START; i < INVENTORY_SLOT_ITEM_END; ++i)
        occupied[i - INVENTORY_SLOT_ITEM_START] = me->GetItemByPos(INVENTORY_SLOT_BAG_0, i) != nullptr;

    for (int i = INVENTORY_SLOT_ITEM_START; i < INVENTORY_SLOT_ITEM_END; ++i)
    {
        if (!occupied[i - INVENTORY_SLOT_ITEM_START])
            continue;

        // Re-read rather than trusting a pointer taken above, since a swap earlier in the
        // pass can have moved things around.
        Item* pItem = me->GetItemByPos(INVENTORY_SLOT_BAG_0, i);
        if (pItem && !pItem->IsEquipped())
        {
            switch (pItem->GetProto()->Class)
            {
                case ITEM_CLASS_CONSUMABLE:
                    // Kept, not drunk. This runs on trade completion, so using a consumable
                    // the moment it arrives means a raid handed forty flasks drinks them in
                    // the trade window, standing in a city, out of combat.
                    break;
                case ITEM_CLASS_WEAPON:
                case ITEM_CLASS_ARMOR:
                {
                    // Asked of CanEquipItem rather than FindEquipSlot, which only answers
                    // where a thing of that shape goes. Unique-equipped, class and level
                    // restrictions were all being walked past on the way to EquipItem.
                    // Something this bot made at the anvil is for someone else. Worn, a bind on
                    // equip piece would bind to the crafter and never reach the tank it was
                    // made for (Ragnar is a tank, and his fire resistance wants the helm too).
                    if (!pItem->IsSoulBound() && pItem->GetProto()->Bonding == BIND_WHEN_EQUIPPED &&
                        pItem->GetGuidValue(ITEM_FIELD_CREATOR) == me->GetObjectGuid())
                        break;

                    uint16 dest = 0;
                    if (me->CanEquipItem(NULL_SLOT, dest, pItem, true) != EQUIP_ERR_OK)
                        break;

                    uint8 const slot = dest & 255;

                    // Whatever is in the way goes to the bags, or to the mail if the bags
                    // are full, rather than being destroyed. It can decline, and the new
                    // item staying in the bags is a better answer than forcing the old one
                    // out of the world.
                    if (me->GetItemByPos(INVENTORY_SLOT_BAG_0, slot))
                    {
                        me->AutoUnequipItemFromSlot(slot);
                        if (me->GetItemByPos(INVENTORY_SLOT_BAG_0, slot))
                            break;
                    }

                    me->RemoveItem(INVENTORY_SLOT_BAG_0, i, false);
                    me->EquipItem(slot, pItem, true);

                    // Or a two-hander ends up worn alongside a shield.
                    me->AutoUnequipOffhandIfNeed();
                    break;
                }
            }
        }
    }
}

uint8 CombatBotBaseAI::GetHighestHonorRankFromEquippedItems() const
{
    uint8 maxRank = 0;
    for (int i = EQUIPMENT_SLOT_START; i < EQUIPMENT_SLOT_END; ++i)
    {
        if (Item* pItem = me->GetItemByPos(INVENTORY_SLOT_BAG_0, i))
        {
            if (pItem->GetProto()->RequiredHonorRank > maxRank)
                maxRank = pItem->GetProto()->RequiredHonorRank;
        }
    }
    return maxRank;
}

void CombatBotBaseAI::UpdateVisualHonorRankBasedOnItems()
{
    uint8 rank = GetHighestHonorRankFromEquippedItems();
    if (rank > m_visualHonorRank)
        m_visualHonorRank = rank;

    // This is purely visual.
    me->SetByteValue(PLAYER_BYTES_3, PLAYER_BYTES_3_OFFSET_HONOR_RANK, m_visualHonorRank);
    me->SetByteValue(PLAYER_FIELD_BYTES, PLAYER_FIELD_BYTES_OFFSET_HIGHEST_HONOR_RANK, m_visualHonorRank);
}

// Slack on top of the mob's own radius, so a destination is not chosen a hand's breadth outside it
// and then drifted over the line by the next step. Matches the margin the generators apply to a
// whole path, so a spot this class approves is not then refused on arrival.
static constexpr float CB_PULL_CHECK_MARGIN = 3.0f;

// How finely a route is sampled when asking whether walking it wakes anything, and a ceiling on
// how many samples one answer costs. Four yards is comfortably inside any real aggro radius, so a
// creature cannot sit entirely between two samples; the cap keeps a long march from turning one
// movement decision into a hundred enemy searches.
static constexpr float CB_PATH_SAMPLE_STEP = 4.0f;
static constexpr uint32 CB_PATH_MAX_SAMPLES = 24;

// Bearings tried when the direct line is not safe, nearest first, each one mirrored left and
// right. Stops at two thirds of a right angle: past that the bot is walking sideways rather than
// towards anything, and if nothing inside that arc is clear then there is no way through.
static constexpr float CB_DETOUR_ANGLES[] =
{
    0.0f, M_PI_F / 12.0f, M_PI_F / 6.0f, M_PI_F / 4.0f, M_PI_F / 3.0f
};

// How far one leg of a detour goes before the decision is made again.
static constexpr float CB_DETOUR_LEG_LENGTH = 12.0f;

// How much longer than the straight leg the walked route to a detour point may be. Enough for a
// leg that bends round a boulder or a pillar; not enough for one that goes up and round a ramp.
static constexpr float CB_DETOUR_MAX_ROUTE_FACTOR = 1.75f;

// How near a mesh route has to finish to the spot that was asked for before the spot counts as
// reachable. Detour returns a partial route rather than failing, so a query at a point inside a
// wall comes back looking successful with its end against the wall; without a tolerance test that
// reads as walkable and the bot is sent at the wall again.
static constexpr float CB_DETOUR_ARRIVE_TOLERANCE = 2.0f;

// Clearance kept from a gameobject trap on top of its own radius. The trap's test adds both
// bounding radii, so a route that grazes the radius is already inside it.
static constexpr float CB_TRAP_MARGIN = 1.5f;
// How far round the bot to look for traps a route might cross: the furthest point of any route
// worth judging.
static constexpr float CB_TRAP_SCAN_RANGE = 60.0f;

// Where a bot looks for somewhere out of a particular creature's sight. Rings outward from where it
// stands, so the first answer found is the shortest move; bearings taken from directly away from the
// caster and alternating either side of it, so the search is ordered the way a player looks, which
// is behind them first and past the boss last.
// How far to step looking for sight of a target, nearest first. Tighter and shorter than the
// cover search above: breaking line of sight is worth walking for, finding it is worth a step,
// and a ranged bot that walks twenty yards to see something has walked into the room.
static constexpr float CB_FIRING_RADII[] = { 4.0f, 8.0f, 12.0f, 16.0f };
static constexpr uint32 CB_FIRING_BEARINGS = 16;

// Never closer than this to what is being shot at, whatever the search turns up. Without a
// floor the nearest spot with a clear view of something behind a corner is usually inside its
// melee radius, and a healer that walks there to see the tank is standing in the fight.
static constexpr float CB_FIRING_MIN_RANGE = 8.0f;

// How far past the anchor ring a creature may be before the melee stop holding it and chase
// normally. A large creature and a bot standing on the edge of the ring are most of this between
// them, so it is the distance at which the boss is unambiguously somewhere else.
static constexpr float CB_ANCHOR_SLACK = 8.0f;

// The same reasoning as CB_BREAK_SIGHT_MAX_STEP: a spot a storey up is in plain view of
// everything and is not a place a bot can walk to in the time it has.
static constexpr float CB_FIRING_MAX_STEP = 3.0f;

static constexpr float CB_BREAK_SIGHT_RADII[] = { 6.0f, 10.0f, 14.0f, 18.0f, 22.0f };
static constexpr uint32 CB_BREAK_SIGHT_BEARINGS = 16;

// How far the caster is allowed for while the bot is still walking. A spot chosen against where the
// caster stands right now is often one yard of doorframe that stops being cover the moment it
// moves, and a creature whose cast just failed on sight does precisely that: it walks until it can
// see again. So the spot has to be out of sight from a step ahead as well as from where it stands.
static constexpr float CB_BREAK_SIGHT_LOOKAHEAD = 4.0f;

// How much of a step up or down cover may be. Shadowfang Keep is the case that wanted this: from
// anywhere on Archmage Arugal's platform the only thing that blocks his sight is the eleven yard
// drop off its edge, and a bot that takes it is out of the fight. Down is cheap to walk and dear to
// walk back, the bottom of a ledge is where the adds are, and being eleven yards below the healer
// outlasts the cast that was being dodged by a long way.
static constexpr float CB_BREAK_SIGHT_MAX_STEP = 5.0f;

// How far a feared creature ends up from whoever feared it. A fear does not send a mob wandering a
// few steps: FleeingMovementGenerator runs it out until it is between twenty eight and thirty eight
// yards of the caster and then moves it at random inside that band for the rest of the duration.
// Rounded up to the generator's outer figure before the random radius is taken off it, because the
// mob visits the whole band and not one point in it.
static constexpr float CB_FEAR_FLEE_RADIUS = 43.0f;
// What an area effect is assumed to reach when its spell data does not say. Spells that pick their
// own extra targets - Multi-Shot, the chain spells, Cleave - carry a chain count rather than a
// radius, so there is no figure to read, and ten yards is both the radius the great majority of
// real area effects use and comfortably more than any of those three actually splash. Erring long
// costs a little damage; erring short costs the pull this whole class of check exists to prevent.
static constexpr float CB_SPELL_SPLASH_FALLBACK_RADIUS = 10.0f;

// Seconds between pull-rejection lines. A bot holding a bad station asks this once per tick for as
// long as the fight lasts, and the answer does not change often enough to be worth reading twice.
static constexpr time_t CB_PULL_LOG_INTERVAL = 5;

// The standoff distances a caster will settle for, longest first. Twenty five is what it wants and
// what it used to take unconditionally; the rest are what it will accept to avoid waking the room.
// The floor is well inside whatever the group is already fighting, which is the point: a caster
// standing closer than it would like is a worse caster, and a caster standing in the next pack's
// aggro radius is a wipe.
static constexpr float CB_CASTER_CHASE_DISTANCES[] = { 25.0f, 20.0f, 15.0f, 10.0f };
static constexpr size_t CB_CASTER_CHASE_COUNT =
    sizeof(CB_CASTER_CHASE_DISTANCES) / sizeof(CB_CASTER_CHASE_DISTANCES[0]);

// Whether standing here would wake something the group is not already fighting.
//
// The rule itself lives on Unit, because the generators need the same one and a second copy of it is
// a second thing to get wrong. What is left here is the bot's own use of it: the discretionary
// choices this class makes before any movement is issued, where declining costs nothing but a worse
// position. The generators catch what these cannot, which is the route taken to get there.
bool CombatBotBaseAI::PositionWouldAggroUnengaged(float x, float y, float z, float extraMargin) const
{
    return me->FindUnengagedCreatureAggroedByPosition(x, y, z,
        CB_PULL_CHECK_MARGIN + extraMargin, GetApproachAnywayEntries()) != nullptr;
}

bool CombatBotBaseAI::WouldPositionPullExtraEnemies(float x, float y, float z, float extraMargin) const
{
    // Under orders, so this stops being a discretionary choice. See Player::GetAttackOrders.
    //
    // Only the refusal steps aside, not the knowledge. Callers that can steer rather than stop
    // ask PositionWouldAggroUnengaged instead and get a straight answer either way.
    if (me->HasAttackOrders())
        return false;

    Creature* pCreature = me->FindUnengagedCreatureAggroedByPosition(x, y, z,
        CB_PULL_CHECK_MARGIN + extraMargin, GetApproachAnywayEntries());
    if (!pCreature)
        return false;

    // Named, because a check that only ever declines in silence cannot be told apart from a check
    // that never runs, and the whole of what this feature does is decline in silence.
    if (sWorld.getConfig(CONFIG_BOOL_PARTY_BOT_COMBAT_LOG))
    {
        time_t const now = time(nullptr);
        if (!m_lastPullLog || (now - m_lastPullLog) >= CB_PULL_LOG_INTERVAL)
        {
            m_lastPullLog = now;
            sLog.Out(LOG_BASIC, LOG_LVL_MINIMAL,
                     "[BotCombat] pullblock bot='%s' role=%s lvl=%u refused a spot %.1fy from '%s' "
                     "(lvl %u, aggro %.1fy) on map %u",
                     me->GetName(), GetRoleName(GetRole()), me->GetLevel(),
                     pCreature->GetDistance(x, y, z), pCreature->GetName(), pCreature->GetLevel(),
                     pCreature->GetAttackDistance(me), me->GetMapId());
        }
    }

    return true;
}

// Whether fearing something right now would hand the group a second fight.
//
// This is a different question from the one the movement checks ask, and it is the reason a fear is
// worth refusing even when every bot is standing somewhere safe. Nothing the group does moves the
// mob; the fear does, and it moves it a long way: out to the band above, then at random inside it
// for the whole duration, dragging an active combat across whatever is in there.
//
// What actually pulls is Creature::Update, which has a creature in combat call for help on a timer
// once it is more than ten yards from its spawn point. Fear guarantees that condition and then keeps
// it true, so the feared mob spends the duration advertising the fight to everything it passes, and
// anything that answers arrives already hostile. This is the whole of why fearing in a dungeon is
// the thing players are told never to do, and the bots did it on a plain attacker count.
//
// Refused on any unengaged creature in the band rather than on a judgement about which of them would
// answer, because the faction and flag rules that decide who assists are not knowable from here with
// any confidence, and guessing wrong costs the run.
// Whether walking there crosses anything's aggro radius on the way.
//
// The destination check on its own is what let a bot walk straight through a camp to stand safely
// on the far side of it: MoveDistance and MovePoint both aggro-check where the bot ends up and
// nothing about the ground between. Sampled rather than swept, which can miss a creature whose
// radius fits entirely between two samples, but the step is well under any real aggro radius so
// that needs a creature with almost none.
bool CombatBotBaseAI::WouldPathPullExtraEnemies(float x, float y, float z) const
{
    if (me->HasAttackOrders())
        return false;

    return PathWouldAggroUnengaged(x, y, z);
}

bool CombatBotBaseAI::PathWouldAggroUnengaged(float x, float y, float z) const
{
    return PathWouldAggroUnengagedFrom(me->GetPositionX(), me->GetPositionY(), me->GetPositionZ(),
                                       x, y, z);
}

// The same sampling from somewhere that is not this bot, because the bot is not the only thing in
// the group that walks. A pet sent at something crosses whatever is between it and the target and
// wakes all of it, and none of the route rules that govern the bot have ever applied to the pet.
bool CombatBotBaseAI::PathWouldAggroUnengagedFrom(float startX, float startY, float startZ,
                                                  float x, float y, float z) const
{

    float const dx = x - startX;
    float const dy = y - startY;
    float const dz = z - startZ;

    float const distance = sqrt(dx * dx + dy * dy);
    if (distance < CB_PATH_SAMPLE_STEP)
        return PositionWouldAggroUnengaged(x, y, z);

    uint32 const steps = std::min(uint32(distance / CB_PATH_SAMPLE_STEP) + 1, CB_PATH_MAX_SAMPLES);

    for (uint32 i = 1; i <= steps; ++i)
    {
        float const t = float(i) / float(steps);
        if (PositionWouldAggroUnengaged(startX + dx * t, startY + dy * t, startZ + dz * t))
            return true;
    }

    return false;
}

// Steer around what the straight line would wake.
//
// A bot that refuses an unsafe route and then stands still is doing the safe thing and the useless
// thing at once, which in a corridor is most of the time: the direct line clips a camp, the bot
// stops, and it stays stopped because the line never changes. A player in that position walks a few
// degrees wide and carries on, so this tries the same thing - the destination approached off a
// bearing, widening until something is clear.
//
// Reports the first waypoint whose leg is safe, not the whole route. The caller moves to it and the
// next update runs this again from there, so the detour is followed one leg at a time and re-judged
// against wherever everything has moved to meanwhile.
// Whether the bot could actually walk to a spot, asked of the pathfinder.
//
// This replaces a line of sight test that was standing in for the same question and is not the
// same question. A point across a railing, over a stairwell drop, or on the far side of a
// waist-high wall is in plain view and completely unreachable, and every detour in Shadowfang
// Keep's courtyard is a candidate like that: the mobs there carry sixteen and seventeen yard
// aggro radii in a space barely wider than one of them, so almost every position is refused for
// aggro, the detour search runs continuously, and each detour was chosen by eyesight alone.
//
// MovePoint then made it worse rather than catching it. Handed an off-mesh destination it gets
// PATHFIND_NOPATH back and the generator draws a straight line to it anyway, so the bot walks
// into the geometry -- and the caller re-issues the same destination on the next tick. One level
// twenty three warrior spent an entire Shadowfang pull doing that: `moving=1` on every tick,
// zero damage on almost all of them.
//
// Requires a real mesh route and requires it to arrive. PATHFIND_NORMAL on its own is not
// enough, since Detour degrades to a partial route rather than failing, and a partial route to
// a point inside a wall ends at the wall.
bool CombatBotBaseAI::CanWalkTo(float x, float y, float z, float maxRouteLength) const
{
    PathInfo path(me);
    path.calculate(x, y, z);

    if (!(path.getPathType() & PATHFIND_NORMAL))
        return false;

    Vector3 const reached = path.getActualEndPosition();
    if (Geometry::GetDistance3D(reached.x, reached.y, reached.z, x, y, z) > CB_DETOUR_ARRIVE_TOLERANCE)
        return false;

    if (maxRouteLength > 0.0f && !path.getPath().empty() && path.Length() > maxRouteLength)
        return false;

    // And not across a trap. Every spot search in this file and the bot's own SafeMoveTo come
    // through here, so this is the one place that keeps all of them off Blackrock Spire's eggs
    // without each having to know the eggs exist.
    DungeonTrapField traps;
    traps.Collect(me, CB_TRAP_SCAN_RANGE);
    if (!traps.Empty())
    {
        PointsArray const& points = path.getPath();
        float const sx = me->GetPositionX();
        float const sy = me->GetPositionY();
        float const sz = me->GetPositionZ();

        for (size_t i = 1; i < points.size(); ++i)
        {
            if (traps.LegTouches(sx, sy, sz, points[i - 1].x, points[i - 1].y, points[i - 1].z,
                                 points[i].x, points[i].y, points[i].z, CB_TRAP_MARGIN))
                return false;
        }
    }

    return true;
}

// Somewhere the given creature cannot see, reachable from where the bot stands, within the distance
// it has time to cover.
//
// This is the movement half of breaking line of sight on a cast. It answers only "where", and knows
// nothing about which spell or whether moving is a good idea; those are the caller's business, and
// keeping them out of here is what lets the search stay a plain geometric one.
//
// The tests are ordered by what they cost and by how much they reject. Sight goes first: it is one
// vmap ray, and it throws out nearly every candidate, because an open floor is visible from all of
// it. The aggro sweep is arithmetic over a list already in hand. The mesh route is last and is only
// ever paid for a handful of spots that are already known to be cover.
bool CombatBotBaseAI::FindBreakSightSpot(Unit const* pWatcher, float maxDistance,
                                         float& outX, float& outY, float& outZ) const
{
    if (!pWatcher || maxDistance <= 0.0f)
        return false;

    float const startX = me->GetPositionX();
    float const startY = me->GetPositionY();

    // Straight away from the caster, which is the bearing a player tries first.
    float const awayAngle = pWatcher->GetAngle(me);
    float const bearingStep = 2.0f * M_PI_F / float(CB_BREAK_SIGHT_BEARINGS);

    for (float radius : CB_BREAK_SIGHT_RADII)
    {
        if (radius > maxDistance)
            break;

        for (uint32 step = 0; step <= CB_BREAK_SIGHT_BEARINGS / 2; ++step)
        {
            for (float sign : { 1.0f, -1.0f })
            {
                // Dead away and dead towards are each reached from both sides.
                if (sign < 0.0f && (step == 0 || step == CB_BREAK_SIGHT_BEARINGS / 2))
                    continue;

                float const angle = awayAngle + sign * float(step) * bearingStep;
                float const x = startX + cos(angle) * radius;
                float const y = startY + sin(angle) * radius;
                float z = me->GetPositionZ();

                me->UpdateAllowedPositionZ(x, y, z);

                // Level with the bot, before anything else, because it is one subtraction and it
                // is the test that throws out the cover that would be actively harmful rather
                // than merely useless. See CB_BREAK_SIGHT_MAX_STEP.
                if (fabs(z - me->GetPositionZ()) > CB_BREAK_SIGHT_MAX_STEP)
                    continue;

                if (pWatcher->IsWithinLOS(x, y, z))
                    continue;

                // And still cover once the caster has taken a step towards it. See
                // CB_BREAK_SIGHT_LOOKAHEAD.
                float const watcherAngle = pWatcher->GetAngle(x, y);
                float const aheadX = pWatcher->GetPositionX() + cos(watcherAngle) * CB_BREAK_SIGHT_LOOKAHEAD;
                float const aheadY = pWatcher->GetPositionY() + sin(watcherAngle) * CB_BREAK_SIGHT_LOOKAHEAD;
                float aheadZ = pWatcher->GetPositionZ();

                pWatcher->UpdateAllowedPositionZ(aheadX, aheadY, aheadZ);

                if (pWatcher->IsWithinLOSAtPosition(aheadX, aheadY, aheadZ, x, y, z))
                    continue;

                if (WouldPathPullExtraEnemies(x, y, z))
                    continue;

                if (!CanWalkTo(x, y, z))
                    continue;

                outX = x;
                outY = y;
                outZ = z;
                return true;
            }
        }
    }

    return false;
}

// Whether a spot can see a unit. The bot is not standing there yet, so its own position is no
// use and the ray has to be cast from the candidate.
bool CombatBotBaseAI::PositionSeesTarget(float x, float y, float z, Unit const* pTarget) const
{
    if (!pTarget)
        return false;

    return me->IsWithinLOSAtPosition(x, y, z + me->GetCollisionHeight(),
                                     pTarget->GetPositionX(), pTarget->GetPositionY(),
                                     pTarget->GetPositionZ(), true,
                                     pTarget->GetCollisionHeight());
}

// Somewhere the target can be seen from.
//
// This is the missing half of the pair. FindBreakSightSpot answers "where can I hide", and a
// ranged bot spends far more of a fight wanting the opposite: it has walked into range of
// something it cannot see, and the only rule it had was to keep walking at it until it could --
// which is the rule that walks a healer into the pack it was standing clear of.
//
// Searched outward from where the bot already stands rather than around the target, because the
// cheapest correct answer is nearly always a couple of steps sideways to clear a pillar, and a
// search centred on the target finds the far side of the room first.
//
// Ordered by what each test costs. Range is subtraction. The standoff keeps the answer from
// being "walk into melee", which is the failure the straight-line rule had. Height keeps it off
// ledges and stairwells, which are in plain sight of everything and reachable from nothing.
// Sight is one vmap ray. The aggro sweep walks a list already in hand. The mesh route is last
// and is paid only for spots already known to be worth having.
bool CombatBotBaseAI::FindFiringPosition(Unit const* pTarget, float minRange, float maxRange,
                                         float maxTravel,
                                         float& outX, float& outY, float& outZ) const
{
    if (!pTarget || maxTravel <= 0.0f)
        return false;

    float const startX = me->GetPositionX();
    float const startY = me->GetPositionY();

    // The floor is the caller's, because the two users of this want opposite things from it. A
    // bot looking for a shot at something wants to stay out of its reach; a healer looking for
    // sight of the tank wants to stand next to it if that is what it takes.
    float const standoff = minRange;

    // Towards the target first, since a bot blocked by a corner is usually a step or two from
    // clearing it and stepping that way loses no ground.
    float const towardAngle = me->GetAngle(pTarget);
    float const bearingStep = 2.0f * M_PI_F / float(CB_FIRING_BEARINGS);

    for (float radius : CB_FIRING_RADII)
    {
        if (radius > maxTravel)
            break;

        for (uint32 step = 0; step <= CB_FIRING_BEARINGS / 2; ++step)
        {
            for (float sign : { 1.0f, -1.0f })
            {
                if (sign < 0.0f && (step == 0 || step == CB_FIRING_BEARINGS / 2))
                    continue;

                float const angle = towardAngle + sign * float(step) * bearingStep;
                float const x = startX + cos(angle) * radius;
                float const y = startY + sin(angle) * radius;
                float z = me->GetPositionZ();

                me->UpdateAllowedPositionZ(x, y, z);

                float const range = Geometry::GetDistance3D(x, y, z,
                    pTarget->GetPositionX(), pTarget->GetPositionY(), pTarget->GetPositionZ());

                if (range > maxRange || range < standoff)
                    continue;

                if (fabs(z - me->GetPositionZ()) > CB_FIRING_MAX_STEP)
                    continue;

                if (WouldLeaveHeldGround(x, y, z))
                    continue;

                if (!PositionSeesTarget(x, y, z, pTarget))
                    continue;

                if (PathWouldAggroUnengaged(x, y, z))
                    continue;

                if (!CanWalkTo(x, y, z))
                    continue;

                outX = x;
                outY = y;
                outZ = z;
                return true;
            }
        }
    }

    return false;
}

// Step out of what the bot is already standing inside.
//
// Every other rule in this file is a refusal: asked to move somewhere that would wake something,
// the bot declines and stays put. That covers the bot walking into trouble and nothing at all of
// trouble walking into the bot, which in a dungeon is half of it -- a patrol arrives beside a
// resting group, the leader parks the party in a doorway, a mob the group killed respawns. In
// every one of those the bot is inside an aggro radius, no rule objects because no rule is being
// asked, and the pull happens on the creature's schedule rather than the group's.
//
// Searched outward from where the bot stands, bearings from directly away from the offender, so the
// first answer is the shortest step that works. The candidate has to be clear of everything
// unengaged rather than merely clear of the one that prompted the search: retreating out of one
// camp into the next one is not a retreat.
bool CombatBotBaseAI::FindSpotClearOfUnengaged(Unit const* pAwayFrom, float maxTravel,
                                               float& outX, float& outY, float& outZ) const
{
    if (!pAwayFrom || maxTravel <= 0.0f)
        return false;

    float const startX = me->GetPositionX();
    float const startY = me->GetPositionY();

    float const awayAngle = pAwayFrom->GetAngle(me);
    float const bearingStep = 2.0f * M_PI_F / float(CB_BREAK_SIGHT_BEARINGS);

    for (float radius : CB_BREAK_SIGHT_RADII)
    {
        if (radius > maxTravel)
            break;

        for (uint32 step = 0; step <= CB_BREAK_SIGHT_BEARINGS / 2; ++step)
        {
            for (float sign : { 1.0f, -1.0f })
            {
                if (sign < 0.0f && (step == 0 || step == CB_BREAK_SIGHT_BEARINGS / 2))
                    continue;

                float const angle = awayAngle + sign * float(step) * bearingStep;
                float const x = startX + cos(angle) * radius;
                float const y = startY + sin(angle) * radius;
                float z = me->GetPositionZ();

                me->UpdateAllowedPositionZ(x, y, z);

                // Not up or down a storey, for the reason CB_BREAK_SIGHT_MAX_STEP gives: a spot a
                // ledge below is in plain view of everything down there and is not somewhere a
                // bot can get back from.
                if (fabs(z - me->GetPositionZ()) > CB_BREAK_SIGHT_MAX_STEP)
                    continue;

                // Ground the bot has been told to hold is not ground it walks off to be safe.
                if (WouldLeaveHeldGround(x, y, z))
                    continue;

                // The geometric form, and the whole route rather than the destination. Under
                // orders the discretionary form approves of everything, which would make the
                // first candidate win and the first candidate is barely a step.
                if (PathWouldAggroUnengaged(x, y, z))
                    continue;

                if (!CanWalkTo(x, y, z))
                    continue;

                outX = x;
                outY = y;
                outZ = z;
                return true;
            }
        }
    }

    return false;
}

// The same search, measured from a patch of ground instead of a creature.
//
// Splitting the radii is deliberate: this reuses the break-sight ladder, because what it is
// escaping is the same size as what that ladder was cut for -- a five yard cloud is cleared by
// the first rung and a twenty yard field by the last, and anything that needed further than
// twenty two yards would be a fact about the room rather than about the patch.
//
// The one extra condition over the creature form is clearRadius: a candidate has to be outside
// the hazard as well as reachable, which is the entire point and is not something the bearing
// alone guarantees on sloped ground.
bool CombatBotBaseAI::FindSpotClearOfPoint(float px, float py, float clearRadius, float maxTravel,
                                           float& outX, float& outY, float& outZ,
                                           float keepWithin,
                                           std::vector<AvoidCircle> const* avoid,
                                           WorldObject const* pStayNear,
                                           float stayNearRange) const
{
    if (maxTravel <= 0.0f)
        return false;

    float const startX = me->GetPositionX();
    float const startY = me->GetPositionY();

    float const awayAngle = atan2(startY - py, startX - px);
    float const bearingStep = 2.0f * M_PI_F / float(CB_BREAK_SIGHT_BEARINGS);

    for (float radius : CB_BREAK_SIGHT_RADII)
    {
        if (radius > maxTravel)
            break;

        for (uint32 step = 0; step <= CB_BREAK_SIGHT_BEARINGS / 2; ++step)
        {
            for (float sign : { 1.0f, -1.0f })
            {
                if (sign < 0.0f && (step == 0 || step == CB_BREAK_SIGHT_BEARINGS / 2))
                    continue;

                float const angle = awayAngle + sign * float(step) * bearingStep;
                float const x = startX + cos(angle) * radius;
                float const y = startY + sin(angle) * radius;
                float z = me->GetPositionZ();

                me->UpdateAllowedPositionZ(x, y, z);

                // Out of the patch, which the bearing does not guarantee on its own once the
                // ladder starts sweeping sideways.
                float const dx = x - px;
                float const dy = y - py;
                float const fromPoint = dx * dx + dy * dy;
                if (fromPoint <= (clearRadius * clearRadius))
                    continue;

                if (keepWithin > 0.0f && fromPoint > (keepWithin * keepWithin))
                    continue;

                // Somewhere the bot can still do its job from, when the caller knows what that
                // means. The bearing sweep starts directly away from the point and fans out, so
                // with nothing else to say otherwise the first acceptable candidate wins and the
                // direction is whatever the geometry happened to offer. For a healer stepping out
                // of a field that is a coin flip on whether it lands on the tank's side of the
                // boss or the far side of the room, and the far side clears the field while
                // putting the one person it exists to keep alive out of reach.
                if (pStayNear && stayNearRange > 0.0f &&
                    pStayNear->GetDistance(x, y, z) > stayNearRange)
                    continue;

                // Clear of every other patch as well, not merely of the one being stepped out of.
                // Without this a bot in overlapping clouds steps out of the deepest straight into
                // the next, steps out of that one back towards the first, and shuffles between
                // them for the rest of the fight taking the damage from whichever it is standing
                // in. A tank went sixty one percent to four that way without its rotation running
                // once, because every tick was spent on the step.
                if (avoid)
                {
                    bool landsInAnother = false;
                    for (AvoidCircle const& circle : *avoid)
                    {
                        float const ax = x - circle.x;
                        float const ay = y - circle.y;
                        if ((ax * ax + ay * ay) <= (circle.radius * circle.radius))
                        {
                            landsInAnother = true;
                            break;
                        }
                    }

                    if (landsInAnother)
                        continue;
                }

                if (fabs(z - me->GetPositionZ()) > CB_BREAK_SIGHT_MAX_STEP)
                    continue;

                if (WouldLeaveHeldGround(x, y, z))
                    continue;

                if (PathWouldAggroUnengaged(x, y, z))
                    continue;

                if (!CanWalkTo(x, y, z))
                    continue;

                outX = x;
                outY = y;
                outZ = z;
                return true;
            }
        }
    }

    return false;
}

bool CombatBotBaseAI::FindSafeDetour(float destX, float destY, float destZ,
                                     float& outX, float& outY, float& outZ) const
{
    float const startX = me->GetPositionX();
    float const startY = me->GetPositionY();

    float const dx = destX - startX;
    float const dy = destY - startY;
    float const distance = sqrt(dx * dx + dy * dy);

    if (distance < CB_PATH_SAMPLE_STEP)
        return false;

    float const directAngle = atan2(dy, dx);

    // How far along to place the waypoint. Short of the destination on a wide swing, because the
    // point of swinging wide is to not be on the direct line, and a full length leg at forty five
    // degrees ends up further from the destination than it started.
    float const legLength = std::min(distance, CB_DETOUR_LEG_LENGTH);

    for (float offset : CB_DETOUR_ANGLES)
    {
        // Both ways round, nearer bearings first, so the detour is the smallest one that works.
        for (float sign : { 1.0f, -1.0f })
        {
            if (offset == 0.0f && sign < 0.0f)
                continue;

            float const angle = directAngle + offset * sign;
            float const x = startX + cos(angle) * legLength;
            float const y = startY + sin(angle) * legLength;
            float z = me->GetPositionZ();

            me->UpdateAllowedPositionZ(x, y, z);

            // Going wide is still going, and a detour that leaves the ground the group is holding
            // is the failure this was meant to avoid taking a longer route to.
            if (WouldLeaveHeldGround(x, y, z))
                continue;

            // Aggro first, because it is arithmetic against a list already in hand and the
            // reachability test below is a mesh query.
            //
            // The geometric form, not the discretionary one. This is a search for a clean leg
            // rather than a decision to stand still, and under orders the discretionary form
            // answers "nothing is in the way" about every candidate -- which makes the first
            // one win, and the first one is the direct line this was called to get off.
            if (PathWouldAggroUnengaged(x, y, z))
                continue;

            // And it has to be somewhere the bot can actually walk to, which is a question for
            // the pathfinder and not for line of sight. See CanWalkTo.
            //
            // Walk to *in about a leg*, and that half is the one Pool of Tears taught. The candidate
            // is placed by bearing and its height taken from whatever floor lies under that spot,
            // so in terraced ground a twelve yard leg can land on a ledge above the bot whose only
            // way up is the long way round. The route is real and arrives, so reachability alone
            // approves it, and a shaman healer under an attack order there walked a spiral ramp
            // away from the fight on a point move until the tank was seventy yards off. A leg
            // whose walk is much longer than the leg is not a detour, it is a different journey.
            if (!CanWalkTo(x, y, z, legLength * CB_DETOUR_MAX_ROUTE_FACTOR))
                continue;

            outX = x;
            outY = y;
            outZ = z;
            return true;
        }
    }

    return false;
}

bool CombatBotBaseAI::WouldSpellPullExtraEnemies(Unit const* pTarget, SpellEntry const* pSpellEntry) const
{
    if (!pSpellEntry || !pTarget || pSpellEntry->IsPositiveSpell())
        return false;

    // Only spells that touch more than what they are aimed at. A single target spell cannot pull
    // anything the bot has not already chosen to fight, and asking this of every nuke in every
    // rotation would be a cell visit per cast.
    bool reachesPastTheTarget = pSpellEntry->IsAreaOfEffectSpell();

    // Chain spells are not flagged as area effects and behave like them for this purpose: the
    // extra targets are chosen by the spell out of whatever is standing near the first one, so the
    // bot has no say in what it hits. Multi-Shot is the case that taught this - a hunter opening
    // with it on the edge of a camp pulls the camp, and every movement rule the bot has approved
    // of where it was standing.
    if (!reachesPastTheTarget)
    {
        for (uint32 chainTargets : pSpellEntry->EffectChainTarget)
        {
            if (chainTargets > 1)
            {
                reachesPastTheTarget = true;
                break;
            }
        }
    }

    if (!reachesPastTheTarget)
        return false;

    // The widest of the three effects, not the first one with a figure. Effects on one spell can
    // carry different radii, and what matters is the furthest the spell reaches.
    float radius = 0.0f;
    for (uint32 radiusIndex : pSpellEntry->EffectRadiusIndex)
    {
        if (!radiusIndex)
            continue;

        radius = std::max(radius, Spells::GetSpellRadius(sSpellRadiusStore.LookupEntry(radiusIndex)));
    }

    if (radius <= 0.0f)
        radius = CB_SPELL_SPLASH_FALLBACK_RADIUS;

    float const centreX = pTarget->GetPositionX();
    float const centreY = pTarget->GetPositionY();
    float const centreZ = pTarget->GetPositionZ();

    Creature* pCreature = me->FindUnengagedCreatureInRadius(centreX, centreY, centreZ, radius,
        GetApproachAnywayEntries(), pTarget, me->GetAttackOrders());
    if (!pCreature)
        return false;

    if (sWorld.getConfig(CONFIG_BOOL_PARTY_BOT_COMBAT_LOG))
    {
        time_t const now = time(nullptr);
        if (!m_lastSpellPullLog || (now - m_lastSpellPullLog) >= CB_PULL_LOG_INTERVAL)
        {
            m_lastSpellPullLog = now;
            sLog.Out(LOG_BASIC, LOG_LVL_MINIMAL,
                     "[BotCombat] spellblock bot='%s' role=%s lvl=%u held '%s' (radius %.1fy on "
                     "'%s'): '%s' (lvl %u) is %.1fy from the middle of it and in no fight",
                     me->GetName(), GetRoleName(GetRole()), me->GetLevel(),
                     pSpellEntry->SpellName[0].c_str(), radius, pTarget->GetName(),
                     pCreature->GetName(), pCreature->GetLevel(),
                     pCreature->GetDistance(centreX, centreY, centreZ));
        }
    }

    return true;
}

bool CombatBotBaseAI::WouldFearPullExtraEnemies() const
{
    std::list<Unit*> enemies;
    me->GetEnemyListInRadiusAround(me, CB_FEAR_FLEE_RADIUS, enemies);

    for (Unit* pEnemy : enemies)
    {
        Creature* pCreature = pEnemy->ToCreature();
        if (!pCreature || !pCreature->IsAlive())
            continue;

        // Already in the fight, so it cannot be brought into it.
        if (pCreature->IsInCombat())
            continue;

        if (sWorld.getConfig(CONFIG_BOOL_PARTY_BOT_COMBAT_LOG))
        {
            time_t const now = time(nullptr);
            if (!m_lastFearLog || (now - m_lastFearLog) >= CB_PULL_LOG_INTERVAL)
            {
                m_lastFearLog = now;
                sLog.Out(LOG_BASIC, LOG_LVL_MINIMAL,
                         "[BotCombat] fearblock bot='%s' role=%s lvl=%u held a fear with '%s' (lvl %u) "
                         "%.1fy away, inside the flee band, on map %u",
                         me->GetName(), GetRoleName(GetRole()), me->GetLevel(),
                         pCreature->GetName(), pCreature->GetLevel(),
                         me->GetDistance(pCreature), me->GetMapId());
            }
        }

        return true;
    }

    return false;
}

// Death Coil's three seconds are about fifteen yards of running, and a pack notices at about twenty.
static constexpr float CB_HORROR_PULL_RADIUS = 35.0f;

bool CombatBotBaseAI::WouldFleeingTargetPull(Unit const* pTarget) const
{
    if (!pTarget)
        return false;

    std::list<Unit*> enemies;
    me->GetEnemyListInRadiusAround(pTarget, CB_HORROR_PULL_RADIUS, enemies);
    for (Unit* pEnemy : enemies)
    {
        Creature* pCreature = pEnemy ? pEnemy->ToCreature() : nullptr;
        if (pCreature && pCreature != pTarget && pCreature->IsAlive() && !pCreature->IsInCombat() &&
            pCreature->GetCreatureType() != CREATURE_TYPE_CRITTER && pCreature->IsHostileTo(me))
            return true;
    }
    return false;
}

// Whether this bot is closer than the tank to something nobody has pulled yet.
//
// The geometric half of the pull order, kept apart from the waiting so that the two callers can
// answer it differently. A chase waits, with a timeout, because standing still is recoverable and
// a bad pull may not be. A gap closer simply declines: refusing to Sprint costs a second of travel
// and can never strand anybody, so it needs no escape hatch.
bool CombatBotBaseAI::IsAheadOfTankOnPull(Unit const* pVictim) const
{
    if (m_role == ROLE_TANK || !pVictim || pVictim->IsInCombat())
        return false;

    // ZG Jin'do: begin
    // His Healing Ward and Brain Wash Totem never enter combat, so this read them as unpulled and
    // held every bot nearer to one than the tank, while the ward healed him 10,000 every three
    // seconds. There is no pull to wait for: he is already fighting when he drops them.
    if (pVictim->GetEntry() == 14987 || pVictim->GetEntry() == 15112)
        return false;
    // ZG Jin'do: end

    Player* pTank = GetGroupMainTank();
    if (!pTank || pTank == me || !pTank->IsAlive() || pTank->GetMapId() != me->GetMapId())
        return false;

    if (me->GetDistance(pVictim) < pTank->GetDistance(pVictim) + CB_TANK_LEAD_MARGIN)
        return true;

    // The rest of its pack as well, not only the one the order named. On 2026-12-23 Plix and Grav
    // walked at a Lava Elemental from the same side, Plix 22.0 yards out and Grav 21.8, and the
    // Flameguard beside it, nearer to the mage, took her as the pull: the whole pack landed on a
    // cloth wearer with the tank still walking, and Grav never had a mob for the next seven
    // seconds. A bot nearer than the tank to any unpulled mob within a pack's width of the target
    // waits. And one that is not melee, which has no reason to close inside a mob's aggro radius
    // before the tank has the pack, keeps out of every one of them while the target is unpulled.
    static float const CB_TANK_LEAD_PACK_RADIUS = 15.0f;
    static float const CB_TANK_LEAD_AGGRO_MARGIN = 4.0f;
    bool const melee = m_role == ROLE_MELEE_DPS;
    std::list<Unit*> pack;
    me->GetEnemyListInRadiusAround(pVictim, CB_TANK_LEAD_PACK_RADIUS, pack);
    for (Unit* pUnit : pack)
    {
        Creature const* pMate = pUnit ? pUnit->ToCreature() : nullptr;
        if (!pMate || pMate == pVictim || !me->IsUnengagedPullCandidate(pMate))
            continue;
        if (me->GetDistance(pMate) < pTank->GetDistance(pMate) + CB_TANK_LEAD_MARGIN)
            return true;
    }
    if (!melee)
    {
        // The target itself by hand: it is this bot's victim, which the shared check skips.
        if (Creature const* pTarget = pVictim->ToCreature())
        {
            float const aggro = pTarget->GetAttackDistance(me);
            if (aggro > 0.0f && pTarget->GetDistance(me) < aggro + CB_TANK_LEAD_AGGRO_MARGIN)
                return true;
        }
        for (Unit* pUnit : pack)
        {
            Creature const* pMate = pUnit ? pUnit->ToCreature() : nullptr;
            if (pMate && pMate != pVictim &&
                me->WouldPositionAggroCreature(pMate, me->GetPositionX(), me->GetPositionY(),
                                               me->GetPositionZ(), CB_TANK_LEAD_AGGRO_MARGIN))
                return true;
        }
    }
    return false;
}

void CombatBotBaseAI::BeginChasing(Unit* pVictim) const
{
    // A bot told to hold a spot does not chase, and this is the single door every chase in the class
    // rotations goes through. Refusing here rather than at the dozen call sites is what keeps the
    // hold from being one forgotten branch away from a bot wandering off on its own.
    if (IsMovementPinned())
        return;

    if (RefusesChaseFromStack(pVictim))
        return;

    // Nor does a bot holding ground its instance named follow something off it.
    //
    // This is the whole of the gauntlet rule and it is a refusal rather than a detour, because
    // there is no route to the foot of a staircase that does not end at the foot of the
    // staircase. Standing still is the correct play: in an event built this way the next one
    // arrives on its own, and the bot that went to meet it arrives among the forty that have not
    // been released yet.
    //
    // Melee included, and melee especially. A ranged bot that cannot close simply keeps firing;
    // a melee bot that cannot close does nothing at all for a few seconds, and that is a far
    // better trade than the pull.
    if (pVictim && WouldLeaveHeldGround(pVictim->GetPositionX(), pVictim->GetPositionY(),
                                        pVictim->GetPositionZ()))
    {
        NoteEvent("holdline");
        if (IsCombatLogged())
        {
            sLog.Out(LOG_BASIC, LOG_LVL_MINIMAL,
                     "[BotCombat] holdline bot='%s' role=%s did not follow '%s' off the ground it "
                     "is holding (target at %.1f %.1f %.1f)",
                     me->GetName(), GetRoleName(m_role), pVictim->GetName(),
                     pVictim->GetPositionX(), pVictim->GetPositionY(), pVictim->GetPositionZ());
        }
        return;
    }

    // Let the tank arrive first.
    //
    // The order every group of players runs on and the one thing no bot here was told: whoever is
    // tanking walks in, takes the hit, and everybody else closes behind them. Without it the party
    // converges on the target as five independent bots at five different speeds, and whichever one
    // happens to be nearest is the one that pulls. One Antu'sul attempt has the priest inside his
    // aggro radius with the boss already swinging at it, and the tank's threat measured one second
    // later at four -- the healer had the boss from the first swing, died seventeen seconds in, and
    // the fight was lost before the tank had landed a Sunder.
    //
    // Only against something the group is not yet fighting. The instant the target is in combat
    // this stops applying entirely and the ordinary chase resumes, because from then on the threat
    // table decides who it hits and standing back buys nothing.
    //
    // Distance rather than any notion of formation, because that is the whole of what matters:
    // being further from the target than the tank is. A bot already behind the tank is untouched
    // by this and keeps walking.
    if (IsAheadOfTankOnPull(pVictim))
    {
        {
            uint32 const now = WorldTimer::getMSTime();
            if (!m_tankLeadHoldSince)
                m_tankLeadHoldSince = now;

            // Bounded, and deliberately so. Every rule in this file that refuses a movement has at
            // some point refused it forever -- a waypoint that never becomes safe, a pull that
            // never lands -- and a party frozen behind a tank that is itself being held is the
            // same failure wearing this rule's name. After the timeout the bot goes anyway: a bad
            // pull is recoverable and a party standing still in a boss room is not.
            if (WorldTimer::getMSTimeDiff(m_tankLeadHoldSince, now) < CB_TANK_LEAD_MAX_HOLD_MS)
            {
                NoteEvent("tanklead");
                if (IsCombatLogged())
                {
                    Player* pTank = GetGroupMainTank();
                    sLog.Out(LOG_BASIC, LOG_LVL_MINIMAL,
                             "[BotCombat] tanklead bot='%s' role=%s waited for '%s' to reach "
                             "'%s' first (me %.1fy, tank %.1fy)",
                             me->GetName(), GetRoleName(m_role),
                             pTank ? pTank->GetName() : "the tank",
                             pVictim->GetName(), me->GetDistance(pVictim),
                             pTank ? pTank->GetDistance(pVictim) : 0.0f);
                }

                // Waiting means standing, not trailing the leader off somewhere while the tank
                // walks in: a rogue that followed a mage backing out of a pull ended up further
                // from the fight than where it started.
                // A chase already running too: the refusal above stops the next one starting, and
                // on 2026-12-23 Plix's chase carried her from 26 yards to 22 while every tick
                // logged her waiting.
                MovementGeneratorType const moving = me->GetMotionMaster()->GetCurrentMovementGeneratorType();
                if (moving == FOLLOW_MOTION_TYPE || moving == CHASE_MOTION_TYPE)
                {
                    me->GetMotionMaster()->MoveIdle();
                    me->StopMoving();
                }
                return;
            }
        }
    }
    else
    {
        m_tankLeadHoldSince = 0;
    }

    if ((m_role == ROLE_RANGE_DPS || m_role == ROLE_HEALER) &&
        IsRangedDamageClass(me->GetClass()) &&
       !IsAttackSpeedOverridenForm(me->GetShapeshiftForm()) &&
       (me->GetPowerPercent(POWER_MANA) > 10.0f || me->GetWeaponForAttack(RANGED_ATTACK, true, true)))
    {
        // The standoff a caster takes up is the movement it makes most, and it was the one movement
        // with no thought behind it: twenty five yards from the mob being fought, in whatever
        // direction the bot happened to already be, with reference to nothing else in the room. The
        // aggro check went in on the two paths where a bot backs out of melee and not on this one,
        // which is the one every ranged bot and every healer uses in every fight.
        //
        // Good enough where it stands, so it stays there. A bot that can see its target and is
        // already inside the band it would have picked has nothing to gain by shuffling into a
        // tidier spot, and plenty to lose: the route to one runs past whatever else is in the room,
        // the aggro rule turns the route down, and the bot spends the fight motionless having
        // contributed nothing at all. One Wailing Caverns pull has a hunter refuse three firing
        // positions in ten seconds while the group it had just pulled for died around it, every
        // refusal correct in isolation and the sum of them a wipe.
        //
        // What this particular creature demands, which is nothing at all unless the instance says
        // otherwise. Where it says something it is because the creature has a melee area effect
        // with a published radius - Grasping Vines reaches ten yards and roots and stuns
        // everything inside it - and the ten yard floor below is inside that.
        float const tacticalStandoff = GetTacticalStandoff(pVictim);
        float const minimumDistance = std::max(tacticalStandoff,
                                               CB_CASTER_CHASE_DISTANCES[CB_CASTER_CHASE_COUNT - 1]);

        // Bounded below as well as above, so this does not excuse standing in melee: a caster that
        // has been closed on still backs out, which is what the distances below are for.
        float const distance = me->GetDistance(pVictim);
        if (distance <= CB_CASTER_CHASE_DISTANCES[0] &&
            distance >= minimumDistance &&
            me->IsWithinLOSInMap(pVictim))
        {
            // Still say what distance to hold. Returning without setting it leaves whatever the
            // bot had, and a caster that has never had one set has zero -- which the chase
            // generator reads as melee and walks it to the target's feet. That is how a warlock
            // ended up yo-yoing: something backed it out to twenty, the chase pulled it straight
            // back to two, and its pet, which follows the owner, kept exceeding its own leash to
            // the target and being recalled before it landed a hit.
            if (!me->HasDistanceCasterMovement())
                me->SetCasterChaseDistance(std::max(distance, minimumDistance));

            return;
        }

        // Take the longest distance that is actually safe instead of the longest distance. The spot
        // tested is the point that far from the victim along the bearing the bot is already on,
        // which is where the chase generator settles it; an approximation, since the generator
        // keeps adjusting as the target moves, but the same approximation the distancing check uses
        // and near enough to catch a station sitting inside the next pack.
        // Seeded with the floor as well as the ceiling, because a creature demanding more room than
        // the longest candidate on the list breaks out of the loop before the body ever runs, and
        // the seed is then the whole answer.
        float chaseDistance = std::max(CB_CASTER_CHASE_DISTANCES[0], minimumDistance);

        // A station that cannot see the target is not a station, it is a place to stand while
        // every cast fails. Nothing here asked: the distance was picked for safety alone, the
        // bot settled behind whatever was between it and the mob, and the blind handler then
        // spent several ticks doing nothing before walking it down the line into the room.
        //
        // Two passes rather than one test, because safety and sight can disagree and safety has
        // to win: an unseen target costs this bot its damage, and a woken pack costs the group
        // the fight. So the first distance that is both is taken, and the first that is merely
        // safe is kept in case none of them is both.
        bool foundVisible = false;
        float safeDistance = chaseDistance;
        bool foundSafe = false;

        for (float candidate : CB_CASTER_CHASE_DISTANCES)
        {
            // Never walk in past what the creature demands. The list descends, so once a candidate
            // is inside the floor every remaining one is too, and the last safe distance already
            // held in chaseDistance is the answer.
            if (candidate < minimumDistance)
                break;

            float x, y, z;
            pVictim->GetNearPoint(me, x, y, z, 0, candidate, pVictim->GetAngle(me));

            if (WouldPositionPullExtraEnemies(x, y, z))
                continue;

            if (!foundSafe)
            {
                foundSafe = true;
                safeDistance = candidate;
            }

            if (PositionSeesTarget(x, y, z, pVictim))
            {
                chaseDistance = candidate;
                foundVisible = true;
                break;
            }
        }

        if (!foundVisible)
            chaseDistance = foundSafe ? safeDistance : chaseDistance;

        // Falling out of that loop without a safe answer leaves the closest, which is the least bad
        // of them: nothing on the list is safe, so the bot may as well be standing where the fight
        // it is already in already has aggro.
        me->SetCasterChaseDistance(chaseDistance);
    }
    else if (me->HasDistanceCasterMovement())
        me->SetCasterChaseDistance(0.0f);

    // Melee damage stands behind its target, for Backstab and to stay off the front where a parry
    // costs it. But behind the target is a position like any other, and this was the one position
    // nothing ever checked: told to kill something on the edge of a camp, a rogue would walk around
    // it into the camp, because the angle is handed to the chase generator and the generator has no
    // idea what a pull is. Stand in front instead when the rear is not safe. Losing Backstab is a
    // fraction of this bot's damage; waking a second pack costs the group the fight.
    float chaseAngle = 0.0f;

    if (m_role == ROLE_MELEE_DPS)
    {
        chaseAngle = GetMeleeChaseAngle(pVictim);

        float x, y, z;
        pVictim->GetNearPoint(me, x, y, z, 0, pVictim->GetObjectBoundingRadius() + 1.0f,
                              pVictim->GetOrientation() + chaseAngle);

        if (WouldPositionPullExtraEnemies(x, y, z) && MeleeFallsBackToFront(pVictim))
        {
            chaseAngle = 0.0f;
            NoteEvent("frontstand");

            if (sWorld.getConfig(CONFIG_BOOL_PARTY_BOT_COMBAT_LOG))
            {
                sLog.Out(LOG_BASIC, LOG_LVL_MINIMAL,
                         "[BotCombat] frontstand bot='%s' stayed in front of '%s': behind it is "
                         "inside something else's aggro radius",
                         me->GetName(), pVictim->GetName());
            }
        }

        // Remembered so it can be undone. Standing in front costs Backstab, both stealth openers,
        // and the rule that nothing can parry or block what it cannot see, so it is a fallback for
        // as long as the rear is unsafe and no longer.
        m_chasingInFront = (chaseAngle == 0.0f);
    }

    // Fight this one from the spot its instance names, not from wherever the chase ends up.
    //
    // Only melee, and only the approach. A knockback fight is not lost to the knockback -- it is
    // lost to what the bot does afterwards, which is to pick itself up wherever it landed and walk
    // back in on whatever bearing that happens to leave. Sent back to the same anchor every time,
    // the bot spends the fight in the one place where the throw is absorbed by the bank behind it
    // rather than crossing the room.
    //
    // Ranged and healers are left alone deliberately: their answer to an area knockback is the
    // standoff, which they already have from the same table entry, and walking them to a spot
    // chosen for its wall would walk them into the radius it exists to survive.
    if (pVictim && (m_role == ROLE_TANK || m_role == ROLE_MELEE_DPS))
    {
        float anchorX, anchorY, anchorZ, anchorRadius;
        if (GetFightAnchor(pVictim, anchorX, anchorY, anchorZ, anchorRadius))
        {
            float const fromAnchor = me->GetDistance(anchorX, anchorY, anchorZ);

            if (fromAnchor > anchorRadius)
            {
                if (IsCombatLogged())
                {
                    sLog.Out(LOG_BASIC, LOG_LVL_MINIMAL,
                             "[BotCombat] anchor bot='%s' role=%s walked back to the fight spot "
                             "for '%s', %.1fy off it",
                             me->GetName(), GetRoleName(m_role), pVictim->GetName(), fromAnchor);
                }

                TagMove(__func__)->MovePoint(0, anchorX, anchorY, anchorZ, MOVE_PATHFINDING | MOVE_RUN_MODE);
                return;
            }

            // Standing on it. Hold rather than chase, so that a boss stepping a yard sideways
            // does not walk the whole melee line off the wall it is standing against -- the
            // threat table brings him back, and the anchor is inside his reach by construction.
            //
            // Unless he has genuinely left. An anchor that is held against a boss on the far side
            // of the room is a melee line standing in a corner hitting nothing, which is a worse
            // failure than the one this exists to fix and an easy one to mistake for it. Past the
            // ring plus a body length the hold gives way and the ordinary chase resumes.
            if (pVictim->GetDistance(anchorX, anchorY, anchorZ) <= anchorRadius + CB_ANCHOR_SLACK)
                return;

            if (IsCombatLogged())
            {
                sLog.Out(LOG_BASIC, LOG_LVL_MINIMAL,
                         "[BotCombat] anchorbreak bot='%s' gave up the fight spot: '%s' is %.1fy "
                         "off it and not coming back on its own",
                         me->GetName(), pVictim->GetName(),
                         pVictim->GetDistance(anchorX, anchorY, anchorZ));
            }
        }
    }

    // Steer round what the direct line would wake, rather than walking through it.
    //
    // The pull rules all stand aside under orders, for a good reason: told to go and kill
    // something, a bot that stops short because the way is not clean has refused the order while
    // looking like it accepted it, and in a dungeon there is no route to anything that passes
    // nothing else. But "do not stop" was implemented as "do not look", and the two are not the
    // same. A player given the same order walks around the camp; only if there is no way round
    // does it go through.
    //
    // One leg at a time, and only while there is still ground to cover -- inside melee range
    // there is nothing left to steer. The next update runs this again from wherever the leg
    // ended, so the detour is re-judged against everything that has moved meanwhile, and the
    // moment the remaining line is clean the chase generator takes over again.
    if (me->HasAttackOrders() && !me->CanReachWithMeleeAutoAttack(pVictim))
    {
        float const victimX = pVictim->GetPositionX();
        float const victimY = pVictim->GetPositionY();
        float const victimZ = pVictim->GetPositionZ();

        if (PathWouldAggroUnengaged(victimX, victimY, victimZ))
        {
            float detourX, detourY, detourZ;
            if (FindSafeDetour(victimX, victimY, victimZ, detourX, detourY, detourZ))
            {
                if (IsCombatLogged())
                {
                    sLog.Out(LOG_BASIC, LOG_LVL_MINIMAL,
                             "[BotCombat] orderdetour bot='%s' role=%s went wide to (%.1f %.1f) "
                             "on the way to '%s' rather than straight through what is between",
                             me->GetName(), GetRoleName(m_role), detourX, detourY,
                             pVictim->GetName());
                }

                TagMove(__func__)->MovePoint(0, detourX, detourY, detourZ, MOVE_PATHFINDING | MOVE_RUN_MODE);
                return;
            }

            // No way round, so through it is: the order stands and the alternative is a bot
            // that has stopped. This is the case the rule standing aside was written for.
        }
    }

    // Offset 1 at an angle puts the chase point on the far side of the hitbox.
    // The spline goes through the body, and the generator then turns the bot
    // back around. Anyone who does not need a rear point stops when a swing
    // can land: offset 0 is the branch that does that.
    //
    // A rogue (and a cat) is not done on the front. They walk around the
    // outside, one step at a time, and stand only once they are behind.
    bool const cat = me->GetClass() == CLASS_DRUID && me->GetShapeshiftForm() == FORM_CAT;
    bool const needsRear = m_role == ROLE_MELEE_DPS && chaseAngle != 0.0f &&
                           (me->GetClass() == CLASS_ROGUE || cat);
    if (needsRear)
    {
        bool const inMelee = me->CanReachWithMeleeAutoAttack(pVictim);
        bool const behind = me->IsBehindTarget(pVictim, false);
        if (inMelee && behind)
        {
            MovementGeneratorType const gen = me->GetMotionMaster()->GetCurrentMovementGeneratorType();
            if (gen == CHASE_MOTION_TYPE || gen == POINT_MOTION_TYPE)
                me->GetMotionMaster()->MoveIdle();
            if (!me->HasInArc(pVictim, M_PI_F / 2.0f))
                me->SetFacingTo(me->GetAngle(pVictim));
            return;
        }

        float const want = Geometry::NormalizeOrientation(pVictim->GetOrientation() + chaseAngle);
        float const have = pVictim->GetAngle(me);
        float delta = want - have;
        while (delta > M_PI_F)
            delta -= 2.0f * M_PI_F;
        while (delta < -M_PI_F)
            delta += 2.0f * M_PI_F;
        float step = delta;
        if (step > 0.8f)
            step = 0.8f;
        if (step < -0.8f)
            step = -0.8f;

        // One yard off its edge. GetNearPoint already adds the target's bounding radius, so the
        // five yards this used to ask for sat on top of it and put the point just outside melee
        // reach: the rogue arrived behind the mob, a few tenths too far to swing, and was sent
        // back to the same spot every tick for the rest of the fight. Slick stood at 4.6 yards
        // from an Enforcer and an Ogre-Mage this way, auto attack on, dealing nothing.
        float x = 0.0f, y = 0.0f, z = 0.0f;
        pVictim->GetNearPoint(me, x, y, z, 0.0f, 1.0f, have + step);

        if (me->IsMoving() &&
            me->GetMotionMaster()->GetCurrentMovementGeneratorType() == POINT_MOTION_TYPE)
        {
            float dx = 0.0f, dy = 0.0f, dz = 0.0f;
            if (me->GetMotionMaster()->GetDestination(dx, dy, dz) &&
                std::hypot(dx - x, dy - y) < 3.0f)
                return;
        }

        TagMove(__func__)->MovePoint(0, x, y, z, MOVE_PATHFINDING | MOVE_RUN_MODE);
        m_rearStepping = true;      // PartyBotAI::UpdateAI ends the walk once it is there
        return;
    }

    if (m_role == ROLE_MELEE_DPS || m_role == ROLE_TANK)
    {
        TagMove(__func__)->MoveChase(pVictim, 0.0f, 0.0f);
        return;
    }

    TagMove(__func__)->MoveChase(pVictim, 1.0f, chaseAngle);
}

// A totem benefits the shaman's own party within this range of where it was planted, which is
// what makes the choice a question about the people standing nearby rather than about the shaman.
static float const TOTEM_AURA_RADIUS = 20.0f;

// Magma Totem only reaches enemies packed in close, so it is worth the slot over Searing Totem
// only when several of them are.
static float const MAGMA_TOTEM_RADIUS = 8.0f;
static float const FIRE_NOVA_TOTEM_RADIUS = 10.0f;
// How far a Searing Totem's bolt reaches. Read as a plain number rather than off the spell because
// what it is guarding is a decision not to drop the totem at all, and being wrong by a yard in the
// safe direction costs one totem while being wrong the other way costs the group a sheep.
static float const SEARING_TOTEM_RANGE = 22.0f;

// Below this the shaman counts itself as a reason for Mana Spring. See SurveyTotemAudience.
static constexpr float CB_TOTEM_SELF_MANA_SPRING_PCT = 60.0f;

// A slot dropped into this recently is not picked up again for being out of reach. The group
// walking after a kiting tank stops and starts every few seconds, and a totem laid at every stop
// is the shaman's mana spent on the walk.
static constexpr uint32 CB_TOTEM_PICKUP_COOLDOWN_MS = 12000;
// Who counts as still with the group when asking whether it has walked off from a totem.
// Anyone further is a straggler or dead, and neither is a reason to move the totem.
static constexpr float CB_TOTEM_PARTY_SCAN_RANGE = 40.0f;

// How long the reason for a reactive totem has to have been gone before the ordinary one goes
// back. Tremor waits longest: a fear on a repeat leaves gaps where nobody is feared, and putting
// Strength of Earth back into each one would hand the next fear a clear run.
static constexpr uint32 CB_TOTEM_RESTORE_TREMOR_MS = 15000;
static constexpr uint32 CB_TOTEM_RESTORE_CLEANSE_MS = 8000;
static constexpr uint32 CB_TOTEM_RESTORE_RESISTANCE_MS = 5000;

CombatBotBaseAI::TotemAudience CombatBotBaseAI::SurveyTotemAudience() const
{
    TotemAudience audience;

    // Counted by role rather than by class, because the class alone cannot tell a shaman that
    // stands in the front rank from one that heals from the back, and Windfury Totem is worth
    // nothing to the second. Counting by class would also have every shaman count itself as
    // melee and so make the answer the same for every group.
    uint32 nTank = 0;
    uint32 nMelee = 0;
    uint32 nHealer = 0;
    uint32 nCaster = 0;

    auto const account = [&](Player const* pMember, bool inReach)
    {
        audience.members++;

        CombatBotRoles const role = GetEffectiveRole(pMember);
        if (role == ROLE_TANK)
            ++nTank;
        else if (role == ROLE_MELEE_DPS)
            ++nMelee;
        else if (role == ROLE_HEALER)
            ++nHealer;
        else if (role == ROLE_RANGE_DPS)
            ++nCaster;

        bool const meleeRole = role == ROLE_MELEE_DPS || role == ROLE_TANK;
        bool const weaponMelee = meleeRole && IsMeleeWeaponClass(pMember->GetClass());

        // A druid in cat or bear form fights in melee whatever its role reads, and one whose role
        // is melee or tank is about to be in one. It gains from strength, agility and a weapon
        // proc like anyone else in the front rank, and from Windfury not at all.
        ShapeshiftForm const form = pMember->GetShapeshiftForm();
        bool const feral = pMember->GetClass() == CLASS_DRUID &&
                           (meleeRole || form == FORM_CAT || form == FORM_BEAR || form == FORM_DIREBEAR);

        bool const tank = role == ROLE_TANK ||
                          (pMember->GetClass() == CLASS_DRUID && (form == FORM_BEAR || form == FORM_DIREBEAR));
        if (tank && (!pMember->IsInCombat() || !pMember->GetAttackers().empty()))
            audience.tanksHit++;

        if (pMember == me)
        {
            audience.selfMelee = weaponMelee;

            // A healer's mana is the group's, and a caster's is its damage, so either one short of
            // it is a reason for Mana Spring with nobody else in reach to drink from it. An
            // enhancement shaman's mana is a few shocks, and Healing Stream on the melee it
            // stands among is worth more.
            audience.selfWantsMana = (m_role == ROLE_HEALER || m_role == ROLE_RANGE_DPS) &&
                                     me->GetPowerPercent(POWER_MANA) < CB_TOTEM_SELF_MANA_SPRING_PCT;
        }
        else
        {
            if (weaponMelee || feral)
            {
                audience.melee++;
                if (!tank)
                    audience.meleeDps++;
            }
            if (weaponMelee)
                audience.weaponMelee++;

            if (pMember->GetPowerType() == POWER_MANA)
                audience.manaUsers++;
        }

        // A cleanse only matters for someone the pulse can reach. The buff choice above is the
        // party's, whether or not they are inside 20 yards on this tick.
        if (!inReach)
            return;

        if (pMember->HasAuraType(SPELL_AURA_MOD_FEAR) || pMember->HasAuraType(SPELL_AURA_MOD_CHARM))
            audience.tremorable++;

        bool poisoned = false;
        bool diseased = false;
        bool slept = false;
        for (auto const& aura : pMember->GetSpellAuraHolderMap())
        {
            SpellAuraHolder const* pHolder = aura.second;
            if (!pHolder || pHolder->IsPositive())
                continue;

            SpellEntry const* pProto = pHolder->GetSpellProto();
            poisoned |= pProto->Dispel == DISPEL_POISON;
            diseased |= pProto->Dispel == DISPEL_DISEASE;
            slept |= pProto->Mechanic == MECHANIC_SLEEP;
        }

        // ZG Hakkar: begin
        // The poison is wanted there, and a Tremor Totem skips a charmed tank as an enemy, so
        // neither is a reason to swap a totem in.
        if (FindFightingHakkar())
        {
            poisoned = false;
            if (pMember->HasAuraType(SPELL_AURA_MOD_CHARM) && !pMember->HasAuraType(SPELL_AURA_MOD_FEAR) &&
                audience.tremorable > 0)
                audience.tremorable--;
        }
        // ZG Hakkar: end

        audience.poisoned += poisoned ? 1 : 0;
        audience.diseased += diseased ? 1 : 0;
        if (slept && !pMember->HasAuraType(SPELL_AURA_MOD_FEAR) && !pMember->HasAuraType(SPELL_AURA_MOD_CHARM))
            audience.tremorable++;
    };

    auto const classify = [&]()
    {
        if (audience.mainTankInParty)
            audience.party = TOTEM_PARTY_TANK;
        else if ((nMelee + nTank) > 0 && (nMelee + nTank) >= (nHealer + nCaster))
            audience.party = TOTEM_PARTY_MELEE;
        else if (nHealer > 0 && nHealer >= nCaster)
            audience.party = TOTEM_PARTY_HEALER;
        else if (nCaster > 0 || nHealer > 0)
            audience.party = TOTEM_PARTY_CASTER;
        else
            audience.party = TOTEM_PARTY_SOLO;
    };

    Group* pGroup = me->GetGroup();
    if (!pGroup)
    {
        audience.mainTankInParty = (m_role == ROLE_TANK);
        account(me, true);
        classify();
        return audience;
    }

    Player* pMain = GetGroupMainTank();
    audience.mainTankInParty = pMain && me->IsInSameGroupWith(pMain);

    // A totem reaches the shaman's own party and nobody else, so a raid's other subgroups are no
    // part of the question however close they stand. The whole subgroup is, including the tank
    // who is further than a pulse away until this shaman walks in.
    for (GroupReference* itr = pGroup->GetFirstMember(); itr != nullptr; itr = itr->next())
    {
        Player* pMember = itr->getSource();
        if (!pMember || !pMember->IsAlive() || pMember->GetMapId() != me->GetMapId() ||
            !me->IsInSameGroupWith(pMember))
            continue;

        account(pMember, me->IsWithinDist(pMember, TOTEM_AURA_RADIUS));
    }

    classify();
    return audience;
}

// The summon spell names a creature and the creature names the aura it pulses. Comparing on that
// aura is what lets two shamans notice they are running the same totem even at different ranks,
// which does not stack and so wastes one of them.
static uint32 GetTotemAuraSpellId(SpellEntry const* pSummonSpell)
{
    if (!pSummonSpell)
        return 0;

    for (uint32 i = 0; i < MAX_SPELL_EFFECTS; ++i)
    {
        if (pSummonSpell->Effect[i] < SPELL_EFFECT_SUMMON_TOTEM_SLOT1 ||
            pSummonSpell->Effect[i] > SPELL_EFFECT_SUMMON_TOTEM_SLOT4)
            continue;

        if (CreatureInfo const* pInfo = sObjectMgr.GetCreatureTemplate(pSummonSpell->EffectMiscValue[i]))
            return pInfo->totem_spell_id;
    }

    return 0;
}

bool CombatBotBaseAI::IsTotemSpellCoveredByAnotherShaman(TotemSlot slot, SpellEntry const* pSpellEntry) const
{
    uint32 const auraSpellId = GetTotemAuraSpellId(pSpellEntry);
    if (!auraSpellId)
        return false;

    Group* pGroup = me->GetGroup();
    if (!pGroup)
        return false;

    for (GroupReference* itr = pGroup->GetFirstMember(); itr != nullptr; itr = itr->next())
    {
        Player* pMember = itr->getSource();
        if (!pMember || pMember == me || pMember->GetClass() != CLASS_SHAMAN)
            continue;

        // A totem's aura reaches its owner's party alone, so another subgroup's Windfury standing
        // beside this shaman covers nobody in this one.
        if (!me->IsInSameGroupWith(pMember))
            continue;

        // Asked of the totem rather than of its owner, who may have walked off and left it here,
        // or be standing here with it left behind.
        Totem* pTotem = pMember->GetTotem(slot);
        if (!pTotem || !me->IsWithinDist(pTotem, TOTEM_AURA_RADIUS))
            continue;

        uint32 const otherAuraSpellId = pTotem->GetSpell();
        if (otherAuraSpellId == auraSpellId)
            return true;

        if (SpellEntry const* pAuraSpell = sSpellMgr.GetSpellEntry(auraSpellId))
            if (sSpellMgr.IsRankSpellDueToSpell(pAuraSpell, otherAuraSpellId))
                return true;
    }

    return false;
}

// Is anything the group has deliberately taken out of the fight standing within reach of a totem
// dropped here?
//
// A Searing Totem picks its own target - nearest attackable unit in range, every few seconds, with
// no notion of what the group is doing - and a polymorphed mob is a perfectly valid attack target.
// So the shaman drops its totem, the totem shoots the sheep, and the sheep is a Deviate again with
// nobody expecting it. This is the same behaviour on retail and the same fix a real shaman uses:
// the totem is not dropped while a sheep is in range of it.
//
// Break-on-damage is the whole test. A snare or a disarm on a mob is not crowd control that a bolt
// ruins, and refusing to drop a damage totem near one would cost the shaman its damage for nothing.
bool CombatBotBaseAI::IsBreakableCrowdControlInRange(float radius, Unit const* pAround) const
{
    if (!pAround)
        pAround = me;

    std::list<Unit*> nearby;
    me->GetEnemyListInRadiusAround(pAround, radius, nearby);

    for (Unit const* pEnemy : nearby)
    {
        if (!pEnemy || !pEnemy->IsAlive())
            continue;

        // Only control the group is still respecting. A sheep that is the last thing alive is
        // about to be attacked deliberately, so withholding the totem for its sake would hold
        // back the shaman's damage on the one target left to use it on.
        if (IsProtectedByCrowdControl(pEnemy) || IsKeptFromAreaDamage(pEnemy))
            return true;
    }

    return false;
}

// How far from the shaman a boss the instance wants Tremor for still counts as this fight. Wide
// enough to cover a healer at forty yards from a boss its tank has dragged to a wall.
static constexpr float CB_TREMOR_BOSS_RANGE = 45.0f;

// A party stacked on the tank is eating what the tank eats. Wider than a body, short of the
// flank a large hitbox puts twenty yards away.
static constexpr float CB_TOTEM_WITH_TANK_RANGE = 8.0f;

// A short roar or a breath's near edge. Parties further out are not in it.
static constexpr float CB_TOTEM_MELEE_MECHANIC_RANGE = 10.0f;

// Full angle of a frontal cone, matching the breath arcs the tactics already use.
static constexpr float CB_TOTEM_FRONTAL_ARC = 120.0f * M_PI_F / 180.0f;

// Onyxia. Bellowing Roar starts when she crosses 40 percent; Fireball is the air phase and the
// breath is the ground. The tactic names both totems and cannot say which phase.
static constexpr uint32 CB_ONYXIA_ENTRY = 10184;
static constexpr uint32 CB_ONYXIA_HOVER = 17131;
static constexpr float CB_ONYXIA_PHASE_THREE_PCT = 40.0f;

static void ApplyOnyxiaTotemPhase(Unit const* pCreature, uint8& /*wants*/, uint8& tankOnly, bool& tremor)
{
    if (!pCreature || pCreature->GetEntry() != CB_ONYXIA_ENTRY)
        return;

    bool const airborne = pCreature->HasAura(CB_ONYXIA_HOVER) || pCreature->IsFlying();
    // The roar is the landing and everything after it. Dropping Tremor while she is still in the
    // air at 40 percent is what has it pulsing when the first one lands.
    if (pCreature->GetHealthPercent() >= CB_ONYXIA_PHASE_THREE_PCT)
        tremor = false;

    // On the ground Fire Resistance is the tank's breath. In the air Fireball walks the raid,
    // so the bit stops being tank-only and the raid mask (wanted, and not tank-only) keeps it.
    if (airborne)
        tankOnly = uint8(tankOnly & ~uint8(DT_TOTEM_FIRE_RESISTANCE));
}

CombatBotBaseAI::FightTotemWants CombatBotBaseAI::GetFightTotemWants() const
{
    FightTotemWants out;
    if (!me->IsInWorld())
        return out;

    DungeonTactics const* pTactics = GetTotemTactics(me->GetMapId());
    if (!pTactics || pTactics->creatures.empty())
        return out;

    // Asked of what is fighting nearby rather than of the shaman's own target, because a healer
    // has none and it is the one that most needs the totem down before the first fear lands. Out
    // of combat anything alive in range counts, which is what lets a totem laid before the pull
    // be the one the boss in front of the group calls for.
    bool const inCombat = me->IsInCombat();
    bool sawTankMechanic = false;
    std::list<Unit*> nearby;
    me->GetEnemyListInRadiusAround(me, CB_TREMOR_BOSS_RANGE, nearby);

    auto const partyMemberNear = [&](WorldObject const* pWhere, float range) -> bool
    {
        if (!pWhere)
            return false;

        Group* pGroup = me->GetGroup();
        if (!pGroup)
            return me->IsWithinDist(pWhere, range);

        for (GroupReference* itr = pGroup->GetFirstMember(); itr != nullptr; itr = itr->next())
        {
            Player* pMember = itr->getSource();
            if (!pMember || !pMember->IsAlive() || pMember->GetMapId() != me->GetMapId() ||
                !me->IsInSameGroupWith(pMember))
                continue;

            if (pMember->IsWithinDist(pWhere, range))
                return true;
        }
        return false;
    };

    for (Unit const* pEnemy : nearby)
    {
        Creature const* pCreature = pEnemy ? pEnemy->ToCreature() : nullptr;
        if (!pCreature || !pCreature->IsAlive() || (inCombat && !pCreature->IsInCombat()))
            continue;

        uint32 const entry = pCreature->GetEntry();
        uint8 wants = pTactics->GetWantedTotemsFor(entry);
        uint8 tankOnly = pTactics->GetTankPartyTotemsFor(entry);
        bool tremor = pTactics->WantsTremorFor(entry);
        bool const tremorTank = tremor && pTactics->TremorForTankParty(entry);
        ApplyOnyxiaTotemPhase(pCreature, wants, tankOnly, tremor);

        uint8 const raidBits = uint8(wants & ~tankOnly);
        uint8 const tankBits = uint8(tankOnly & wants);
        out.raid = uint8(out.raid | raidBits);
        out.tank = uint8(out.tank | tankBits);
        if (tremor && !tremorTank)
            out.raidTremor = true;
        if (tremor && tremorTank)
            out.tankTremor = true;

        if (!tankBits && !tremorTank)
            continue;

        sawTankMechanic = true;
        if (partyMemberNear(pCreature, CB_TOTEM_MELEE_MECHANIC_RANGE))
            out.exposed = true;

        float const cone = pTactics->GetFrontalConeRange(entry);
        if (cone <= 0.0f || out.exposed)
            continue;

        Group* pGroup = me->GetGroup();
        if (!pGroup)
        {
            if (me->GetDistance(pCreature) <= cone && pCreature->HasInArc(me, CB_TOTEM_FRONTAL_ARC))
                out.exposed = true;
            continue;
        }

        for (GroupReference* itr = pGroup->GetFirstMember(); itr != nullptr; itr = itr->next())
        {
            Player* pMember = itr->getSource();
            if (!pMember || !pMember->IsAlive() || pMember->GetMapId() != me->GetMapId() ||
                !me->IsInSameGroupWith(pMember))
                continue;

            if (pMember->GetDistance(pCreature) <= cone &&
                pCreature->HasInArc(pMember, CB_TOTEM_FRONTAL_ARC))
            {
                out.exposed = true;
                break;
            }
        }
    }

    if (sawTankMechanic && !out.exposed)
    {
        Player* pTank = GetGroupMainTank();
        if (pTank && partyMemberNear(pTank, CB_TOTEM_WITH_TANK_RANGE))
            out.exposed = true;
    }

    return out;
}

uint8 CombatBotBaseAI::MyFightTotemWants(bool& wantsTremor) const
{
    return GetFightTotemWants().For(SurveyTotemAudience().mainTankInParty, wantsTremor);
}

bool CombatBotBaseAI::IsReactiveTotem(SpellEntry const* pSpellEntry, uint8 fightWants) const
{
    if (!pSpellEntry)
        return false;

    if (pSpellEntry == m_totems.pTremor || pSpellEntry == m_totems.pPoisonCleansing ||
        pSpellEntry == m_totems.pDiseaseCleansing)
        return true;

    // A resistance totem only while a boss asks for it. The same totem chosen for the instance as
    // a whole is the ordinary choice there and is filled like any other, never swapped: swapping
    // on it would trade Mana Spring for Fire Resistance every time a priest stepped in and out of
    // reach.
    return (pSpellEntry == m_totems.pFireResistance && (fightWants & DT_TOTEM_FIRE_RESISTANCE)) ||
           (pSpellEntry == m_totems.pFrostResistance && (fightWants & DT_TOTEM_FROST_RESISTANCE)) ||
           (pSpellEntry == m_totems.pNatureResistance && (fightWants & DT_TOTEM_NATURE_RESISTANCE)) ||
           (pSpellEntry == m_totems.pGrounding && (fightWants & DT_TOTEM_GROUNDING));
}

// How far a standing totem's aura reaches, off the spell it pulses.
static float GetTotemReach(uint32 auraSpellId)
{
    float reach = 0.0f;
    if (SpellEntry const* pAura = sSpellMgr.GetSpellEntry(auraSpellId))
    {
        for (uint32 radiusIndex : pAura->EffectRadiusIndex)
            if (radiusIndex)
                reach = std::max(reach, Spells::GetSpellRadius(sSpellRadiusStore.LookupEntry(radiusIndex)));
    }

    return reach > 0.0f ? reach : TOTEM_AURA_RADIUS;
}

bool CombatBotBaseAI::ShamanKnowsTotem(Player const* pShaman, SpellEntry const* pSpell) const
{
    if (!pShaman || !pSpell)
        return false;
    if (pShaman == me || pShaman->HasSpell(pSpell->Id))
        return true;

    WorldSession const* pSession = pShaman->GetSession();
    PlayerBotEntry const* pEntry = pSession ? pSession->GetBot() : nullptr;
    CombatBotBaseAI const* pAI = pEntry ? dynamic_cast<CombatBotBaseAI const*>(pEntry->ai.get()) : nullptr;
    if (!pAI)
        return false;

    uint32 const wantAura = GetTotemAuraSpellId(pSpell);
    SpellEntry const* known[] =
    {
        pAI->m_totems.pWindfury, pAI->m_totems.pGraceOfAir, pAI->m_totems.pNatureResistance,
        pAI->m_totems.pWindwall, pAI->m_totems.pTranquilAir, pAI->m_totems.pStrengthOfEarth,
        pAI->m_totems.pStoneskin, pAI->m_totems.pStoneclaw, pAI->m_totems.pTremor,
        pAI->m_totems.pEarthbind, pAI->m_totems.pSearing, pAI->m_totems.pMagma,
        pAI->m_totems.pFireNova, pAI->m_totems.pFlametongue, pAI->m_totems.pFrostResistance,
        pAI->m_totems.pManaSpring, pAI->m_totems.pHealingStream, pAI->m_totems.pPoisonCleansing,
        pAI->m_totems.pDiseaseCleansing, pAI->m_totems.pFireResistance, pAI->m_totems.pGrounding,
    };
    for (SpellEntry const* pKnown : known)
    {
        if (!pKnown)
            continue;
        if (pKnown->Id == pSpell->Id)
            return true;
        uint32 const haveAura = GetTotemAuraSpellId(pKnown);
        if (wantAura && haveAura && (wantAura == haveAura ||
            (sSpellMgr.GetSpellEntry(wantAura) &&
             sSpellMgr.IsRankSpellDueToSpell(sSpellMgr.GetSpellEntry(wantAura), haveAura))))
            return true;
    }
    return false;
}

SpellEntry const* CombatBotBaseAI::AssignTotemChoice(TotemSlot slot, SpellEntry const* const* choices,
                                                    uint32 count) const
{
    if (!choices || !count)
        return nullptr;

    // One totem per shaman per element. The lowest guid who knows a spell lays it; the next
    // shaman lays the next spell in the same list that they actually have. A restoration shaman
    // does not "own" Windfury by standing further up the guid order than the enhancement shaman
    // who is the only one that learned it.
    Player* shamans[MAX_GROUP_SIZE];
    uint32 nShamans = 0;
    auto const considerShaman = [&](Player* pShaman)
    {
        if (!pShaman || pShaman->GetClass() != CLASS_SHAMAN || nShamans >= MAX_GROUP_SIZE)
            return;
        if (!pShaman->IsAlive() || pShaman->GetMapId() != me->GetMapId())
            return;
        if (pShaman != me && !me->IsInSameGroupWith(pShaman))
            return;
        if (pShaman->HasUnitState(UNIT_STATE_CAN_NOT_REACT_OR_LOST_CONTROL))
            return;
        if (pShaman->GetPowerType() == POWER_MANA &&
            pShaman->GetPowerPercent(POWER_MANA) < CB_TOTEM_MANA_FLOOR)
            return;
        if (pShaman != me)
        {
            WorldSession const* pSession = pShaman->GetSession();
            PlayerBotEntry const* pEntry = pSession ? pSession->GetBot() : nullptr;
            if (!pEntry || !dynamic_cast<CombatBotBaseAI const*>(pEntry->ai.get()))
                return;
        }

        uint32 at = nShamans;
        while (at > 0 && shamans[at - 1]->GetGUIDLow() > pShaman->GetGUIDLow())
        {
            shamans[at] = shamans[at - 1];
            --at;
        }
        shamans[at] = pShaman;
        ++nShamans;
    };

    if (Group* pGroup = me->GetGroup())
    {
        for (GroupReference* itr = pGroup->GetFirstMember(); itr != nullptr; itr = itr->next())
            considerShaman(itr->getSource());
    }
    else
        considerShaman(me);

    bool taken[10] = {};
    SpellEntry const* mine = nullptr;
    for (uint32 s = 0; s < nShamans; ++s)
    {
        for (uint32 i = 0; i < count && i < 10; ++i)
        {
            if (taken[i] || !ShamanKnowsTotem(shamans[s], choices[i]))
                continue;
            taken[i] = true;
            if (shamans[s] == me)
                mine = choices[i];
            break;
        }
    }

    if (mine && !IsTotemSpellCoveredByAnotherShaman(slot, mine))
        return mine;

    // The spell this shaman was assigned is already pulsing from someone else. Take the next
    // one in the list that nobody was given and that is not already down.
    for (uint32 i = 0; i < count && i < 10; ++i)
    {
        if (taken[i] || IsTotemSpellCoveredByAnotherShaman(slot, choices[i]))
            continue;
        return choices[i];
    }
    return nullptr;
}

SpellEntry const* CombatBotBaseAI::SelectTotemForSlot(TotemSlot slot, bool utilityOnly) const
{
    TotemAudience const audience = SurveyTotemAudience();

    DungeonTactics const* pTactics = GetTotemTactics(me->GetMapId());
    uint8 const mapWants = pTactics ? pTactics->wantedTotems : 0;
    FightTotemWants const fight = GetFightTotemWants();
    bool fightWantsTremor = false;
    uint8 const fightWants = fight.For(audience.mainTankInParty, fightWantsTremor);
    bool const wantTremor = audience.tremorable || fightWantsTremor ||
                            (pTactics && pTactics->wantsTremorTotem);

    bool const tankParty = audience.party == TOTEM_PARTY_TANK;
    bool const healerParty = audience.party == TOTEM_PARTY_HEALER;
    bool const casterParty = audience.party == TOTEM_PARTY_CASTER || healerParty;
    // Searing in the tank group of a raid shoots whatever is nearest, which is how a totem pulls
    // the pack the tank does not have yet. A five-man has one party, and that party is the tank's,
    // so the same rule there would take the shaman's damage totem away for the whole dungeon.
    bool const suppressDamageFire = tankParty && me->GetGroup() && me->GetGroup()->isRaidGroup();

    SpellEntry const* choices[10] = {};
    uint32 choiceCount = 0;
    auto const consider = [&](SpellEntry const* pSpellEntry)
    {
        if (!pSpellEntry || choiceCount >= 10)
            return;

        for (uint32 i = 0; i < choiceCount; ++i)
            if (choices[i] == pSpellEntry)
                return;

        choices[choiceCount++] = pSpellEntry;
    };

    // Anything missing from these lists is a totem that only earns its slot as a deliberate call
    // for a particular fight. Leaving them out is the point: Fire Resistance and Disease Cleansing
    // sat in the water pool next to Mana Spring and were exactly as likely to be picked.
    //
    // A resistance a boss names goes first in its slot, ahead of everything but the cleansing
    // totems. One the instance names goes after the totem with someone to benefit from it and
    // ahead of the fallbacks.
    switch (slot)
    {
        case TOTEM_SLOT_AIR:
            if (fightWants & DT_TOTEM_NATURE_RESISTANCE)
                consider(m_totems.pNatureResistance);
            if (fightWants & DT_TOTEM_GROUNDING)
                consider(m_totems.pGrounding);
            // Windfury replaces the weapon imbue of whoever it lands on, the shaman's own
            // included, so only somebody else swinging a weapon is a reason for it. A caster
            // party's air slot is threat reduction, not an extra swing for a warrior who is not
            // in it.
            if (audience.weaponMelee && !casterParty)
                consider(m_totems.pWindfury);
            if (mapWants & DT_TOTEM_NATURE_RESISTANCE)
                consider(m_totems.pNatureResistance);
            if (mapWants & DT_TOTEM_GROUNDING)
                consider(m_totems.pGrounding);
            // A cat or a bear gets agility out of Grace of Air and nothing out of Windfury.
            if (audience.melee && !casterParty)
                consider(m_totems.pGraceOfAir);
            // A party of casters gets nothing from Windfury or Agility, and twenty percent less
            // threat is what lets them stay at full output behind the tank. Only if this shaman
            // has learned it: Tranquil Air is a restoration talent.
            if (audience.manaUsers || casterParty)
                consider(m_totems.pTranquilAir);
            // Nobody else in reach to serve, so the shaman's own swing, or its own threat.
            if (audience.selfMelee)
                consider(m_totems.pGraceOfAir);
            else
                consider(m_totems.pTranquilAir);
            consider(m_totems.pGraceOfAir);
            consider(m_totems.pWindfury);
            consider(m_totems.pTranquilAir);
            consider(m_totems.pNatureResistance);
            consider(m_totems.pWindwall);
            break;
        case TOTEM_SLOT_EARTH:
            // Tremor sits last for good reason in most of the game: it does nothing whatever in a
            // dungeon that never sleeps, fears or charms anybody, and the two totems ahead of it
            // always do something. Where the instance is built around crowd control aimed at the
            // group, that ordering is exactly backwards, and a slept healer is not a smaller
            // problem than a few points of missing armour.
            // Or for this fight alone, which GetFightTotemWants reads off the bosses nearby.
            // A room-wide fear (Onyxia's roar, Magmadar's Panic) is every party's. A ten yard
            // roar is the tank party's, and any party standing in it.
            if (wantTremor)
                consider(m_totems.pTremor);

            // A tank taking the hits with at most one other melee beside it gets more from the
            // armour than the one or two extra swings Strength of Earth would add to. Tremor,
            // when the fight wants it, already took this slot: it is the same element.
            if ((tankParty || audience.tanksHit) && audience.meleeDps <= 1)
                consider(m_totems.pStoneskin);
            if (audience.melee || audience.selfMelee || tankParty)
                consider(m_totems.pStrengthOfEarth);
            consider(m_totems.pStoneskin);
            consider(m_totems.pStrengthOfEarth);
            consider(m_totems.pTremor);
            // Fifteen seconds of taunt, which is nothing to lay before a pull.
            if (!utilityOnly)
                consider(m_totems.pStoneclaw);
            break;
        case TOTEM_SLOT_FIRE:
            if (fightWants & DT_TOTEM_FROST_RESISTANCE)
                consider(m_totems.pFrostResistance);

            // Searing and Magma are the shaman's own damage, so they only earn the slot when
            // there is something to shoot at - and when there is nothing in range they would shoot
            // that the group wanted left alone. Flametongue below is a weapon imbue and harms
            // nothing, so it still takes the slot and the shaman is not left without a fire totem.
            // Never before the pull: a damage totem laid then wakes the pack on its own terms.
            // And never in a raid's tank group: Searing picks its own target, and Fire Resistance
            // is a water totem, so the fire slot is not what keeps the tank alive. Flametongue
            // below is a weapon buff and does not pull.
            if (!suppressDamageFire && !utilityOnly && me->GetVictim() &&
                !IsBreakableCrowdControlInRange(SEARING_TOTEM_RANGE))
            {
                // Never a healer's. A pack big enough to make the totem worth it is a pack the
                // tank does not have yet, and Mogrim's Fire Nova into the Rage Talon Captain's six
                // put them on him a second after they arrived.
                if (m_role != ROLE_HEALER)
                {
                    // Fire Nova goes off once and leaves the slot empty, which is what puts Magma
                    // down after it. Asked for readiness here because a choice the cast then
                    // refuses on cooldown leaves the slot empty rather than falling through.
                    if (CountEngagedEnemiesNear(me, FIRE_NOVA_TOTEM_RADIUS) >= 3u)
                    {
                        if (m_totems.pFireNova && me->IsSpellReady(m_totems.pFireNova))
                            consider(m_totems.pFireNova);
                        if (CountEngagedEnemiesNear(me, MAGMA_TOTEM_RADIUS) >= 3u)
                            consider(m_totems.pMagma);
                    }
                    consider(m_totems.pSearing);
                    consider(m_totems.pMagma);
                }
            }
            if (mapWants & DT_TOTEM_FROST_RESISTANCE)
                consider(m_totems.pFrostResistance);
            // A weapon imbue for the party's melee and nothing to anybody else -- the shaman
            // included, whose own imbue it would replace.
            if (audience.melee)
                consider(m_totems.pFlametongue);
            break;
        case TOTEM_SLOT_WATER:
            // Two or more members carrying the same poison or disease is a pulse every five
            // seconds doing a dispeller's work for free.
            if (audience.poisoned >= 2)
                consider(m_totems.pPoisonCleansing);
            if (audience.diseased >= 2)
                consider(m_totems.pDiseaseCleansing);
            if (fightWants & DT_TOTEM_FIRE_RESISTANCE)
                consider(m_totems.pFireResistance);
            // A healer party drinks from Healing Stream less than it needs the mana, but the
            // totem the party is for is the one on the healers. Mana Spring still follows, so a
            // second shaman in the same party lays that instead of a second stream.
            // Not in a raid: a raid fight outlasts the healers' mana, and there the mana is worth
            // more than the trickle of healing.
            if (healerParty && !(me->GetGroup() && me->GetGroup()->isRaidGroup()))
                consider(m_totems.pHealingStream);
            if (audience.manaUsers || audience.selfWantsMana)
                consider(m_totems.pManaSpring);
            if (mapWants & DT_TOTEM_FIRE_RESISTANCE)
                consider(m_totems.pFireResistance);
            consider(m_totems.pHealingStream);
            consider(m_totems.pManaSpring);
            break;
    }

    return AssignTotemChoice(slot, choices, choiceCount);
}

uint32 CombatBotBaseAI::CountEngagedEnemiesNear(Unit const* pCenter, float radius) const
{
    std::list<Unit*> nearby;
    me->GetEnemyListInRadiusAround(pCenter, radius, nearby);

    uint32 count = 0;
    for (Unit const* pEnemy : nearby)
    {
        if (!pEnemy || !pEnemy->IsAlive() || !me->IsValidAttackTarget(pEnemy))
            continue;

        // One enemy in reach that is not fighting yet, or one the group is keeping out of the
        // fight, makes the place unsafe to hit everything in it, whatever else is packed there.
        if (!pEnemy->IsInCombat() || IsProtectedByCrowdControl(pEnemy))
            return 0;

        ++count;
    }

    return count;
}

float CombatBotBaseAI::GetPartyManaPercent(uint32* pCount) const
{
    float total = 0.0f;
    uint32 count = 0;
    auto const account = [&](Player const* pMember)
    {
        if (pMember->GetPowerType() != POWER_MANA || !pMember->GetMaxPower(POWER_MANA))
            return;

        total += pMember->GetPowerPercent(POWER_MANA);
        ++count;
    };

    if (Group* pGroup = me->GetGroup())
    {
        for (GroupReference* itr = pGroup->GetFirstMember(); itr != nullptr; itr = itr->next())
        {
            Player* pMember = itr->getSource();
            if (pMember && pMember->IsAlive() && me->IsInSameGroupWith(pMember) &&
                me->IsWithinDist(pMember, TOTEM_AURA_RADIUS))
                account(pMember);
        }
    }
    else
        account(me);

    if (pCount)
        *pCount = count;

    return count ? total / float(count) : 100.0f;
}

// SummonShamanTotems only fills empty slots, which is right for the ordinary choice and wrong for
// a totem the moment calls for: a healer feared with Stoneskin standing, a pack arriving on a
// Searing Totem with forty seconds left, a boss that wants Fire Resistance arriving on Mana
// Spring. RestoreAfterReactiveTotem takes the swap back once the reason has been gone a while.
bool CombatBotBaseAI::SwapInReactiveTotem()
{
    bool fightWantsTremor = false;
    uint8 const fightWants = MyFightTotemWants(fightWantsTremor);
    uint32 const manaTideAura = GetTotemAuraSpellId(m_spells.shaman.pManaTideTotem);

    static TotemSlot const reactiveSlots[] = { TOTEM_SLOT_EARTH, TOTEM_SLOT_WATER, TOTEM_SLOT_FIRE, TOTEM_SLOT_AIR };
    for (TotemSlot slot : reactiveSlots)
    {
        Totem* pTotem = me->GetTotem(slot);
        if (!pTotem)
            continue;

        SpellEntry const* pWanted = SelectTotemForSlot(slot);
        if (!pWanted)
            continue;

        bool const damage = pWanted == m_totems.pFireNova || pWanted == m_totems.pMagma;
        if (!damage && !IsReactiveTotem(pWanted, fightWants))
            continue;

        uint32 const wantedAura = GetTotemAuraSpellId(pWanted);
        uint32 const currentAura = pTotem->GetSpell();
        if (!wantedAura || currentAura == wantedAura)
            continue;

        if (slot == TOTEM_SLOT_FIRE &&
            (currentAura == GetTotemAuraSpellId(m_totems.pMagma) ||
             currentAura == GetTotemAuraSpellId(m_totems.pFireNova)))
            continue;

        // Twelve seconds of the whole party's mana, and not traded for anything.
        if (manaTideAura && currentAura == manaTideAura)
            continue;

        // A second Tremor beside another shaman's is a global cooldown and a totem for nothing.
        if (IsTotemSpellCoveredByAnotherShaman(slot, pWanted))
            continue;

        if (!CanTryToCastSpell(me, pWanted))
            continue;

        std::string const previous = pTotem->GetName();
        pTotem->UnSummon();
        if (DoCastSpell(me, pWanted) == SPELL_CAST_OK)
        {
            uint32 const now = WorldTimer::getMSTime();
            m_totemDroppedAt[slot] = now;
            m_totemReasonSeenAt[slot] = now;
            m_totemSwappedIn[slot] = !damage;

            if (IsCombatLogged())
            {
                sLog.Out(LOG_BASIC, LOG_LVL_MINIMAL,
                         "[BotCombat] totem bot='%s' swapped slot=%u '%s' for '%s' fightwants=%u",
                         me->GetName(), uint32(slot), previous.c_str(),
                         pWanted->SpellName[0].c_str(), uint32(fightWants));
            }
            return true;
        }
    }

    return false;
}

bool CombatBotBaseAI::RestoreAfterReactiveTotem(bool utilityOnly)
{
    uint32 const now = WorldTimer::getMSTime();
    uint32 const manaTideAura = GetTotemAuraSpellId(m_spells.shaman.pManaTideTotem);
    bool fightWantsTremor = false;
    uint8 const fightWants = MyFightTotemWants(fightWantsTremor);

    static TotemSlot const slots[] = { TOTEM_SLOT_EARTH, TOTEM_SLOT_WATER, TOTEM_SLOT_FIRE, TOTEM_SLOT_AIR };
    for (TotemSlot slot : slots)
    {
        if (!m_totemSwappedIn[slot])
            continue;

        // Expired or broken, so the empty slot is filled with the ordinary choice anyway.
        Totem* pTotem = me->GetTotem(slot);
        if (!pTotem)
        {
            m_totemSwappedIn[slot] = false;
            continue;
        }

        uint32 const currentAura = pTotem->GetSpell();
        if (manaTideAura && currentAura == manaTideAura)
        {
            m_totemSwappedIn[slot] = false;
            continue;
        }

        // Still called for -- somebody feared, a boss in reach naming the resistance -- or the
        // ordinary choice now is what stands anyway.
        SpellEntry const* pWanted = SelectTotemForSlot(slot, utilityOnly);
        if (!pWanted || IsReactiveTotem(pWanted, fightWants) || GetTotemAuraSpellId(pWanted) == currentAura)
        {
            m_totemReasonSeenAt[slot] = now;
            continue;
        }

        uint32 delay = CB_TOTEM_RESTORE_RESISTANCE_MS;
        if (currentAura == GetTotemAuraSpellId(m_totems.pTremor))
            delay = CB_TOTEM_RESTORE_TREMOR_MS;
        else if (currentAura == GetTotemAuraSpellId(m_totems.pPoisonCleansing) ||
                 currentAura == GetTotemAuraSpellId(m_totems.pDiseaseCleansing))
            delay = CB_TOTEM_RESTORE_CLEANSE_MS;

        if (WorldTimer::getMSTimeDiff(m_totemReasonSeenAt[slot], now) < delay)
            continue;

        if (!CanTryToCastSpell(me, pWanted))
            continue;

        std::string const previous = pTotem->GetName();
        pTotem->UnSummon();
        m_totemSwappedIn[slot] = false;
        m_totemDroppedAt[slot] = now;

        SpellCastResult const result = DoCastSpell(me, pWanted);
        if (IsCombatLogged())
        {
            sLog.Out(LOG_BASIC, LOG_LVL_MINIMAL,
                     "[BotCombat] totem bot='%s' restored slot=%u '%s' after '%s' clear=%ums result=%u",
                     me->GetName(), uint32(slot), pWanted->SpellName[0].c_str(), previous.c_str(),
                     WorldTimer::getMSTimeDiff(m_totemReasonSeenAt[slot], now), uint32(result));
        }

        if (result == SPELL_CAST_OK)
            return true;
    }

    return false;
}

// The totems stay where they were planted and the group does not. A fight that drifts -- a tank
// backing a boss out of a fire, a pack kited round a pillar -- leaves Strength of Earth working on
// nobody for the rest of its two minutes, because a slot with a totem in it is a slot the fill
// below never looks at. So a totem that neither the shaman nor most of its party is still inside
// is taken up, and the slot is filled again where they now stand.
bool CombatBotBaseAI::PickUpStrandedTotems()
{
    // Laid where the shaman stops rather than along the way, which is also most of what keeps a
    // chase from leaving a trail of totems behind it.
    if (me->IsMoving())
        return false;

    uint32 const now = WorldTimer::getMSTime();
    uint32 const manaTideAura = GetTotemAuraSpellId(m_spells.shaman.pManaTideTotem);
    uint32 const fireNovaAura = GetTotemAuraSpellId(m_totems.pFireNova);
    uint32 const magmaAura = GetTotemAuraSpellId(m_totems.pMagma);
    Group* pGroup = me->GetGroup();

    bool pickedUp = false;
    static TotemSlot const slots[] = { TOTEM_SLOT_AIR, TOTEM_SLOT_EARTH, TOTEM_SLOT_FIRE, TOTEM_SLOT_WATER };
    for (TotemSlot slot : slots)
    {
        Totem* pTotem = me->GetTotem(slot);
        if (!pTotem)
            continue;

        if (m_totemDroppedAt[slot] &&
            WorldTimer::getMSTimeDiff(m_totemDroppedAt[slot], now) < CB_TOTEM_PICKUP_COOLDOWN_MS)
            continue;

        // Both have done their work within seconds of going down.
        uint32 const auraId = pTotem->GetSpell();
        if ((manaTideAura && auraId == manaTideAura) || (fireNovaAura && auraId == fireNovaAura))
            continue;

        uint32 stranded = 0;
        uint32 present = 0;
        float reach = 0.0f;
        if (pTotem->GetTotemType() == TOTEM_ACTIVE || (magmaAura && auraId == magmaAura))
        {
            // A damage totem's reach is about what it is shooting, not who stands beside it.
            Unit const* pVictim = me->GetVictim();
            reach = (magmaAura && auraId == magmaAura) ? MAGMA_TOTEM_RADIUS : SEARING_TOTEM_RANGE;
            if (!pVictim || pTotem->IsWithinDist(pVictim, reach))
                continue;
        }
        else
        {
            reach = GetTotemReach(auraId);
            if (me->IsWithinDist(pTotem, reach))
                continue;

            // The shaman has left it. Whether the rest have too is the question, because a healer
            // stepping back for sight is not the group moving.
            auto const count = [&](Player const* pMember)
            {
                ++present;
                if (!pMember->IsWithinDist(pTotem, reach))
                    ++stranded;
            };

            if (pGroup)
            {
                for (GroupReference* itr = pGroup->GetFirstMember(); itr != nullptr; itr = itr->next())
                {
                    Player* pMember = itr->getSource();
                    if (pMember && pMember->IsAlive() && me->IsInSameGroupWith(pMember) &&
                        me->IsWithinDist(pMember, CB_TOTEM_PARTY_SCAN_RANGE))
                        count(pMember);
                }
            }
            else
                count(me);

            if (stranded * 2 <= present)
                continue;
        }

        if (IsCombatLogged())
        {
            sLog.Out(LOG_BASIC, LOG_LVL_MINIMAL,
                     "[BotCombat] totem bot='%s' picked up slot=%u '%s' at %.1fy reach=%.0f "
                     "stranded=%u/%u combat=%u",
                     me->GetName(), uint32(slot), pTotem->GetName(), me->GetDistance(pTotem), reach,
                     stranded, present, me->IsInCombat() ? 1 : 0);
        }

        pTotem->UnSummon();
        m_totemSwappedIn[slot] = false;
        m_totemDroppedAt[slot] = now;
        pickedUp = true;
    }

    return pickedUp;
}

bool CombatBotBaseAI::RecallTotemsNearMinionKillHealer()
{
    // The totems already down are taken back: recalled by their shaman they are not his kills.
    // Lord Kazzak's first Volley kills every totem within a hundred yards and is 70,000 healing for
    // each. Run every tick from the update loop as well as from SummonShamanTotems, because a
    // restoration shaman busy healing may not reach the totem step before the first Volley.
    if (me->GetClass() != CLASS_SHAMAN)
        return false;
    Creature* pHealer = FindMinionKillHealerNear();
    if (!pHealer)
        return false;

    bool anyDown = false;
    for (uint8 slot = 0; slot < MAX_TOTEM_SLOT; ++slot)
        if (!me->GetTotemGuid(TotemSlot(slot)).IsEmpty())
            anyDown = true;
    if (anyDown)
    {
        me->UnsummonAllTotems();
        NoteTactic("nototems", pHealer);
    }
    return true;
}

bool CombatBotBaseAI::SummonShamanTotems(bool utilityOnly)
{
    // Nothing at all next to a creature that every dead totem heals.
    if (RecallTotemsNearMinionKillHealer())
        return false;

    // Nothing optional with the bar this low.
    //
    // A totem is a trickle of value to whoever is standing near it; a heal is somebody staying
    // alive. Logged getting that backwards: a shaman healer at seven percent mana spent its last
    // hundred and seventy five on Windfury Totem, then reported healgate=power on every tick after
    // it while the tank died at three percent health. One Lesser Healing Wave was affordable, and
    // it was the only thing on the list that mattered.
    if (me->GetPowerType() == POWER_MANA &&
        me->GetPowerPercent(POWER_MANA) < CB_TOTEM_MANA_FLOOR)
        return false;

    // A totem already down is the case the gate in SelectTotemForSlot cannot reach: the sheep
    // usually arrives after the totem, not before, and a totem that is already standing there is a
    // slot this function skips. So it is pulled up instead. Checked around the totem rather than
    // around the shaman, because the shaman has walked off and the totem has not.
    if (Totem* pFireTotem = me->GetTotem(TOTEM_SLOT_FIRE))
    {
        if (pFireTotem->GetTotemType() == TOTEM_ACTIVE &&
            IsBreakableCrowdControlInRange(SEARING_TOTEM_RANGE, pFireTotem))
        {
            if (IsCombatLogged())
            {
                sLog.Out(LOG_BASIC, LOG_LVL_MINIMAL,
                         "[BotCombat] totem bot='%s' pulled up '%s': something the group has "
                         "crowd controlled walked into its range", me->GetName(),
                         pFireTotem->GetName());
            }

            pFireTotem->UnSummon();
        }
    }

    // No return: the slots it empties are filled below, here, on this tick.
    PickUpStrandedTotems();

    if (!utilityOnly && me->IsInCombat() && SwapInReactiveTotem())
        return true;

    if (RestoreAfterReactiveTotem(utilityOnly))
        return true;

    // Asked per school at the moment a totem is dropped rather than reused from a choice made when
    // the bot learned its spells, because by now there is a group standing around it.
    static TotemSlot const totemSlots[] = { TOTEM_SLOT_AIR, TOTEM_SLOT_EARTH, TOTEM_SLOT_FIRE, TOTEM_SLOT_WATER };
    for (TotemSlot slot : totemSlots)
    {
        if (me->GetTotem(slot))
            continue;

        SpellEntry const* pTotemSpell = SelectTotemForSlot(slot, utilityOnly);
        if (!pTotemSpell || !CanTryToCastSpell(me, pTotemSpell))
            continue;

        if (DoCastSpell(me, pTotemSpell) == SPELL_CAST_OK)
        {
            uint32 const now = WorldTimer::getMSTime();
            m_totemDroppedAt[slot] = now;
            // A resist or Tremor laid into an empty slot is still a swap back to Stoneskin or
            // Mana Spring once the phase that asked for it is over. Marking only the reactive
            // replacement left a Fire Resistance dropped at the pull standing through the rest
            // of a fight that had stopped being fire.
            bool fightTremor = false;
            uint8 const fightWants = MyFightTotemWants(fightTremor);
            m_totemSwappedIn[slot] = IsReactiveTotem(pTotemSpell, fightWants);
            if (m_totemSwappedIn[slot])
                m_totemReasonSeenAt[slot] = now;

            if (utilityOnly && IsCombatLogged())
            {
                sLog.Out(LOG_BASIC, LOG_LVL_MINIMAL,
                         "[BotCombat] totem bot='%s' prepull slot=%u '%s' mana=%.0f",
                         me->GetName(), uint32(slot), pTotemSpell->SpellName[0].c_str(),
                         me->GetPowerPercent(POWER_MANA));
            }
            return true;
        }
    }

    return false;
}

SpellCastResult CombatBotBaseAI::CastWeaponBuff(SpellEntry const* pSpellEntry, EquipmentSlots slot)
{
    Item* pWeapon = me->GetItemByPos(INVENTORY_SLOT_BAG_0, slot);
    if (!pWeapon)
        return SPELL_FAILED_ITEM_NOT_FOUND;
    if (pWeapon->GetEnchantmentId(TEMP_ENCHANTMENT_SLOT))
        return SPELL_FAILED_ITEM_ALREADY_ENCHANTED;

    SpellCastTargets targets;
    targets.setItemTarget(pWeapon);

    // An enchant the character never learned is a poison, and a poison is applied by using the
    // vial rather than by casting anything. Casting it by name, which is what this did, asked for
    // a spell the rogue does not have and consumed nothing, because with no vial in the story
    // there is nothing for an application to cost. Going through the item spends one per
    // application, which is the entire point of poisons.
    if (!me->HasSpell(pSpellEntry->Id))
    {
        Item* pSource = FindCarriedItemApplyingSpell(me, pSpellEntry);
        if (!pSource)
            return SPELL_FAILED_ITEM_NOT_FOUND;

        me->CastItemUseSpell(pSource, targets);
        return SPELL_CAST_OK;
    }

    // Cast for real rather than triggered. Triggered skips the mana cost, the global cooldown,
    // range and line of sight, silence and school lockouts, and reagent consumption, so a shaman
    // imbued its weapon for nothing and instantly. Enhancement throughput measured against that
    // is measured against a shaman with a mana cost fewer than it has.
    Spell* spell = new Spell(me, pSpellEntry, false, ObjectGuid(), nullptr, nullptr, nullptr);
    return spell->prepare(std::move(targets), nullptr);
}

// Drink a potion, mid fight, because the bar that matters is about to run out.
//
// Everything else a bot carries is drunk before the pull and refused in combat, which is right for
// a scroll and wrong for the one consumable whose whole purpose is to be spent when a fight goes
// badly. A level forty two priest holds roughly thirty six hundred mana; against Antu'sul it
// healed cleanly, wasted nothing measurable, and was still empty at sixty seconds with the boss at
// twenty five percent. The bar is simply smaller than the encounter, and a Superior Mana Potion at
// nine hundred to fifteen hundred is a quarter to a third of it back.
//
// Health and mana potions share cooldown category four at two minutes, so this is one potion per
// fight and the choice between them is real. Dying outranks running dry, with one exception: a
// healer at low health and any mana at all can heal itself, and would rather have the mana.
bool CombatBotBaseAI::TryUseRestorePotion(float healthThreshold, float manaThreshold)
{
    if (!me->IsInCombat() || me->IsNonMeleeSpellCasted() || IsInDuel())
        return false;

    uint32 const level = me->GetLevel();

    auto drink = [&](uint32 itemId) -> bool
    {
        if (!itemId)
            return false;

        Item* pItem = FindCarriedItemById(me, itemId);
        if (!pItem)
            return false;

        ItemPrototype const* pProto = pItem->GetProto();
        if (!pProto)
            return false;

        for (auto const& itr : pProto->Spells)
        {
            if (!itr.SpellId || itr.SpellTrigger != ITEM_SPELLTRIGGER_ON_USE)
                continue;

            SpellEntry const* pSpellEntry = sSpellMgr.GetSpellEntry(itr.SpellId);

            // IsSpellReady with the prototype is what reads the shared two minute category, so a
            // bot that has already had one this fight declines here rather than failing the cast.
            if (!pSpellEntry || !me->IsSpellReady(pSpellEntry, pProto))
                continue;

            if (me->CastSpell(me, pSpellEntry, false, pItem) != SPELL_CAST_OK)
                continue;

            if (sWorld.getConfig(CONFIG_BOOL_PARTY_BOT_COMBAT_LOG))
            {
                sLog.Out(LOG_BASIC, LOG_LVL_MINIMAL,
                         "[BotCombat] potion bot='%s' role=%s drank '%s' at %.0f%% health, "
                         "%.0f%% mana", me->GetName(), GetRoleName(m_role), pProto->Name1,
                         me->GetHealthPercent(),
                         me->GetPowerType() == POWER_MANA ? me->GetPowerPercent(POWER_MANA) : 0.0f);
            }

            return true;
        }

        return false;
    };

    bool const usesMana = me->GetPowerType() == POWER_MANA;
    float const manaPercent = usesMana ? me->GetPowerPercent(POWER_MANA) : 100.0f;

    // A healer with mana left can answer its own health bar and would rather keep the cooldown for
    // the thing it cannot cast its way out of.
    bool const healerWouldRatherHaveMana =
        m_role == ROLE_HEALER && manaPercent > CB_POTION_HEALER_MANA_FLOOR;

    if (me->GetHealthPercent() < healthThreshold && !healerWouldRatherHaveMana)
        if (drink(GetBotHealthPotion(level)))
            return true;

    if (usesMana && manaPercent < manaThreshold)
        if (drink(GetBotManaPotion(level)))
            return true;

    return false;
}

// Drink Greater Fire Protection. The caller decides which phase is worth the shared cooldown.
bool CombatBotBaseAI::TryUseFireProtectionPotion()
{
    if (!me->IsInCombat() || me->IsNonMeleeSpellCasted() || IsInDuel())
        return false;

    uint32 const itemId = GetBotFireProtectionPotion(me->GetLevel());
    if (!itemId || me->HasAura(BOT_SPELL_GREATER_FIRE_PROTECTION))
        return false;

    if (!me->HasItemCount(itemId, 1))
        AddItemToInventory(itemId, CB_POTION_STACK_SIZE);

    Item* pItem = FindCarriedItemById(me, itemId);
    ItemPrototype const* pProto = pItem ? pItem->GetProto() : nullptr;
    if (!pItem || !pProto)
        return false;

    for (auto const& itr : pProto->Spells)
    {
        if (!itr.SpellId || itr.SpellTrigger != ITEM_SPELLTRIGGER_ON_USE)
            continue;

        SpellEntry const* pSpellEntry = sSpellMgr.GetSpellEntry(itr.SpellId);
        if (!pSpellEntry || !me->IsSpellReady(pSpellEntry, pProto))
            continue;

        if (me->CastSpell(me, pSpellEntry, false, pItem) != SPELL_CAST_OK)
            continue;

        if (sWorld.getConfig(CONFIG_BOOL_PARTY_BOT_COMBAT_LOG))
        {
            sLog.Out(LOG_BASIC, LOG_LVL_MINIMAL,
                     "[BotCombat] potion bot='%s' role=%s drank '%s' at %.0f%% health",
                     me->GetName(), GetRoleName(m_role), pProto->Name1, me->GetHealthPercent());
        }

        return true;
    }

    return false;
}

// Every healthstone a warlock can make, best first. Improved Healthstone swaps the created item for
// a stronger one of the same name, so each size has three entries.
static uint32 const s_healthstoneItems[] =
{
    19013, 19012, 9421,     // Major
    19011, 19010, 5510,     // Greater
    19009, 19008, 5509,     // Healthstone
    19007, 19006, 5511,     // Lesser
    19005, 19004, 5512,     // Minor
};

static uint32 const s_manaGemItems[] = { 8008, 8007, 5513, 5514 }; // Ruby, Citrine, Jade, Agate
static uint32 const s_manaRuneItems[] = { 12662, 20520 };          // Demonic Rune, Dark Rune

static constexpr float CB_HEALTHSTONE_HEALTH_PERCENT = 40.0f;
// A rune costs up to a thousand health. That is a small slice of a geared bar and most of a poor
// one: a 1,900 health warlock went from full to forty four percent on one, so the worst case is
// measured against the bar as well.
static constexpr float CB_RUNE_HEALTH_FLOOR = 60.0f;
static constexpr float CB_RUNE_HEALTH_LEFT_PERCENT = 50.0f;

Item* CombatBotBaseAI::FindCarriedHealthstone() const
{
    for (uint32 itemId : s_healthstoneItems)
        if (Item* pItem = FindCarriedItemById(me, itemId))
            return pItem;

    return nullptr;
}

bool CombatBotBaseAI::UseCarriedItemOn(uint32 itemId, Unit* pTarget)
{
    Item* pItem = pTarget ? FindCarriedItemById(me, itemId) : nullptr;
    if (!pItem)
        return false;

    ItemPrototype const* pProto = pItem->GetProto();
    if (!pProto)
        return false;

    for (auto const& itr : pProto->Spells)
    {
        if (!itr.SpellId || itr.SpellTrigger != ITEM_SPELLTRIGGER_ON_USE)
            continue;

        SpellEntry const* pSpellEntry = sSpellMgr.GetSpellEntry(itr.SpellId);
        if (!pSpellEntry || !me->IsSpellReady(pSpellEntry, pProto))
            continue;

        return me->CastSpell(pTarget, pSpellEntry, false, pItem) == SPELL_CAST_OK;
    }

    return false;
}

// The most an item's first effect can restore, which is what the deficit has to be at least as
// large as for none of it to be wasted.
static uint32 GetItemRestoreMax(ItemPrototype const* pProto)
{
    for (auto const& itr : pProto->Spells)
    {
        if (!itr.SpellId || itr.SpellTrigger != ITEM_SPELLTRIGGER_ON_USE)
            continue;

        if (SpellEntry const* pSpellEntry = sSpellMgr.GetSpellEntry(itr.SpellId))
            return uint32(std::max(0, pSpellEntry->EffectBasePoints[0] + pSpellEntry->EffectDieSides[0] + 1));
    }

    return 0;
}

// The most an item's use costs its user in health, from any school damage effect it carries.
static uint32 GetItemSelfDamageMax(ItemPrototype const* pProto)
{
    uint32 worst = 0;
    for (auto const& itr : pProto->Spells)
    {
        if (!itr.SpellId || itr.SpellTrigger != ITEM_SPELLTRIGGER_ON_USE)
            continue;

        SpellEntry const* pSpellEntry = sSpellMgr.GetSpellEntry(itr.SpellId);
        if (!pSpellEntry)
            continue;

        for (uint32 i = 0; i < MAX_EFFECT_INDEX; ++i)
            if (pSpellEntry->Effect[i] == SPELL_EFFECT_SCHOOL_DAMAGE)
                worst = std::max(worst, uint32(std::max(0, pSpellEntry->EffectBasePoints[i] +
                                                           std::max(1, pSpellEntry->EffectDieSides[i]))));
    }

    return worst;
}

bool CombatBotBaseAI::TryUseRecoveryStone()
{
    if (!me->IsInCombat() || me->IsNonMeleeSpellCasted() || IsInDuel())
        return false;

    auto use = [&](Item* pItem, char const* why) -> bool
    {
        if (!pItem || !UseCarriedItemOn(pItem->GetEntry(), me))
            return false;

        if (sWorld.getConfig(CONFIG_BOOL_PARTY_BOT_COMBAT_LOG))
        {
            sLog.Out(LOG_BASIC, LOG_LVL_MINIMAL,
                     "[BotCombat] stone bot='%s' role=%s used '%s' for %s at %.0f%% health, %.0f%% mana",
                     me->GetName(), GetRoleName(m_role), pItem->GetProto()->Name1, why,
                     me->GetHealthPercent(),
                     me->GetPowerType() == POWER_MANA ? me->GetPowerPercent(POWER_MANA) : 0.0f);
        }
        return true;
    };

    if (me->GetHealthPercent() < CB_HEALTHSTONE_HEALTH_PERCENT && use(FindCarriedHealthstone(), "health"))
        return true;

    if (me->GetPowerType() != POWER_MANA)
        return false;

    uint32 const deficit = me->GetMaxPower(POWER_MANA) - me->GetPower(POWER_MANA);

    // Only the best gem carried. The cooldown is shared, so a smaller gem used early is the larger
    // one given up.
    for (uint32 itemId : s_manaGemItems)
    {
        if (Item* pGem = FindCarriedItemById(me, itemId))
        {
            if (deficit >= GetItemRestoreMax(pGem->GetProto()))
                return use(pGem, "mana");
            break;
        }
    }

    if (me->GetHealthPercent() < CB_RUNE_HEALTH_FLOOR)
        return false;

    for (uint32 itemId : s_manaRuneItems)
    {
        Item* pRune = FindCarriedItemById(me, itemId);
        if (!pRune || deficit < GetItemRestoreMax(pRune->GetProto()))
            continue;

        uint32 const cost = GetItemSelfDamageMax(pRune->GetProto());
        uint32 const left = me->GetHealth() > cost ? me->GetHealth() - cost : 0;
        if (left * 100.0f < me->GetMaxHealth() * CB_RUNE_HEALTH_LEFT_PERCENT)
            continue;

        return use(pRune, "mana");
    }

    return false;
}

bool CombatBotBaseAI::UseTrinketEffects(bool onlyToBreakCC)
{
    if (Item* pItem = me->GetItemByPos(INVENTORY_SLOT_BAG_0, EQUIPMENT_SLOT_TRINKET1))
        if (UseItemEffect(pItem, onlyToBreakCC))
            return true;
    if (Item* pItem = me->GetItemByPos(INVENTORY_SLOT_BAG_0, EQUIPMENT_SLOT_TRINKET2))
        if (UseItemEffect(pItem, onlyToBreakCC))
            return true;

    return false;
}

bool CombatBotBaseAI::UseItemEffect(Item* pItem, bool onlyToBreakCC)
{
    ItemPrototype const* pProto = pItem->GetProto();
    for (auto const& itr : pProto->Spells)
    {
        if (itr.SpellId && itr.SpellTrigger == ITEM_SPELLTRIGGER_ON_USE)
        {
            if (SpellEntry const* pSpellEntry = sSpellMgr.GetSpellEntry(itr.SpellId))
            {
                if (me->IsSpellReady(pSpellEntry, pProto))
                {
                    if (onlyToBreakCC && !pSpellEntry->HasAttribute(SPELL_ATTR_EX_IMMUNITY_PURGES_EFFECT))
                        continue;

                    if (pSpellEntry->IsPositiveSpell())
                        return me->CastSpell(me, pSpellEntry, false, pItem) == SPELL_CAST_OK;
                    else if (me->GetVictim())
                        return me->CastSpell(me->GetVictim(), pSpellEntry, false, pItem) == SPELL_CAST_OK;
                }
            }
        }
    }
    return false;
}

// Whether any aura currently on this bot works by one of the given mechanics.
//
// Asked of the mechanic rather than the aura type because the two disagree in exactly the case
// that matters: Sleep applies SPELL_AURA_MOD_STUN, so anything looking for a sleep by aura type
// finds a stun and anything treating that as a stun reaches for the wrong answer.
bool CombatBotBaseAI::HasCrowdControlOfMechanic(std::initializer_list<uint32> mechanics) const
{
    for (auto const& itr : me->GetSpellAuraHolderMap())
    {
        SpellEntry const* pEntry = itr.second ? itr.second->GetSpellProto() : nullptr;
        if (!pEntry)
            continue;

        for (uint32 mechanic : mechanics)
        {
            if (pEntry->Mechanic == mechanic)
                return true;

            for (uint32 i = 0; i < MAX_SPELL_EFFECTS; ++i)
                if (pEntry->EffectMechanic[i] == mechanic)
                    return true;
        }
    }

    return false;
}

void CombatBotBaseAI::BreakCrowdControlEffects()
{
    if (UseTrinketEffects(true))
        return;

    // Will of the Forsaken, handed to every undead at character creation and never once used by a
    // bot. It grants immunity to charm, fear and sleep - mechanics 1, 5 and 10, written into the
    // spell as three MECHANIC_IMMUNITY auras - and because Spell::CheckCast derives its
    // mechanic_immune from the spell being cast, it is castable while under all three. That is the
    // whole point of the ability and it is the only answer an undead rogue or mage has to a sleep.
    //
    // Checked against those three mechanics specifically rather than against being controlled at
    // all, because it does not break a stun and it is on a two minute cooldown: spending it on
    // something it cannot cure is worse than not having it.
    if (me->HasSpell(CB_SPELL_WILL_OF_THE_FORSAKEN) &&
        HasCrowdControlOfMechanic({ MECHANIC_CHARM, MECHANIC_FEAR, MECHANIC_SLEEP }))
    {
        if (SpellEntry const* pWotf = sSpellMgr.GetSpellEntry(CB_SPELL_WILL_OF_THE_FORSAKEN))
        {
            if (CanTryToCastSpell(me, pWotf) && DoCastSpell(me, pWotf) == SPELL_CAST_OK)
            {
                if (sWorld.getConfig(CONFIG_BOOL_PARTY_BOT_COMBAT_LOG))
                {
                    sLog.Out(LOG_BASIC, LOG_LVL_MINIMAL,
                             "[BotCombat] racial bot='%s' broke charm, fear or sleep with Will of "
                             "the Forsaken", me->GetName());
                }

                return;
            }
        }
    }

    switch (me->GetClass())
    {
        case CLASS_PALADIN:
        {
            if (m_spells.paladin.pDivineShield &&
                CanTryToCastSpell(me, m_spells.paladin.pDivineShield))
            {
                if (DoCastSpell(me, m_spells.paladin.pDivineShield) == SPELL_CAST_OK)
                {
                    if (m_role != ROLE_HEALER)
                    {
                        me->m_Events.AddLambdaEventAtOffset([player = me, spellId = m_spells.paladin.pDivineShield->Id]()
                        {
                            if (player->GetHealthPercent() > 75.0f && player->GetAttackers().size() < 3)
                                player->RemoveAurasDueToSpellByCancel(spellId);
                        }, 1 * IN_MILLISECONDS);
                    }
                    return;
                }
            }
            break;
        }
        case CLASS_WARRIOR:
        {
            // Berserker Rage carries two MECHANIC_IMMUNITY effects, fear and knockout, and
            // SPELL_ATTR_EX_IMMUNITY_PURGES_EFFECT alongside them. That combination is the whole
            // reason it works here: Spell::CheckCast builds mechanic_immune out of those effects
            // and then waives its own fleeing check against it, which is the same route the Will
            // of the Forsaken block above takes, and the purge attribute strips the fear on
            // application rather than merely preventing the next one.
            //
            // Thirty second cooldown against a thirty five to forty five second fear, so where it
            // can be reached at all it covers every cast rather than only the first - which is
            // what Will of the Forsaken, on two minutes, cannot do.
            //
            // It cannot be reached from Defensive Stance, and that is a real limit rather than an
            // omission here. The spell is Berserker Stance only, and a stance change is an
            // ordinary spell with no fear immunity of its own, so CheckCast refuses it for
            // precisely as long as the fear runs. A protection tank gets nothing from this and
            // still needs Tremor Totem or an undead's racial; a fury warrior already standing in
            // the right stance gets all of it. CanTryToCastSpell reads the stance requirement
            // through GetErrorAtShapeshiftedCast, so there is nothing to test for separately.
            if (m_spells.warrior.pBerserkerRage &&
                HasCrowdControlOfMechanic({ MECHANIC_FEAR, MECHANIC_KNOCKOUT }) &&
                CanTryToCastSpell(me, m_spells.warrior.pBerserkerRage))
            {
                if (DoCastSpell(me, m_spells.warrior.pBerserkerRage) == SPELL_CAST_OK)
                {
                    if (sWorld.getConfig(CONFIG_BOOL_PARTY_BOT_COMBAT_LOG))
                    {
                        sLog.Out(LOG_BASIC, LOG_LVL_MINIMAL,
                                 "[BotCombat] fearbreak bot='%s' role=%s broke a fear or a sap "
                                 "with Berserker Rage", me->GetName(), GetRoleName(m_role));
                    }

                    return;
                }
            }
            break;
        }
        case CLASS_MAGE:
        {
            if (me->HasUnitState(UNIT_STATE_STUNNED) && m_spells.mage.pBlink &&
                CanTryToCastSpell(me, m_spells.mage.pBlink))
            {
                if (DoCastSpell(me, m_spells.mage.pBlink) == SPELL_CAST_OK)
                    return;
            }
            if (m_spells.mage.pIceBlock &&
                CanTryToCastSpell(me, m_spells.mage.pIceBlock))
            {
                if (DoCastSpell(me, m_spells.mage.pIceBlock) == SPELL_CAST_OK)
                {
                    me->m_Events.AddLambdaEventAtOffset([player = me, spellId = m_spells.mage.pIceBlock->Id]()
                    {
                        if (player->GetHealthPercent() > 75.0f && player->GetAttackers().size() < 3)
                            player->RemoveAurasDueToSpellByCancel(spellId);
                    }, 1 * IN_MILLISECONDS);
                    return;
                }
            }
            break;
        }
        case CLASS_DRUID:
        {
            bool polymorphed = false;
            auto const& auraList = me->GetAurasByType(SPELL_AURA_MOD_CONFUSE);
            for (auto const& pAura : auraList)
            {
                if (pAura->GetSpellProto()->Mechanic == MECHANIC_POLYMORPH)
                {
                    polymorphed = true;
                    break;
                }
            }

            if (polymorphed)
            {
                SpellEntry const* pShapeshift = nullptr;

                if (m_role == ROLE_TANK && m_spells.druid.pBearForm && CanTryToCastSpell(me, m_spells.druid.pBearForm))
                    pShapeshift = m_spells.druid.pBearForm;
                else if (m_role == ROLE_MELEE_DPS && m_spells.druid.pCatForm && CanTryToCastSpell(me, m_spells.druid.pCatForm))
                    pShapeshift = m_spells.druid.pCatForm;
                else if (m_role == ROLE_RANGE_DPS && m_spells.druid.pMoonkinForm && CanTryToCastSpell(me, m_spells.druid.pMoonkinForm))
                    pShapeshift = m_spells.druid.pMoonkinForm;
                else
                {
                    for (auto const& pSpell : m_spells.raw.spells)
                    {
                        if (pSpell && pSpell->HasAura(SPELL_AURA_MOD_SHAPESHIFT) && CanTryToCastSpell(me, pSpell))
                        {
                            pShapeshift = pSpell;
                            break;
                        }
                    }
                }

                if (pShapeshift && DoCastSpell(me, pShapeshift) == SPELL_CAST_OK)
                {
                    if (m_role == ROLE_HEALER)
                    {
                        me->m_Events.AddLambdaEventAtOffset([player = me, spellId = pShapeshift->Id]()
                        {
                            player->RemoveAurasDueToSpellByCancel(spellId);
                        }, 1 * IN_MILLISECONDS);
                    }
                    return;
                }
            }
            break;
        }
    }
}

// The racials that are simply free throughput, used when there is something to use them on.
//
// Both are on a two or three minute cooldown against fights that last a fraction of that, so there
// is no husbandry to do: the only wrong answer is the one the bots gave until now, which was never
// to press them at all.
bool CombatBotBaseAI::UseOffensiveRacial()
{
    if (!me->IsInCombat() || !me->GetVictim())
        return false;

    // Blood Fury trades healing received for attack power, so it belongs to the bots being healed
    // least. On a tank it is a straight downgrade during the seconds that matter most.
    if (m_role != ROLE_TANK && m_role != ROLE_HEALER &&
        me->HasSpell(CB_SPELL_BLOOD_FURY))
    {
        if (SpellEntry const* pSpellEntry = sSpellMgr.GetSpellEntry(CB_SPELL_BLOOD_FURY))
            if (CanTryToCastSpell(me, pSpellEntry) && DoCastSpell(me, pSpellEntry) == SPELL_CAST_OK)
                return true;
    }

    // Berserking is haste and helps every role, including a healer trying to land a cast before
    // somebody dies.
    if (me->HasSpell(CB_SPELL_BERSERKING))
    {
        if (SpellEntry const* pSpellEntry = sSpellMgr.GetSpellEntry(CB_SPELL_BERSERKING))
            if (CanTryToCastSpell(me, pSpellEntry) && DoCastSpell(me, pSpellEntry) == SPELL_CAST_OK)
                return true;
    }

    return false;
}

bool CombatBotBaseAI::IsWearingShield(Player* pPlayer) const
{
    Item* pItem = pPlayer->GetItemByPos(INVENTORY_SLOT_BAG_0, EQUIPMENT_SLOT_OFFHAND);
    if (!pItem)
        return false;

    if (pItem->GetProto()->InventoryType == INVTYPE_SHIELD)
        return true;

    return false;
}

bool CombatBotBaseAI::IsInDuel() const
{
    return me->m_duel && me->m_duel->startTime != 0;
}

CombatBotRoles CombatBotBaseAI::GetRole() const
{
    if (m_role == ROLE_HEALER && IsInDuel())
    {
        if (IsMeleeDamageClass(me->GetClass()))
            return ROLE_MELEE_DPS;
        else
            return ROLE_RANGE_DPS;
    }

    return m_role;
}

void CombatBotBaseAI::SendBattlefieldPortPacket()
{
    for (uint32 i = BATTLEGROUND_QUEUE_AV; i <= BATTLEGROUND_QUEUE_AB; i++)
    {
        if (me->IsInvitedForBattleGroundQueueType(static_cast<BattleGroundQueueTypeId>(i)))
        {
            WorldPackets::Battleground::BattleFieldPort packet;
#if SUPPORTED_CLIENT_BUILD > CLIENT_BUILD_1_8_4
            packet.mapId = GetBattleGrounMapIdByTypeId(static_cast<BattleGroundTypeId>(i));
#endif
            packet.action = 1;
            me->GetSession()->HandleBattleFieldPortOpcode(packet);
            break;
        }
    }
}

void CombatBotBaseAI::SendBattlemasterJoinPacket(uint8 battlegroundId)
{
    uint32 instanceId = 0; // first available
    uint32 mapId;
    switch (battlegroundId)
    {
        case BATTLEGROUND_QUEUE_AV:
            mapId = MAP_ALTERAC_VALLEY;
            break;
        case BATTLEGROUND_QUEUE_WS:
            mapId = MAP_WARSONG_GULCH;
            break;
        case BATTLEGROUND_QUEUE_AB:
            mapId = MAP_ARATHI_BASIN;
            break;
        default:
            sLog.Out(LOG_BASIC, LOG_LVL_ERROR, "BattleBot: Invalid BG queue type!");
            botEntry->requestRemoval = true;
            return;
    }

    me->GetSession()->RequestBgJoinQueue(me->GetObjectGuid(), instanceId, mapId, false);
}

void CombatBotBaseAI::SendAreaTriggerPacket(uint32 areaTriggerId)
{
    WorldPackets::Misc::AreaTrigger packet;
    packet.triggerId = areaTriggerId;
    me->GetSession()->HandleAreaTriggerOpcode(packet);
}

void CombatBotBaseAI::ActivateNearbyAreaTrigger()
{
    for (auto const& itr : sObjectMgr.GetAreaTriggersMap())
    {
        AreaTriggerEntry const* pTrigger = &itr.second;
        if (!pTrigger)
            continue;

        if (!IsPointInAreaTriggerZone(pTrigger, me->GetMapId(), me->GetPositionX(), me->GetPositionY(), me->GetPositionZ(), 5.0f))
            continue;

        // Every one of them, not the lowest numbered. Triggers overlap, and at the Orb of
        // Command two sit within a foot of each other: the lower is inert and the higher is the
        // only way a ghost gets back into Blackwing Lair. Stopping at the first found means the
        // bot reports the wrong one and walks away from a run it had already completed.
        //
        // Sending several is safe and is what a client does. The handler re-tests range when it
        // processes each packet, so once one of them moves the bot the rest are ignored.
        SendAreaTriggerPacket(pTrigger->id);
    }
}

void CombatBotBaseAI::OnPacketReceived(WorldPacket const* packet)
{
    // Must always check "me" player pointer here!
    //printf("Bot received %s\n", LookupOpcodeName(packet->GetOpcode()));
    switch (packet->GetOpcode())
    {
        case SMSG_LOGIN_SETTIMESPEED:
        {
            if (!me)
                return;

            UpdateVisualHonorRankBasedOnItems();
            break;
        }
        case SMSG_TRADE_STATUS:
        {
            if (!me)
                return;

            uint32 status = *((uint32*)(*packet).contents());
            if (status == TRADE_STATUS_BEGIN_TRADE)
            {
                auto data = std::make_unique<NullClientPacket>(CMSG_BEGIN_TRADE);
                me->GetSession()->QueuePacket(std::move(data));
            }
            else if (status == TRADE_STATUS_TRADE_ACCEPT)
            {
                TradeData* trade = me->GetTradeData();
                TradeData* traderTrade = trade ? trade->GetTraderData() : nullptr;
                if (!traderTrade)
                    return;

                auto data = std::make_unique<WorldPackets::Trade::AcceptTrade>();
                data->stateIndex = traderTrade->GetServerStateIndex();
                me->GetSession()->QueuePacket(std::move(data));
            }
            else if (status == TRADE_STATUS_TRADE_COMPLETE)
            {
                EquipOrUseNewItem();
                UpdateVisualHonorRankBasedOnItems();
            }
            break;
        }
        case SMSG_RESURRECT_REQUEST:
        {
            if (!me)
                return;

            auto data = std::make_unique<WorldPackets::Misc::ResurrectResponse>();
            data->resurrectorGuid = me->GetResurrector();
            data->accept = true;
            me->GetSession()->QueuePacket(std::move(data));
            break;
        }
        case SMSG_BATTLEFIELD_STATUS:
        {
            if (!me)
                return;

            if (me->IsBeingTeleported() || me->InBattleGround())
                m_receivedBgInvite = false;
            else
            {
                for (uint32 i = BATTLEGROUND_QUEUE_AV; i <= BATTLEGROUND_QUEUE_AB; i++)
                {
                    if (me->IsInvitedForBattleGroundQueueType(BattleGroundQueueTypeId(i)))
                    {
                        m_receivedBgInvite = true;
                        break;
                    }
                }
            }
            return;
        }
        case SMSG_LOOT_START_ROLL:
        {
            if (!me)
                return;

            // Left alone for an AI that judges loot for itself. This blanket pass is here so that a
            // headless session with no opinion cannot leave a roll waiting out its sixty seconds,
            // and for a battle bot that is the whole of the right answer. For a party bot it was
            // the wrong one, and silently: the vote went out on the packet, in the same instant the
            // roll opened, so by the time UpdateLootRolls came round on the next tick the bot was
            // no longer listed as undecided and DecideLootRoll was never reached. Every party bot
            // passed on everything, instantly, and the evaluator behind them -- stat weights,
            // upgrade deltas, the roll log, all of it -- has never once been consulted in live play.
            if (AnswersLootRollsItself())
                return;

            uint64 guid = *((uint64*)(*packet).contents());
            uint32 slot = *(((uint32*)(*packet).contents()) + 2);

            auto data = std::make_unique<WorldPackets::Loot::LootRoll>();
            data->lootedTarget = ObjectGuid(guid);
            data->itemSlot = slot;
            data->rollType = ROLL_PASS;
            me->GetSession()->QueuePacket(std::move(data));
            return;
        }
    }

    // Teleport acknowledgement lives there, so that every headless session can change maps
    // rather than only the ones that also fight.
    PlayerBotAI::OnPacketReceived(packet);
}
