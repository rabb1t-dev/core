#include "BotProvisions.h"
#include "ItemPrototype.h"
#include "Player.h"
#include "ObjectMgr.h"
#include "SpellMgr.h"
#include "Creature.h"
#include "Unit.h"

// Enchant ids are SpellItemEnchantment entries, taken from EffectMiscValue of the enchanting spell
// that applies them. They are recorded here rather than looked up by spell so that applying one
// costs nothing and needs no enchanter: the id goes straight into the item.
enum BotWeaponEnchants
{
    ENCHANT_WEAPON_MINOR_STRIKING = 250,        // +1 damage
    ENCHANT_WEAPON_LESSER_STRIKING = 241,       // +2 damage
    ENCHANT_WEAPON_STRIKING = 943,              // +3 damage
    ENCHANT_WEAPON_FIERY = 803,                 // chance of additional fire damage on hit
    ENCHANT_WEAPON_CRUSADER = 1900,             // chance on hit of +100 strength and a heal
    ENCHANT_2H_LESSER_INTELLECT = 723,          // +3 intellect
};

enum BotArmorEnchants
{
    ENCHANT_CHEST_MINOR_STATS = 847,            // +1 all stats
    ENCHANT_CHEST_LESSER_STATS = 866,           // +2 all stats
    ENCHANT_CHEST_LESSER_MANA = 246,            // +20 mana
    ENCHANT_BRACER_LESSER_STRENGTH = 823,       // +3 strength
    ENCHANT_BRACER_LESSER_STAMINA = 724,        // +3 stamina
    ENCHANT_BRACER_LESSER_INTELLECT = 723,      // +3 intellect
    ENCHANT_BOOTS_LESSER_AGILITY = 849,         // +3 agility
    ENCHANT_BOOTS_LESSER_STAMINA = 724,         // +3 stamina
    ENCHANT_BOOTS_LESSER_SPIRIT = 255,          // +3 spirit
    ENCHANT_CLOAK_LESSER_PROTECTION = 744,      // +20 armor
    ENCHANT_CLOAK_MINOR_PROTECTION = 783,       // +10 armor
    ENCHANT_SHIELD_LESSER_PROTECTION = 848,     // +30 armor
};

enum BotConsumableItems
{
    ITEM_ELIXIR_OGRES_STRENGTH = 3391,          // level 20, +8 strength, one hour
    ITEM_ELIXIR_LESSER_AGILITY = 3390,          // level 18, +8 agility, one hour
    ITEM_ELIXIR_DEFENSE = 3389,                 // level 16, +50 armor, one hour
    ITEM_ELIXIR_FIREPOWER = 6373,               // level 18, +10 fire damage, one hour
    ITEM_ELIXIR_MINOR_FORTITUDE = 2458,         // level 2, +27 health

    ITEM_SCROLL_STRENGTH = 954,                 // level 10
    ITEM_SCROLL_AGILITY = 3012,                 // level 10
    ITEM_SCROLL_STAMINA_II = 1711,              // level 20
    ITEM_SCROLL_INTELLECT_II = 2290,            // level 20
    ITEM_SCROLL_SPIRIT_II = 1712,               // level 15
    ITEM_SCROLL_PROTECTION_II = 1478,           // level 15

    ITEM_ROUGH_SHARPENING_STONE = 2862,         // level 1, +2 damage
    ITEM_COARSE_SHARPENING_STONE = 2863,        // level 5, +4 damage
    ITEM_HEAVY_SHARPENING_STONE = 2871,         // level 15, +6 damage
    ITEM_ROUGH_WEIGHTSTONE = 3239,              // level 1, +2 damage
    ITEM_COARSE_WEIGHTSTONE = 3240,             // level 5, +4 damage
    ITEM_HEAVY_WEIGHTSTONE = 3241,              // level 15, +6 damage

    ITEM_MINOR_WIZARD_OIL = 20744,              // level 5, +8 spell damage
    ITEM_MINOR_MANA_OIL = 20745,                // level 20, mana regeneration

