#ifndef MANGOS_BOT_PROVISIONS_H
#define MANGOS_BOT_PROVISIONS_H

#include "Common.h"
#include "CombatBotBaseAI.h"

#include <unordered_set>
#include <vector>

struct ItemPrototype;
class Player;

// What a bot arrives at a dungeon carrying, beyond the gear on its back.
//
// Gearing a bot to its level turned out to be only half of what a real group brings. A hardcore
// guild clearing Wailing Caverns at the same levels does noticeably more damage than five
// correctly geared characters, and the difference is not gear: it is a permanent enchant on every
// weapon, an hour-long elixir on every character, a sharpening stone on every blade. None of that
// is level inappropriate. All of it is what a player who cares about not dying actually does, and
// none of it existed here.
//
// Two kinds of thing, deliberately kept apart:
//
//   Enchants are permanent, applied once when the bot's gear is settled, and cost nothing at
//   runtime. They go in the item's permanent enchantment slot directly rather than by casting an
//   enchanting spell, so no skill requirement or item level requirement applies.
//
//   Consumables are items the bot is handed and then drinks or applies out of combat. Elixirs and
//   scrolls buff the character; stones and oils are temporary weapon enchants and so compete for
//   the temporary enchantment slot, which is the same slot a rogue's poison uses. A rogue
//   therefore gets no stone: the poison is worth more.

struct BotEnchantChoice
{
    uint32 minLevel;
    uint32 enchantId;
    char const* name;
};

struct BotConsumableChoice
{
    uint32 itemId;
    uint32 minLevel;
    char const* name;

    // Set when the item's effect is a temporary weapon enchant rather than a buff on the drinker,
    // which changes how it has to be used: the weapon is the target, not the bot.
    bool appliesToWeapon;

    // The level at which a stronger item for the same stat replaces this one, or zero for never.
    // Two buffs to one stat do not add up, so carrying both only wastes the weaker.
    uint32 supersededAt;

    bool IsForLevel(uint32 level) const
    {
        return level >= minLevel && (!supersededAt || level < supersededAt);
    }
};

// The permanent enchant for a weapon, given the wearer's level and whether the weapon is being
// swung or cast with. Zero when nothing is worth applying yet.
uint32 GetBotWeaponEnchant(uint32 level, bool casterWeapon);

// The permanent enchant for an armour slot, chosen for the role that has to wear it. Zero when
// that slot has nothing worth applying at this level.
uint32 GetBotArmorEnchant(uint8 equipmentSlot, uint8 classId, CombatBotRoles role, uint32 level);

// Everything a bot of this class, role and level should be carrying, in the order it should be
// used. Empty for a bot too low for any of it.
std::vector<BotConsumableChoice> const& GetBotConsumables(uint8 classId, CombatBotRoles role, uint32 level);

// The best health and mana potion this level can drink. The mana one is zero below level five,
// where none exists yet.
uint32 GetBotHealthPotion(uint32 level);
uint32 GetBotManaPotion(uint32 level);

// Greater Fire Protection Potion. Required level 48. It absorbs fire damage rather than
// restoring a bar, and it shares potion cooldown category 4, so it is stocked beside the
// health and mana potions instead of being mixed into the pre-pull elixir list.
uint32 GetBotFireProtectionPotion(uint32 level);

// Spell 17543, the on-use effect of item 13457. School absorb (aura 69) for fire, 1950 to 3250.
static constexpr uint32 BOT_SPELL_GREATER_FIRE_PROTECTION = 17543;

// Demonic Rune for a mana user high enough to be raiding, zero otherwise. It shares the
// healthstone's cooldown rather than the potions', so it is a second mana restore per fight.
uint32 GetBotManaRune(uint32 level);

// The flask a raider of this role drinks, zero where none is worth it. Only meant for raids.
uint32 GetBotFlask(uint8 classId, CombatBotRoles role, uint32 level);

// The weapon stone that suits a weapon of this subclass: sharpening for bladed, weightstone for
// blunt. Zero for a weapon that takes neither, such as a bow.
uint32 GetBotWeaponStone(uint32 weaponSubclass, uint32 level);

// Spell books.
//
// A real character's spellbook is the trainer, its talents, the class quests, whatever it bought
// from a vendor, and the books it was lucky enough to see drop and win the roll for. A bot's was
// whatever the skill line tables said it might hold at its level, and those tables carry every
// raid book rank, every triggered effect and every hidden test spell, so a bot at sixty held
// Fireball rank 12, Heroic Strike rank 9 and Greater Heal rank 5 from the moment it was made and
// no one in a raid ever had to find the book.
//
// So the rule here is the one a player lives under. A book is something a bot rolls for and learns
// when it wins, and the only books it starts with are the ones from the dungeons the guild has on
// farm.

// The spell a book item teaches, or zero for anything that is not a spell book.
uint32 GetBookTaughtSpell(ItemPrototype const* pProto);

// What a bot would learn by reading this item now: its spell, or zero when the item is not a book,
// the bot cannot use it, or the bot already knows that rank or a higher one.
uint32 GetBookSpellForBot(Player const* pPlayer, ItemPrototype const* pProto);

// The spells a vendor sells a book for. Buying one is a matter of gold, never of luck, so a bot
// holds these as it holds a trainer's.
std::unordered_set<uint32> const& GetVendorBookSpells();

// The spells a quest hands out, with the spell a "learn" reward teaches resolved. Stances, Taunt,
// the warlock demons and every other class quest ability live here and nowhere in a trainer table.
std::unordered_set<uint32> const& GetQuestRewardSpells();

// The books that drop in Blackrock Depths, the Spires, Stratholme and Dire Maul, which the guild
// farms and which every bot of the right class and level therefore already holds.
std::vector<uint32> const& GetFarmedDungeonBooks();

// Teaches the bot every farmed dungeon book it can use and does not yet know. Idempotent.
void LearnFarmedDungeonBooks(Player* pPlayer);

#endif
