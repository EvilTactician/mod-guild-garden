#include "GuildGardenApi.h"
#include "GuildGarden.h"
#include "Config.h"
#include "DatabaseEnv.h"
#include "QueryResult.h"

// Read straight from the database and config, so it answers whichever module starts first.
namespace GuildGardenApi
{
    std::vector<Tool> Tools()
    {
        return {
            { GuildGarden::ITEM_WATERING_CAN, 0 },
            { 952011, 1 }, { 952012, 1 }, { 952013, 1 }, // Pruning Shears, Fel Iron, Saronite
            { GuildGarden::ITEM_GRAFTING_KNIFE, 2 },
        };
    }

    std::vector<Discovery> Discoveries()
    {
        float next = sConfigMgr->GetOption<float>("GuildGarden.Discovery.Next", 15.0f, false);
        float after = sConfigMgr->GetOption<float>("GuildGarden.Discovery.After", 5.0f, false);

        std::vector<uint32> chart;
        if (QueryResult result = WorldDatabase.Query("SELECT `spell` FROM `guild_garden_splice` ORDER BY `step`"))
        {
            do
            {
                chart.push_back(result->Fetch()[0].Get<uint32>());
            } while (result->NextRow());
        }

        std::vector<Discovery> out;
        for (size_t i = 1; i < chart.size(); ++i)
        {
            if (next > 0.0f)
                out.push_back({ chart[i], chart[i - 1], next });
            if (i >= 2 && after > 0.0f)
                out.push_back({ chart[i], chart[i - 2], after });
        }
        return out;
    }

    uint32 GraftingKnife()
    {
        return GuildGarden::ITEM_GRAFTING_KNIFE;
    }

    uint32 GardenSap()
    {
        return GuildGarden::ITEM_GARDEN_SAP;
    }

    float SapSaveChance()
    {
        return sConfigMgr->GetOption<float>("GuildGarden.GraftingKnifeChance", 15.0f, false);
    }

    std::vector<SeedHerb> Seeds()
    {
        std::vector<SeedHerb> out;
        if (QueryResult result = WorldDatabase.Query("SELECT `seed`, `herb` FROM `guild_garden_herb`"))
        {
            do
            {
                Field* fields = result->Fetch();
                out.push_back({ fields[0].Get<uint32>(), fields[1].Get<uint32>() });
            } while (result->NextRow());
        }
        return out;
    }

    bool IsGardenItem(uint32 item)
    {
        return item >= 952000 && item <= 952199;
    }
}