    // What a raider at the level cap actually turns up with. Levels are the items' required level.
    ITEM_ELIXIR_FORTITUDE = 3825,               // level 25, +120 health
    ITEM_ELIXIR_GREATER_DEFENSE = 8951,         // level 29, +250 armor
    ITEM_ELIXIR_SUPERIOR_DEFENSE = 13445,       // level 43, +450 armor
    ITEM_ELIXIR_GIANTS = 9206,                  // level 38, +25 strength
    ITEM_ELIXIR_GREATER_AGILITY = 9187,         // level 38, +25 agility
    ITEM_ELIXIR_MONGOOSE = 13452,               // level 46, +25 agility, +2% critical strike
    ITEM_ELIXIR_GREATER_INTELLECT = 9179,       // level 37, +25 intellect
    ITEM_ELIXIR_GREATER_ARCANE = 13454,         // level 47, +35 spell damage
    ITEM_ELIXIR_GREATER_FIREPOWER = 21546,      // level 40, +40 fire damage
    ITEM_ELIXIR_FROST_POWER = 17708,            // level 28, +15 frost damage
    ITEM_ELIXIR_SHADOW_POWER = 9264,            // level 40, +40 shadow damage
    ITEM_MAGEBLOOD_POTION = 20007,              // level 40, 12 mana per five seconds

    ITEM_SCROLL_STAMINA_IV = 10307,             // level 50
    ITEM_SCROLL_INTELLECT_IV = 10308,           // level 50
    ITEM_SCROLL_SPIRIT_IV = 10306,              // level 45
    ITEM_SCROLL_PROTECTION_IV = 10305,          // level 45

    ITEM_DENSE_SHARPENING_STONE = 12404,        // level 35, +8 damage
    ITEM_DENSE_WEIGHTSTONE = 12643,             // level 35, +8 damage
    ITEM_ELEMENTAL_SHARPENING_STONE = 18262,    // level 50, +2% critical strike

    ITEM_LESSER_WIZARD_OIL = 20746,             // level 30, +16 spell damage
    ITEM_WIZARD_OIL = 20750,                    // level 40, +24 spell damage
    ITEM_BRILLIANT_WIZARD_OIL = 20749,          // level 45, +36 spell damage, +1% spell critical
    ITEM_LESSER_MANA_OIL = 20747,               // level 40, 8 mana per five seconds
    ITEM_BRILLIANT_MANA_OIL = 20748,            // level 45, 12 mana per five seconds, +25 healing

    ITEM_FLASK_TITANS = 13510,                  // level 50, +400 health, two hours
    ITEM_FLASK_DISTILLED_WISDOM = 13511,        // level 50, +2000 mana, two hours
    ITEM_FLASK_SUPREME_POWER = 13512,           // level 50, +150 spell damage, two hours

    // Shares category 30 with healthstones and mana gems, not the potions' category 4.
    ITEM_DEMONIC_RUNE = 12662,                  // 900-1500 mana for 600-1000 health

    // Potions, which unlike everything above are drunk in the fight rather than before it.
    //
    // All of them share cooldown category 4 at two minutes, health and mana alike, so a bot gets
    // exactly one over a fight of any length this side of a raid and the choice of which is a real
    // one rather than a formality.
    ITEM_MINOR_HEALING_POTION = 118,            // level 1, 70-90
    ITEM_LESSER_HEALING_POTION = 858,           // level 3, 140-180
    ITEM_HEALING_POTION = 929,                  // level 12, 280-360
    ITEM_GREATER_HEALING_POTION = 1710,         // level 21, 455-585
    ITEM_SUPERIOR_HEALING_POTION = 3928,        // level 35, 700-900
    ITEM_MAJOR_HEALING_POTION = 13446,          // level 45, 1050-1350

    ITEM_MINOR_MANA_POTION = 2455,              // level 5, 140-180
    ITEM_LESSER_MANA_POTION = 3385,             // level 14, 280-360
    ITEM_MANA_POTION = 3827,                    // level 22, 455-585
    ITEM_GREATER_MANA_POTION = 6149,            // level 31, 700-900
    ITEM_SUPERIOR_MANA_POTION = 13443,          // level 41, 900-1500
    ITEM_MAJOR_MANA_POTION = 13444,             // level 49, 1350-2250

