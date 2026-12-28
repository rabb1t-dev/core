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

#ifndef MANGOS_ITEMEVALUATOR_H
#define MANGOS_ITEMEVALUATOR_H

#include "Common.h"
#include "Policies/Singleton.h"

#include <set>
#include <string>
#include <unordered_map>
#include <vector>

class Item;
class Player;
struct ItemPrototype;
struct SpellEntry;
struct SpellItemEnchantmentEntry;

// Flat resolved contribution of an item. Vanilla puts most of what decides BiS into
// equip-trigger spells rather than ItemStat, so the interesting work is collapsing those
// layers into one vector before anyone asks whether A is better than B.
struct ResolvedStats
{
    int32 armor = 0;
    int32 stam = 0;
    int32 spi = 0;
    int32 intellect = 0;
    int32 str = 0;
    int32 agi = 0;

    int32 ap = 0;
    int32 hit = 0;
    int32 crit = 0;
    // Skill with the weapon actually being used, melee or ranged: they share a column
    // because no character benefits from two at once, and gear that raises several is worth
    // the largest, not their sum. Ranged attack power is a different and much cheaper stat,
    // so it stays in its own field.
    int32 weapon_skill = 0;
    int32 defense = 0;
    int32 dodge = 0;
    int32 parry = 0;
    int32 block = 0;
    // Includes the base block printed on a shield, not just what equip effects add.
    int32 block_value = 0;
    int32 ranged_ap = 0;

    int32 spdmg = 0;
    // Damage to a single school, indexed by SpellSchools. Kept apart from spdmg, which is the
    // all-schools column the stat sheet records, and credited only to specs that cast it.
    int32 spdmg_school[7] = {};
    int32 sppen = 0;
    int32 sphit = 0;
    int32 spcrit = 0;
    int32 spheal = 0;
    int32 mp5 = 0;

    int32 fire_res = 0;
    int32 nat_res = 0;
    int32 frost_res = 0;
    int32 shadow_res = 0;
    int32 arcane_res = 0;
    int32 holy_res = 0;

    // Set bonuses that are not a stat at all -- a proc, a totem's radius, a heal that jumps --
    // counted rather than resolved. Each is worth SET_EFFECT_STAT_POINTS of the spec's best stat
    // (ItemEvaluator::Score), so a set whose bonuses are all effects is still worth collecting.
    int32 set_effects = 0;

    // Weapon shape. avg_hit is average damage per swing, dps is damage per second, speed
    // is swing time in seconds. They are meaningful only for weapons and are left at zero
    // for everything else so a weight that ignores them cannot accidentally credit them.
    float avg_hit = 0.0f;
    float dps = 0.0f;
    float speed = 0.0f;
    // The part of those three that comes from a bow, gun, crossbow, thrown weapon or wand, so that
    // Score can tell the weapon a class fights with from the one it only carries for the stats.
    float ranged_avg_hit = 0.0f;
    float ranged_dps = 0.0f;
    float ranged_speed = 0.0f;
};

// Per-class per-spec priorities. Tunable without a recompile: the values live in
// raidguild_stat_weight and are reloaded with the rest of the world tables.
struct StatWeights
{
    uint8 classId = 0;
    std::string spec;

    float avg_hit = 0.0f;
    float dps = 0.0f;
    float speed = 0.0f;
    float armor = 0.0f;
    float stam = 0.0f;
    float spi = 0.0f;
    float intellect = 0.0f;
    float str = 0.0f;
    float agi = 0.0f;
    float ap = 0.0f;
    float hit = 0.0f;
    float crit = 0.0f;
    float weapon_skill = 0.0f;
    float defense = 0.0f;
    float dodge = 0.0f;
    float parry = 0.0f;
    float block = 0.0f;
    float block_value = 0.0f;
    float ranged_ap = 0.0f;
    float spdmg = 0.0f;
    float sppen = 0.0f;
    float sphit = 0.0f;
    float spcrit = 0.0f;
    float spheal = 0.0f;
    float mp5 = 0.0f;
    float fire_res = 0.0f;
    float nat_res = 0.0f;
    float frost_res = 0.0f;

    // Schools this spec's damage is cast in, as a school mask. Not a column: derived from the
    // class and spec at load. Single-school spell damage in one of them is worth spdmg.
    uint32 spdmg_schools = 0;

    // Hard caps, in the same gear-derived units the resolver accumulates: the total past
    // which another point is worth nothing. Zero means uncapped.
    //
    // Hit is capped because a miss chance cannot go below zero, and weapon skill because
    // its miss and dodge reduction stops at the target's defense. Both caps depend on
    // talents and racials that gear knows nothing about — a rogue with Precision needs 5%
    // less hit from gear than one without — so the authored number is the gear total for a
    // member already carrying that spec's talents, which is what makes it a per-spec row
    // rather than a constant.
    //
    // Defense deliberately has no cap. Past crit immunity it stops being decisive but keeps
    // giving dodge and miss, so it diminishes rather than ending, and a hard cap would
    // model it worse than the linear weight does.
    float hit_cap = 0.0f;
    float sphit_cap = 0.0f;
    float weapon_skill_cap = 0.0f;

