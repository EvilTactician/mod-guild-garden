# Guild Garden 1.0.1

<div align="center">

![AzerothCore](https://img.shields.io/badge/AzerothCore-WotLK%203.3.5a-orange)
[![Version](https://img.shields.io/badge/Version-1.0.1-green)](https://github.com/EvilTactician/mod-guild-garden)
[![License](https://img.shields.io/badge/License-MIT-yellow)](LICENSE)

</div>

An [AzerothCore](https://www.azerothcore.org/) (WotLK 3.3.5a) module that gives every guild with a
guild house a herb garden. Guild members plant seeds in beds of plots, water them and harvest the
grown herbs, trading travel for time and tending without replacing open-world gathering.

## What it does

- **Beds and plots** at the guild house on GM Island: five beds of four plots, plus a pond bed and a
  shaded bed of two. A guild buys its beds from the Guild Botanist: beds 1 to 5 in order (50g to
  1,000g), the pond bed once it has bed 2 and the shaded bed once it has bed 3.
- **Growth you can see**: a seedling, a young plant, a growing plant, then a herb node you gather as usual, with
  the herb's own Herbalism requirement and skill-ups. Crops keep growing while the server is off.
- **Planting**: choose a seed and a short cast plants the whole bed. The menu offers the seed you
  planted last first, and groups seeds by tier, with each tier's Herbalism range, once you carry more than 8 kinds.
- **Watering**: a short cast waters one bed or the whole garden until each plant reaches its next
  stage, so a crop needs at most three waterings, and watered crops grow 1.5x as fast. Watering uses the Guild Watering Can's charges first, then Refreshing Spring Water.
  The can is refilled at the Rain Barrel beside the garden.
- **The Guild Botanist** sells the Guild Watering Can and the starter seeds (Peacebloom, Silverleaf,
  Earthroot).
- **Seeds**: gathering any herb in the world has a 10% chance to give its seed, and a garden harvest
  gives one back 35% of the time.
- **Progression**: with [mod-individual-progression](https://github.com/Grimfeather/mod-individual-progression),
  Outland and Northrend crops need the matching stage to plant and harvest. Planting also needs the
  Herbalism skill to harvest the crop.
- **Guild ranks**: the lowest rank allowed to plant, to water and to harvest is set in the `.conf`.
- Crops belong to the guild, not to whoever planted them.
- A guild that disbands loses its garden. Selling the guild house only puts it to sleep: it
  comes back if the guild buys a house again.

- **Splicing**: the Guild Botanist sells Botanist's Notes for Seed Splicing (a Herbalism recipe
  window, like Mining's Smelting) and the first recipe, Mageroyal. Each splice takes two seeds of one
  herb, one of the next and a Garden Sap, and makes two seeds one step up the chart. Outland and
  Northrend start with bridge recipes that also take a Mote of Life or Crystallized Life.
- **Discovery**: every splice has a 15% chance to teach the next recipe on the chart and 5% for the
  one after; after 8 splices without a discovery the next one always finds one. Recipes from an
  expansion the player hasn't reached are never discovered or spliced.
- **Garden Sap** comes from 25% of garden harvests. Carrying a **Grafting Knife** (Blacksmithing
  200, plans from the Botanist) gives it back 15% of the time.

- **Fertiliser**: Alchemists make Compost and three Mulches (recipes from the Botanist), four at a
  time. "Fertilise this bed" feeds each seedling or young plant in the bed once. Compost gives half
  again the harvest and a 55% chance of a seed back; Mulch twice the harvest and 75%. Each Mulch also
  covers earlier expansions: classic Mulch feeds classic crops only, Outland Mulch classic and
  Outland, Northrend Mulch everything. Fertilised crops grow bigger.
- **Lotus mutations**: a top classic crop can mature as a Black Lotus, an Outland crop as a Fel Lotus
  and a Northrend crop as a Frost Lotus: 1.5%, plus 3% with Mulch and 0.5% per watering. The guild is
  told when one blooms, and it gives the Lotus as well as the crop's herbs.
- **Rare pets**: a harvest can give a companion pet the harvester doesn't have yet, which one
  depending on the bed: one plot in 2000 for normal beds, one in 400 for the pond and shaded beds,
  which have only two plots each.

- **Sprinklers**: Engineers make Bronze, Thorium, Fel Iron and Cobalt Sprinklers, which keep one bed
  watered for 1, 3, 5 or 7 days. "Install a sprinkler" puts one at a bed (a new one replaces a
  running one), and a valve with a misting pipe stands at the bed's first plot while it runs. The
  pond bed needs no water: its plots are always wet.
- **Pruning Shears**: Blacksmiths make Pruning Shears (+5% chance of a seed back), Fel Iron (+10%)
  and Saronite (+15%). Only the best pair in your bags counts.
- **Progression**: with mod-individual-progression, the Botanist only sells Outland and Northrend
  recipes once you have reached them, and they can't be learned before then.
- **The plot menu** keeps to one line per action: an action with several choices (seeds,
  fertilisers, sprinklers) opens its own page.
- **Reagent bank**: with [mod-reagent-bank-account](https://github.com/EvilTactician/mod-reagent-bank-account)
  installed, planting, fertilising and installing sprinklers also use what you keep in the bank
  (your bags first). Its Gardening category holds the garden's seeds and goods, and its addon
  pauses auto-deposit at the guild house.
- **Retail Professions**: with [wow-mod-retail-professions](https://github.com/EvilTactician/wow-mod-retail-professions)
  installed, its Herbalism window lists the splicing recipes you haven't found yet and which
  recipes can discover them, and its Equipment tab has a Gardening card where the Watering Can,
  Pruning Shears and Grafting Knife count as if they were in your bags.
- **AH bot**: with [wow-mod-ah-bot-plus](https://github.com/EvilTactician/wow-mod-ah-bot-plus)
  installed, the bot prices a seed at a share of the herb it grows (20% by default, set in its
  `.conf`) and never lists garden items itself, so the garden's goods come from players.

## Screenshots

<img width="1831" height="1214" alt="The guild garden" src="screenshots/garden.png" />
<details>
<summary>Click for more screenshots</summary>
  <img width="1145" height="954" alt="Seed Splicing in Retail Professions" src="screenshots/splicing.png" />
  <img width="1149" height="958" alt="The Gardening card" src="screenshots/gardening-card.png" />
  <img width="735" height="851" alt="Planting a bed" src="screenshots/plant-menu.png" /><img width="536" height="772" alt="The Guild Botanist" src="screenshots/botanist.png" />

</details>

## Requirements

- [mod-guildhouse](https://github.com/EvilTactician/mod-guildhouse): the guild house, its location and phase.
- The client patch (below).

## Installation

```
cd azerothcore-wotlk/modules
git clone https://github.com/EvilTactician/mod-guild-garden.git
```

Re-run CMake, rebuild, and copy `conf/mod_guild_garden.conf.dist` next to your `worldserver.conf`.
The SQL under `data/sql` is applied by the core's database updater.

### Client patch

The garden's spells and items need a client patch. A patch MPQ replaces whole files, so it is built
from the newest `Spell.dbc` and `Item.dbc` your clients already load from your custom patches. Give
every custom patch, oldest first:

```
python3 tools/build_patch.py --mpq patch-enUS-4.MPQ --mpq patch-enUS-5.MPQ --out patch-enUS-7.MPQ
```

Put the new patch in each client's `Data/enUS` folder, named so it loads after your other custom
patches. Packing needs [StormLib](https://github.com/ladislav-zezula/StormLib); point `STORMLIB` at
`libstorm`.

Some client mods also carry a `Spell.dbc` in a patch in `Data/` (Project Reforged's `patch-P`, for
example). A patch in `Data/` loads after those in `Data/enUS`, so it replaces the garden's spells
whole. Merge the two instead: start from the garden's `Spell.dbc`, copy over only the fields the
mod changes from the original (Reforged changes the visual of 37 spells and nothing else), and put
the result in a `Data/` patch that sorts after the mod's (`patch-Z`, say). Rebuild it whenever
either side changes.

## GM commands

| Command | What it does |
|---|---|
| `.garden stage` | Moves every crop in your guild's garden on to its next stage. |
| `.garden grow` | Makes every crop in your guild's garden fully grown. |
| `.garden reset [bed]` | Clears every plot of your guild's garden, or of one bed. |
| `.garden visual <kit>` | Plays a visual kit at the nearest plot, to try other effects. |
| `.garden bed add <1-7>` / `.garden bed remove <1-7>` | Gives your guild a bed, or takes it away (6 is the pond bed, 7 the shaded bed). |
| `.garden sprinkler reload` | Rereads `guild_garden_sprinkler_part` (where each part of a sprinkler sits) and rebuilds running sprinklers. |
| `.garden plot <id>` | Moves a plot to where you stand. |
| `.garden spawn botanist` / `.garden spawn barrel` | Moves the Botanist or the Rain Barrel to where you stand. |

## Configuration

See `conf/mod_guild_garden.conf.dist`: grow times per tier, watering time and speed, Watering Can
charges, seed chances, guild ranks (Officers and up by default), progression stages, Lotus chances
and the rare pet chance.