    // Absorbs 1950-3250 fire (spell 17543). Same category 4 cooldown as the potions above.
    ITEM_GREATER_FIRE_PROTECTION_POTION = 13457, // level 48
};

// Weapon enchants, best first. Fiery Weapon is the one a min-maxing guild puts on everything it
// swings, and it is what this was asked for. Worth being clear that a genuine level twenty weapon
// could not take it: the enchanting recipe requires an item of level thirty or better, and the
// client enforces that when a real enchanter applies it. Writing the id into the item bypasses
// that check, so this is deliberately a step past what a player at this level could buy.
static BotEnchantChoice const s_meleeWeaponEnchants[] =
{
    { 55, ENCHANT_WEAPON_CRUSADER,       "Crusader" },
    { 20, ENCHANT_WEAPON_FIERY,          "Fiery Weapon" },
    { 15, ENCHANT_WEAPON_LESSER_STRIKING, "Lesser Striking" },
    { 5,  ENCHANT_WEAPON_MINOR_STRIKING,  "Minor Striking" },
};

uint32 GetBotWeaponEnchant(uint32 level, bool casterWeapon)
{
    // A caster's weapon is a stat stick, and vanilla has almost nothing for it below the forties.
    // What a caster actually wants on it is an oil, which is a consumable and handled there.
    if (casterWeapon)
        return level >= 15 ? ENCHANT_2H_LESSER_INTELLECT : 0;

    for (auto const& choice : s_meleeWeaponEnchants)
        if (level >= choice.minLevel)
            return choice.enchantId;

    return 0;
}

uint32 GetBotArmorEnchant(uint8 equipmentSlot, uint8 classId, CombatBotRoles role, uint32 level)
{
    // Everything below is a Lesser enchant, and those become available in the middle teens. Under
    // that only the Minor tier exists, and a single point of a stat is not worth the bookkeeping.
    if (level < 15)
        return equipmentSlot == EQUIPMENT_SLOT_BACK ? ENCHANT_CLOAK_MINOR_PROTECTION : 0;

    bool const isCaster = role == ROLE_HEALER ||
                         (role == ROLE_RANGE_DPS && !CombatBotBaseAI::IsMeleeWeaponClass(classId));
    bool const wantsAgility = classId == CLASS_ROGUE || classId == CLASS_HUNTER;

    switch (equipmentSlot)
    {
        case EQUIPMENT_SLOT_CHEST:
            // Stats across the board beat any single one of them, except on a healer, where the
            // extra casts out of twenty more mana are worth more than two of each stat.
            if (isCaster && level < 20)
                return ENCHANT_CHEST_LESSER_MANA;
            return level >= 20 ? ENCHANT_CHEST_LESSER_STATS : ENCHANT_CHEST_MINOR_STATS;

        case EQUIPMENT_SLOT_WRISTS:
            if (isCaster)
                return ENCHANT_BRACER_LESSER_INTELLECT;
            if (role == ROLE_TANK)
                return ENCHANT_BRACER_LESSER_STAMINA;
            // No Lesser Agility exists for bracers, only Minor, so an agility class does better
            // out of the stamina than out of one point of what it actually wants.
            return wantsAgility ? ENCHANT_BRACER_LESSER_STAMINA : ENCHANT_BRACER_LESSER_STRENGTH;

        case EQUIPMENT_SLOT_FEET:
            if (role == ROLE_TANK)
                return ENCHANT_BOOTS_LESSER_STAMINA;
            if (role == ROLE_HEALER)
                return ENCHANT_BOOTS_LESSER_SPIRIT;
            return ENCHANT_BOOTS_LESSER_AGILITY;

        case EQUIPMENT_SLOT_BACK:
            // Armour on the cloak for everyone. Agility is the alternative and is worth less than
            // twenty armour to anything that is not already stacking it.
            return ENCHANT_CLOAK_LESSER_PROTECTION;

        case EQUIPMENT_SLOT_OFFHAND:
            // Only meaningful on a shield, and the caller is responsible for checking that.
            return ENCHANT_SHIELD_LESSER_PROTECTION;
    }

    return 0;
}