    // Resistance from gear past which another point is worth nothing. Never authored in the
    // table: set only on the copy a bot builds for a resistance set, where the weight is large
    // and the cap is what stops it buying resistance the fight does not need with stamina it
    // does.
    float fire_res_cap = 0.0f;
    float nat_res_cap = 0.0f;
    float frost_res_cap = 0.0f;
};

class ItemEvaluator
{
    public:
        void Load();

        // Sum of ItemStat, Armor, Block, resistances and weapon shape, plus every
        // ITEM_SPELLTRIGGER_ON_EQUIP aura resolved through spell_template. When an Item
        // instance is supplied its random-property enchantment slots are folded in too;
        // evaluating a prototype alone (a drop before it is rolled) skips them.
        ResolvedStats ResolveItem(ItemPrototype const* pProto, Item const* pItem = nullptr) const;

        // The same resolution for a bare spell id, which the differential test uses to
        // cross-check the sheet's 498-row hand table against spell_template.
        ResolvedStats ResolveSpell(uint32 spellId) const;

        StatWeights const* GetWeights(uint8 classId, std::string const& spec) const;

        // Exact, with no fallback, so a command that has just been handed a spec name can say
        // whether it will be scored on its own weights or on somebody else's.
        bool HasWeights(uint8 classId, std::string const& spec) const;

        // One item against one weight row, linear and uncapped. Correct for comparing two
        // candidates for the same slot in isolation, and the form the differential test
        // checks, but it cannot see anything that belongs to a combination.
        float Score(ResolvedStats const& stats, StatWeights const& weights) const;

        // A whole worn set: the sum of its pieces plus every set bonus the combination
        // triggers. Set bonuses are why this cannot be derived from per-item scores — an
        // individually worse piece can be the right answer when it completes a tier set.
        ResolvedStats ResolveLoadout(std::vector<Item*> const& worn, Player const* pPlayer = nullptr) const;

        // The same for a hypothetical loadout that nobody is wearing, which is what a test
        // asking whether the arithmetic is right needs. Prototypes carry no random-property
        // enchantments, so unlike the overload above this sees only what the item is before
        // it is rolled.
        ResolvedStats ResolveLoadout(std::vector<ItemPrototype const*> const& worn,
            Player const* pPlayer = nullptr) const;

        // Score a total with the weight row's caps applied. Only meaningful on a total: a
        // cap is a property of everything worn at once, so asking whether one item is past
        // the hit cap has no answer.
        float ScoreLoadout(ResolvedStats const& total, StatWeights const& weights) const;

        // Candidate versus what currently occupies its target slot(s). Returns how much
        // better the candidate is (positive means wear it). Handles one-hand versus
        // two-hand swaps, where both hands have to leave together, and the paired ring
        // and trinket slots, where the worse of the two occupants is the right baseline.
        float UpgradeDelta(Player* pPlayer, ItemPrototype const* pProto,
            Item const* pItem, StatWeights const& weights) const;

        // What a set piece adds through its set bonus alone, given the other pieces of that set
        // the player already wears or carries. Zero for an item outside a set, and for one whose
        // slot the player already fills with a piece of the same set. UpgradeDelta compares one
        // item with one item and cannot see this; OptimizeEquipment can, but only after the roll.
        float SetPieceGain(Player* pPlayer, ItemPrototype const* pProto, StatWeights const& weights) const;

        // Assigns the best combination available into the equipment slots, from everything
        // the character is wearing or carrying, bags included. Judged on the loadout score,
        // so set bonuses and caps decide swaps that per-slot scoring would get wrong.
        // Never settles for a loadout worse than the one already worn. Displaced gear goes
        // to bags or mail through AutoUnequipItemFromSlot; nothing is destroyed.
        // requireShield forces a one-hander and a shield rather than letting the score choose.
        // A tank that can hold a shield has to hold one: the loadout score only sees stats, and a
        // two-hander frequently wins on stats while silently forfeiting Shield Bash, Shield Block
        // and every point of block chance. One capture has a warrior tank refuse fifty nine
        // interrupts in a row with SPELL_FAILED_EQUIPPED_ITEM_CLASS for exactly this reason.
        // Whether a bot should wear this armour, judged by its armour class rather than by
        // its stats. True for everything that is not armour in one of the nine slots that
        // have an armour class -- weapons, cloaks, shields, necks, rings, trinkets and held
        // items are all judged on their own terms.
        //
        // For those nine the rule is the heaviest class the character is trained in, or one
        // step below it. Not strict equality: a level 40 warrior's highest is plate, and
        // plate that early is three statless breastplates, while the mail a real warrior is
        // still half-dressed in at that level is thirty-five pieces, eleven of them carrying
        // strength. Strict equality is what left a slot with nothing in it worth wearing.
        //
        // Armour of subclass MISC has no armour class at all -- that subclass is the dresses,
        // the shirts and the tabards -- and is refused outright. It is the hole a wedding
        // hanbok walked through: the test it had to pass was written to compare proficiency
        // skills, and a cosmetic piece has none to compare.
        static bool IsUsableArmorClass(Player const* pPlayer, ItemPrototype const* pProto);

