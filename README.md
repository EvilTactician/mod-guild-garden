# Guild Garden 0.1.11

<div align="center">

![AzerothCore](https://img.shields.io/badge/AzerothCore-WotLK%203.3.5a-orange)
[![Version](https://img.shields.io/badge/Version-0.1.11-green)](https://github.com/EvilTactician/mod-guild-garden)
[![License](https://img.shields.io/badge/License-MIT-yellow)](LICENSE)

</div>

> **Work in progress.** Not ready for a production server until it is properly released. Expect changes.

An [AzerothCore](https://www.azerothcore.org/) (WotLK 3.3.5a) module that gives every guild with a
guild house a herb garden. Guild members plant seeds in beds of plots, water them and harvest the
grown herbs, trading travel for time and tending without replacing open-world gathering.

## What it does (milestone 1)

- **Beds and plots** at the guild house on GM Island: four beds of four plots, plus a pond bed and a
  shaded bed for later. The first bed comes with the house.
- **Growth you can see**: a seedling, a young plant, a growing plant, then a herb node you gather as usual, with
  the herb's own Herbalism requirement and skill-ups. Crops keep growing while the server is off.
- **Planting**: choose a seed and a short cast plants the whole bed. The menu offers the seed you
  planted last first, and groups seeds by tier once you carry more than 8 kinds.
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

Still to come: splicing seeds into new kinds, fertilisers, sprinklers, Pruning Shears and the
Grafting Knife, Lotus mutations, rare pets and buying beds.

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

## GM commands

| Command | What it does |
|---|---|
| `.garden stage` | Moves every crop in your guild's garden on to its next stage. |
| `.garden grow` | Makes every crop in your guild's garden fully grown. |
| `.garden reset [bed]` | Clears every plot of your guild's garden, or of one bed. |
| `.garden visual <kit>` | Plays a visual kit at the nearest plot, to try other effects. |
| `.garden bed add <2-6>` / `.garden bed remove <2-6>` | Gives your guild a bed, or takes it away (5 is the pond bed, 6 the shaded bed). |
| `.garden plot <id>` | Moves a plot to where you stand. |
| `.garden spawn botanist` / `.garden spawn barrel` | Moves the Botanist or the Rain Barrel to where you stand. |

## Configuration

See `conf/mod_guild_garden.conf.dist`: grow times per tier, watering time and speed, Watering Can
charges, seed chances, guild ranks and progression stages.