uint32 GetBotWeaponStone(uint32 weaponSubclass, uint32 level)
{
    bool bladed;

    switch (weaponSubclass)
    {
        case ITEM_SUBCLASS_WEAPON_AXE:
        case ITEM_SUBCLASS_WEAPON_AXE2:
        case ITEM_SUBCLASS_WEAPON_SWORD:
        case ITEM_SUBCLASS_WEAPON_SWORD2:
        case ITEM_SUBCLASS_WEAPON_DAGGER:
        case ITEM_SUBCLASS_WEAPON_POLEARM:
            bladed = true;
            break;
        case ITEM_SUBCLASS_WEAPON_MACE:
        case ITEM_SUBCLASS_WEAPON_MACE2:
        case ITEM_SUBCLASS_WEAPON_STAFF:
        case ITEM_SUBCLASS_WEAPON_FIST:
            bladed = false;
            break;
        default:
            // Bows, guns, wands and thrown take neither.
            return 0;
    }

    // Despite the name its spell accepts maces, staves and fists as well as blades.
    if (level >= 50)
        return ITEM_ELEMENTAL_SHARPENING_STONE;
    if (level >= 35)
        return bladed ? ITEM_DENSE_SHARPENING_STONE : ITEM_DENSE_WEIGHTSTONE;
    if (level >= 15)
        return bladed ? ITEM_HEAVY_SHARPENING_STONE : ITEM_HEAVY_WEIGHTSTONE;
    if (level >= 5)
        return bladed ? ITEM_COARSE_SHARPENING_STONE : ITEM_COARSE_WEIGHTSTONE;

    return bladed ? ITEM_ROUGH_SHARPENING_STONE : ITEM_ROUGH_WEIGHTSTONE;
}

// The lists below deliberately avoid stacking two things that grant the same stat. A scroll and an
// elixir of strength do not add up in this expansion, the stronger simply wins, so handing a bot
// both wastes one of them and half the time it drinks them in the order that wastes the better.
// Each line carries the level at which a stronger item for the same stat takes over, so the ladders
// below read top to bottom as one bot grows: Ogre's Strength until Giants exists, Defense until
// Greater Defense, and so on. GetBotConsumables returns every line and the caller keeps the ones
// IsForLevel accepts, which is exactly one per stat.
static std::vector<BotConsumableChoice> const s_tankConsumables =
{
    { ITEM_ELIXIR_SUPERIOR_DEFENSE, 43, "Elixir of Superior Defense", false, 0  },
    { ITEM_ELIXIR_GREATER_DEFENSE,  29, "Elixir of Greater Defense",  false, 43 },
    { ITEM_ELIXIR_DEFENSE,          16, "Elixir of Defense",          false, 29 },
    { ITEM_ELIXIR_GIANTS,           38, "Elixir of Giants",           false, 0  },
    { ITEM_ELIXIR_OGRES_STRENGTH,   20, "Elixir of Ogre's Strength",  false, 38 },
    { ITEM_SCROLL_STRENGTH,         10, "Scroll of Strength",         false, 20 },
    { ITEM_ELIXIR_FORTITUDE,        25, "Elixir of Fortitude",        false, 0  },
    { ITEM_SCROLL_STAMINA_IV,       50, "Scroll of Stamina IV",       false, 0  },
    { ITEM_SCROLL_STAMINA_II,       20, "Scroll of Stamina II",       false, 25 },
    { ITEM_ELIXIR_MINOR_FORTITUDE,   2, "Elixir of Minor Fortitude",  false, 20 },
};

