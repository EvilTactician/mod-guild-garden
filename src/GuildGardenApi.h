#ifndef MOD_GUILD_GARDEN_API_H
#define MOD_GUILD_GARDEN_API_H

#include "Define.h"
#include <vector>

// For other modules (mod-retail-professions, mod-ah-bot-plus). Include it with __has_include("GuildGardenApi.h")
// so they still build without the guild garden.
namespace GuildGardenApi
{
    // The garden's tools, for a Gardening card of profession equipment: slot 0 is the tool
    // (the Watering Can), 1 and 2 the accessories (Pruning Shears, the Grafting Knife).
    struct Tool
    {
        uint32 item;
        uint8 slot;
    };
    std::vector<Tool> Tools();

    // Which splicing recipe can discover which, and the chance in percent, as the garden rolls
    // them: each recipe can teach the next one on the chart and the one after it.
    struct Discovery
    {
        uint32 spell;     // the recipe discovered
        uint32 fromSpell; // the recipe being made
        float chance;
    };
    std::vector<Discovery> Discoveries();

    // The Grafting Knife and its chance, in percent, to save the Garden Sap of a splice.
    uint32 GraftingKnife();
    uint32 GardenSap();
    float SapSaveChance();

    // Each seed and the herb it grows, for pricing a seed from its herb (mod-ah-bot-plus).
    struct SeedHerb
    {
        uint32 seed;
        uint32 herb;
    };
    std::vector<SeedHerb> Seeds();

    // Items of the garden (seeds, Garden Sap, tools, fertilisers, sprinklers, recipes): an
    // auction house bot leaves them for players to supply.
    bool IsGardenItem(uint32 item);
}

#endif // MOD_GUILD_GARDEN_API_H