        // Armour in one of those nine slots that has no armour class at all: the dresses and
        // the shirts. Nobody wears these, healers included, so it is asked separately from
        // the question above, which healers are exempt from.
        static bool IsCosmeticArmor(ItemPrototype const* pProto);

        //
        // anyArmorClass lifts the rule that armour must be of the best class the character is
        // trained in, and is meant for healers, who routinely want the intellect piece over the
        // heavier one. For everyone else the rule holds: the weights value armour at a fraction
        // of a point where stamina is worth four, so a cloth robe with a little stamina beats a
        // plate chest with none, and the search will put a warrior in it every time.
        uint32 OptimizeEquipment(Player* pPlayer, StatWeights const& weights,
                                 bool requireShield = false,
                                 bool anyArmorClass = false) const;

        // Whether this character could have come by the item at all, and through which quest.
        //
        // Gear handed out by level and score alone produced characters no player could be: a
        // Horde warrior with Magni's Will, which only Princess Moira in Ironforge gives out, two
        // of a ring that is one of four choices from a single quest, a Stormpike pendant on an
        // undead priest. None of that is in the item row. Magni's Will has no race mask, the
        // Alterac Valley gear has no reputation requirement, and the only thing that makes
        // either one Alliance is who hands it over.
        //
        // An item that drops or is crafted is open to anyone. Otherwise one of its sources has
        // to be reachable: a vendor that is not hostile to the character, or a quest its race
        // and class may take, from a giver that is not hostile, that is not already spent.
        // `claimedQuests` is the set already spent; a quest-only item reports the quest it
        // would come from through `pQuestId`, so the caller can spend it. A repeatable quest
        // is never spent. An item with no recorded source at all is allowed, since that says
        // more about the database than the item.
        bool CanObtain(Player const* pPlayer, ItemPrototype const* pProto,
                       std::set<uint32> const& claimedQuests, uint32* pQuestId = nullptr) const;

        // The quest an item the character already holds came from, so that what it is wearing
        // spends quests before anything new is chosen. Zero when it did not need one.
        uint32 SourceQuestOf(Player const* pPlayer, ItemPrototype const* pProto,
                             std::set<uint32> const& claimedQuests) const;

        // Whether anything in this patch's world hands the item out: a drop, a craft, a vendor
        // or a quest. Stands in for ItemPrototype::Discovered when dressing a member, because a
        // drop is only discovered once someone on this server has looted it, and on a server
        // this size that left most dungeon blues out of every pool.
        bool HasSource(uint32 itemId) const { return m_sources.find(itemId) != m_sources.end(); }

        // The class a dungeon set is cut for. Dungeon sets 1 and 2 carry no class restriction
        // in this database, so a priest scoring Magister's and Dreadmist pieces on intellect
        // dressed as half a mage and half a warlock. Zero for a set that belongs to nobody in
        // particular, which includes every set the item rows already restrict.
        static uint8 ItemSetClass(uint32 setId);

    private:
        struct ItemSources
        {
            // Drops, or is made by a profession: anyone may have it.
            bool open = false;
            std::vector<uint32> vendorFactions;
            std::vector<uint32> quests;
        };

        void LoadItemSources();
        bool IsQuestReachable(Player const* pPlayer, uint32 questId) const;

        std::unordered_map<uint32, ItemSources> m_sources;
        // Faction templates of the creatures that start each quest. Empty for a quest started
        // from an object or an item, which is judged on its race and class masks alone.
        std::unordered_map<uint32, std::vector<uint32>> m_questStarterFactions;

        void ApplySpell(ResolvedStats& stats, SpellEntry const* pSpell) const;
        void ApplyEnchantment(ResolvedStats& stats, SpellItemEnchantmentEntry const* pEnchant) const;
        void ApplyWeaponShape(ResolvedStats& stats, ItemPrototype const* pProto) const;

        // What holding `count` pieces of `setId` is worth. Every set spell whose threshold
        // the count reaches, resolved the same way an equip-trigger spell is. The player is
        // consulted only for the profession-set skill requirement, and may be null.
        ResolvedStats SetBonus(uint32 setId, uint32 count, Player const* pPlayer) const;

        // classId << 8 | hash of Spec is overkill; keyed as "classId:spec".
        std::unordered_map<std::string, StatWeights> m_weights;
};

#define sItemEvaluator MaNGOS::Singleton<ItemEvaluator>::Instance()

#endif