static std::vector<BotConsumableChoice> const s_strengthMeleeConsumables =
{
    // Mongoose is agility and crit, a different stat from Giants, and both are drunk.
    { ITEM_ELIXIR_MONGOOSE,       46, "Elixir of the Mongoose",    false, 0  },
    { ITEM_ELIXIR_GIANTS,         38, "Elixir of Giants",          false, 0  },
    { ITEM_ELIXIR_OGRES_STRENGTH, 20, "Elixir of Ogre's Strength", false, 38 },
    { ITEM_SCROLL_STRENGTH,       10, "Scroll of Strength",        false, 20 },
    { ITEM_SCROLL_STAMINA_IV,     50, "Scroll of Stamina IV",      false, 0  },
    { ITEM_SCROLL_STAMINA_II,     20, "Scroll of Stamina II",      false, 50 },
    { ITEM_SCROLL_PROTECTION_IV,  45, "Scroll of Protection IV",   false, 0  },
    { ITEM_SCROLL_PROTECTION_II,  15, "Scroll of Protection II",   false, 45 },
};

static std::vector<BotConsumableChoice> const s_agilityMeleeConsumables =
{
    { ITEM_ELIXIR_MONGOOSE,       46, "Elixir of the Mongoose",   false, 0  },
    { ITEM_ELIXIR_GREATER_AGILITY,38, "Elixir of Greater Agility",false, 46 },
    { ITEM_ELIXIR_LESSER_AGILITY, 18, "Elixir of Lesser Agility", false, 38 },
    { ITEM_SCROLL_AGILITY,        10, "Scroll of Agility",        false, 18 },
    { ITEM_SCROLL_STAMINA_IV,     50, "Scroll of Stamina IV",     false, 0  },
    { ITEM_SCROLL_STAMINA_II,     20, "Scroll of Stamina II",     false, 50 },
    { ITEM_SCROLL_PROTECTION_IV,  45, "Scroll of Protection IV",  false, 0  },
    { ITEM_SCROLL_PROTECTION_II,  15, "Scroll of Protection II",  false, 45 },
};

// Spell-damage elixirs are school specific, so these are set per class in GetBotConsumables rather
// than shared. This is the generic fire-leaning list for anything without its own.
static std::vector<BotConsumableChoice> const s_casterDpsConsumables =
{
    { ITEM_ELIXIR_GREATER_FIREPOWER, 40, "Elixir of Greater Firepower", false, 0  },
    { ITEM_ELIXIR_FIREPOWER,         18, "Elixir of Firepower",         false, 40 },
    { ITEM_SCROLL_INTELLECT_IV,      50, "Scroll of Intellect IV",      false, 0  },
    { ITEM_SCROLL_INTELLECT_II,      20, "Scroll of Intellect II",      false, 50 },
    { ITEM_SCROLL_PROTECTION_IV,     45, "Scroll of Protection IV",     false, 0  },
    { ITEM_SCROLL_PROTECTION_II,     15, "Scroll of Protection II",     false, 45 },
    { ITEM_BRILLIANT_WIZARD_OIL,     45, "Brilliant Wizard Oil",        true,  0  },
    { ITEM_WIZARD_OIL,               40, "Wizard Oil",                  true,  45 },
    { ITEM_LESSER_WIZARD_OIL,        30, "Lesser Wizard Oil",           true,  40 },
    { ITEM_MINOR_WIZARD_OIL,          5, "Minor Wizard Oil",            true,  30 },
};

static std::vector<BotConsumableChoice> const s_mageConsumables =
{
    { ITEM_ELIXIR_GREATER_ARCANE,    47, "Greater Arcane Elixir",       false, 0  },
    { ITEM_ELIXIR_GREATER_FIREPOWER, 40, "Elixir of Greater Firepower", false, 47 },
    { ITEM_ELIXIR_FIREPOWER,         18, "Elixir of Firepower",         false, 40 },
    { ITEM_MAGEBLOOD_POTION,         40, "Mageblood Potion",            false, 0  },
    { ITEM_SCROLL_INTELLECT_IV,      50, "Scroll of Intellect IV",      false, 0  },
    { ITEM_SCROLL_INTELLECT_II,      20, "Scroll of Intellect II",      false, 50 },
    { ITEM_BRILLIANT_WIZARD_OIL,     45, "Brilliant Wizard Oil",        true,  0  },
    { ITEM_WIZARD_OIL,               40, "Wizard Oil",                  true,  45 },
    { ITEM_LESSER_WIZARD_OIL,        30, "Lesser Wizard Oil",           true,  40 },
    { ITEM_MINOR_WIZARD_OIL,          5, "Minor Wizard Oil",            true,  30 },
};

static std::vector<BotConsumableChoice> const s_warlockConsumables =
{
    { ITEM_ELIXIR_GREATER_ARCANE,  47, "Greater Arcane Elixir",   false, 0  },
    { ITEM_ELIXIR_SHADOW_POWER,    40, "Elixir of Shadow Power",  false, 0  },
    { ITEM_MAGEBLOOD_POTION,       40, "Mageblood Potion",        false, 0  },
    { ITEM_SCROLL_INTELLECT_IV,    50, "Scroll of Intellect IV",  false, 0  },
    { ITEM_SCROLL_INTELLECT_II,    20, "Scroll of Intellect II",  false, 50 },
    { ITEM_BRILLIANT_WIZARD_OIL,   45, "Brilliant Wizard Oil",    true,  0  },
    { ITEM_WIZARD_OIL,             40, "Wizard Oil",              true,  45 },
    { ITEM_LESSER_WIZARD_OIL,      30, "Lesser Wizard Oil",       true,  40 },
    { ITEM_MINOR_WIZARD_OIL,        5, "Minor Wizard Oil",        true,  30 },
};

static std::vector<BotConsumableChoice> const s_healerConsumables =
{
    { ITEM_MAGEBLOOD_POTION,     40, "Mageblood Potion",       false, 0  },
    { ITEM_SCROLL_INTELLECT_IV,  50, "Scroll of Intellect IV", false, 0  },
    { ITEM_SCROLL_INTELLECT_II,  20, "Scroll of Intellect II", false, 50 },
    { ITEM_SCROLL_SPIRIT_IV,     45, "Scroll of Spirit IV",    false, 0  },
    { ITEM_SCROLL_SPIRIT_II,     15, "Scroll of Spirit II",    false, 45 },
    { ITEM_SCROLL_PROTECTION_IV, 45, "Scroll of Protection IV",false, 0  },
    { ITEM_SCROLL_PROTECTION_II, 15, "Scroll of Protection II",false, 45 },
    { ITEM_BRILLIANT_MANA_OIL,   45, "Brilliant Mana Oil",     true,  0  },
    { ITEM_LESSER_MANA_OIL,      40, "Lesser Mana Oil",        true,  45 },
    { ITEM_MINOR_MANA_OIL,       20, "Minor Mana Oil",         true,  40 },
};

static std::vector<BotConsumableChoice> const s_noConsumables = {};

// The best potion of each kind the bot is high enough to drink, newest first.
//
// Separate from the consumable list above because these are used on a different schedule and for a
// different reason. A scroll is drunk before the pull and lasts half an hour; a potion is drunk
// because the fight is going badly, and whether to spend it is a decision made with the health and
// mana bars in view. Keeping them out of that list also keeps UseProvisionConsumables, which
// deliberately refuses to run in combat, from drinking the group's emergency mana before the pull.
uint32 GetBotHealthPotion(uint32 level)
{
    if (level >= 45) return ITEM_MAJOR_HEALING_POTION;
    if (level >= 35) return ITEM_SUPERIOR_HEALING_POTION;
    if (level >= 21) return ITEM_GREATER_HEALING_POTION;
    if (level >= 12) return ITEM_HEALING_POTION;
    if (level >= 3)  return ITEM_LESSER_HEALING_POTION;
    return ITEM_MINOR_HEALING_POTION;
}

uint32 GetBotManaPotion(uint32 level)
{
    if (level >= 49) return ITEM_MAJOR_MANA_POTION;
    if (level >= 41) return ITEM_SUPERIOR_MANA_POTION;
    if (level >= 31) return ITEM_GREATER_MANA_POTION;
    if (level >= 22) return ITEM_MANA_POTION;
    if (level >= 14) return ITEM_LESSER_MANA_POTION;
    if (level >= 5)  return ITEM_MINOR_MANA_POTION;
    return 0;
}

uint32 GetBotFireProtectionPotion(uint32 level)
{
    // item_template.required_level for 13457. Below that the item cannot be used.
    return level >= 48 ? ITEM_GREATER_FIRE_PROTECTION_POTION : 0;
}

uint32 GetBotManaRune(uint32 level)
{
    // The rune is a world-drop raid consumable, not something a levelling bot would have. Gate it
    // where the other level-cap provisions start so a mid bot is not handed one it would not own.
    return level >= 50 ? ITEM_DEMONIC_RUNE : 0;
}

uint32 GetBotFlask(uint8 classId, CombatBotRoles role, uint32 level)
{
    // A flask is a raid-night expense and survives death, so it is only worth handing to a bot that
    // is both at the cap and specced into a role where its one stat matters.
    if (level < 60)
        return 0;

    switch (role)
    {
        case ROLE_TANK:
            return ITEM_FLASK_TITANS;
        case ROLE_HEALER:
            return ITEM_FLASK_DISTILLED_WISDOM;
        case ROLE_RANGE_DPS:
            // Only the spell casters gain from the spell-damage flask; a hunter does not.
            if (classId == CLASS_MAGE || classId == CLASS_WARLOCK)
                return ITEM_FLASK_SUPREME_POWER;
            return 0;
        default:
            return 0;
    }
}

std::vector<BotConsumableChoice> const& GetBotConsumables(uint8 classId, CombatBotRoles role, uint32 level)
{
    // Nothing worth carrying before the first elixirs and scrolls exist.
    if (level < 10)
        return s_noConsumables;

    switch (role)
    {
        case ROLE_TANK:
            return s_tankConsumables;

        case ROLE_HEALER:
            return s_healerConsumables;

        case ROLE_MELEE_DPS:
            return (classId == CLASS_ROGUE) ? s_agilityMeleeConsumables
                                            : s_strengthMeleeConsumables;

        case ROLE_RANGE_DPS:
            // A hunter is a physical damage dealer that happens to stand at range, and wants what
            // the rogue wants rather than what the mage wants.
            if (classId == CLASS_HUNTER)
                return s_agilityMeleeConsumables;
            if (classId == CLASS_MAGE)
                return s_mageConsumables;
            if (classId == CLASS_WARLOCK)
                return s_warlockConsumables;
            return s_casterDpsConsumables;

        default:
            break;
    }

    return s_noConsumables;
}

uint32 GetBookTaughtSpell(ItemPrototype const* pProto)
{
    if (!pProto || pProto->Class != ITEM_CLASS_RECIPE || pProto->SubClass != ITEM_SUBCLASS_BOOK)
        return 0;

    for (uint32 i = 0; i < MAX_ITEM_PROTO_SPELLS; ++i)
    {
        if (!pProto->Spells[i].SpellId || pProto->Spells[i].SpellTrigger != ITEM_SPELLTRIGGER_ON_USE)
            continue;

        SpellEntry const* pUse = sSpellMgr.GetSpellEntry(pProto->Spells[i].SpellId);
        if (!pUse)
            return 0;

        for (uint32 e = 0; e < MAX_EFFECT_INDEX; ++e)
            if (pUse->Effect[e] == SPELL_EFFECT_LEARN_SPELL && pUse->EffectTriggerSpell[e])
                return pUse->EffectTriggerSpell[e];

        // An item has one on-use effect, so there is nothing further to look at.
        return 0;
    }

    return 0;
}

uint32 GetBookSpellForBot(Player const* pPlayer, ItemPrototype const* pProto)
{
    uint32 const spellId = GetBookTaughtSpell(pProto);
    if (!spellId || pPlayer->HasSpell(spellId))
        return 0;

    // A higher rank already known makes the book worthless. Ranks do not chain linearly, so this
    // walks everything above rather than comparing rank numbers.
    bool holdsHigher = false;
    auto const check = [pPlayer, &holdsHigher](uint32 higher)
    {
        if (pPlayer->HasSpell(higher))
            holdsHigher = true;
    };
    sSpellMgr.doForHighRanks(spellId, check);
    if (holdsHigher)
        return 0;

    // Class, level, skill and race restrictions are the item's, which is the same test the book
    // would fail for a player trying to read it.
    if (pPlayer->CanUseItem(pProto) != EQUIP_ERR_OK || !pPlayer->IsSpellFitByClassAndRace(spellId))
        return 0;

    return spellId;
}

std::unordered_set<uint32> const& GetVendorBookSpells()
{
    static std::unordered_set<uint32> const s_spells = []()
    {
        std::unordered_set<uint32> spells;
        auto const collect = [&spells](VendorItemData const* pData)
        {
            if (!pData)
                return;

            for (VendorItem const* pItem : pData->m_items)
                if (pItem)
                    if (uint32 const spellId = GetBookTaughtSpell(sObjectMgr.GetItemPrototype(pItem->item)))
                        spells.insert(spellId);
        };

        for (auto const& itr : sObjectMgr.GetCreatureInfoMap())
        {
            CreatureInfo const* cInfo = itr.second.get();
            if (!cInfo || !(cInfo->npc_flags & UNIT_NPC_FLAG_VENDOR))
                continue;

            collect(sObjectMgr.GetNpcVendorItemList(itr.first));
            if (cInfo->vendor_id)
                collect(sObjectMgr.GetNpcVendorTemplateItemList(cInfo->vendor_id));
        }

        return spells;
    }();

    return s_spells;
}

std::unordered_set<uint32> const& GetQuestRewardSpells()
{
    static std::unordered_set<uint32> const s_spells = []()
    {
        std::unordered_set<uint32> spells;
        for (auto const& itr : sObjectMgr.GetQuestTemplates())
        {
            Quest const* pQuest = itr.second.get();
            if (!pQuest)
                continue;

            for (uint32 const rewardId : { pQuest->GetRewSpell(), pQuest->GetRewSpellCast() })
            {
                if (!rewardId)
                    continue;

                spells.insert(rewardId);

                // A reward is usually a "learn" spell and the ability is what it points at.
                if (SpellEntry const* pReward = sSpellMgr.GetSpellEntry(rewardId))
                    for (uint32 e = 0; e < MAX_EFFECT_INDEX; ++e)
                        if (pReward->Effect[e] == SPELL_EFFECT_LEARN_SPELL && pReward->EffectTriggerSpell[e])
                            spells.insert(pReward->EffectTriggerSpell[e]);
            }
        }

        return spells;
    }();

    return s_spells;
}

// Found by following every book item back to the creatures that carry it and asking which maps
// those creatures spawn on, against the world database. Anything that also drops in a raid or
// in the open world (Ahn'Qiraj, Zul'Gurub, the Molten Core) is deliberately absent: those are
// the books the bots are going to roll for.
std::vector<uint32> const& GetFarmedDungeonBooks()
{
    static std::vector<uint32> const s_books =
    {
        17413,  // Codex: Prayer of Fortitude
        17414,  // Codex: Prayer of Fortitude II
        22393,  // Codex: Prayer of Shadow Protection
        17682,  // Book: Gift of the Wild
        17683,  // Book: Gift of the Wild II
        18600,  // Tome of Arcane Brilliance
        22890,  // Tome of Frost Ward V
        22891,  // Grimoire of Shadow Ward IV
        22897,  // Tome of Conjure Food VII
        9214,   // Grimoire of Inferno
        23320,  // Tablet of Flame Shock VI
        24101,  // Book of Ferocious Bite V
        24102,  // Manual of Eviscerate IX
    };

    return s_books;
}

void LearnFarmedDungeonBooks(Player* pPlayer)
{
    for (uint32 const itemId : GetFarmedDungeonBooks())
    {
        ItemPrototype const* pProto = sObjectMgr.GetItemPrototype(itemId);
        if (uint32 const spellId = GetBookSpellForBot(pPlayer, pProto))
            pPlayer->LearnSpell(spellId, false);
    }
}
