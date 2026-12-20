# Asset Licenses

The library currently contains 1,184 curated entries and 1,432 unique payload files (1,877,320,943 bytes, about 1790.35 MiB). License counts: CC0 1,184; CC-BY 0. The manifest records each item's source, author, license evidence, map/model files, size, and SHA-256. Shared dependencies are listed once and referenced by path.

All included assets are under CC0 1.0 Universal. Exact per-item sources and evidence are in [`Assets/Library/manifest.json`](Assets/Library/manifest.json). No CC-BY assets are included.

## CC0 1.0 Universal

Canonical license: [Creative Commons CC0 1.0 Universal](https://creativecommons.org/publicdomain/zero/1.0/). CC0 permits copying, modifying, distributing, and commercial use without asking permission or paying a fee. Attribution is not required.

### Poly Haven

Poly Haven states that all its HDRIs, textures, and models are CC0 and may be redistributed.

Source license: https://polyhaven.com/license

- Modern Evening Street
- Urban Street 01
- Urban Street 02
- Pavement 01 (4K PBR maps)
- Stone Pavers (4K PBR maps)
- Bark Brown 01 (2K bark maps)
- Tree Small 02, Island Tree 02, and Pachira Aquatica 01, with separately listed leaf/branch/bark material map sets
- Grass Medium 01 model and its PBR maps

- Metal Trash Can, Fire Hydrant, Modular Street Seating, and Concrete Road Barrier 02 (2K glTF models with separately listed material maps)
- Exterior Aircon Unit, Industrial Wall Lamp, Rollershutter Door, Rollershutter Window 01, and Modular Metal Gutter (2K glTF storefront parts with separately listed material maps; the source models contain component or surface variants)
- Street Lamp 01 and Street Lamp 02 (2K glTF models with separately listed material maps)
- Planter Box 01, Potted Plant 01, and Shrub 02 (2K glTF models with separately listed material maps)
- Wooden Crate 01 and Plastic Crate 03 (2K glTF models with separately listed material maps)
- Red Brick, Dark Brick Wall, Blue Plaster Wall, Painted Plaster Wall, Concrete Wall 008, Concrete Floor 01, and Asphalt 02 (4K PBR map sets); Corrugated Iron 02 (2K PBR map set). Authored tile dimensions are recorded in the manifest.
### ambientCG

The official license documentation states that downloadable assets are under CC0 1.0 Universal and may be included as raw files in a game. Where an individual artist was not identified on the source page, the manifest records ambientCG as the publisher rather than inventing an author.

Source license: https://docs.ambientcg.com/license/

- Asphalt 022
- Asphalt 025 C
- Bricks 101
- Concrete 040
- Facade 025 A
- Sheet Metal 002
- Plaster 001
- Foam 003
- Ground 083
- Grass 004 and Grass 005
- Ground 048, Ground 054, and Ground 080
- Gravel 042 and Gravel 043

### Kenney

The archive licenses for each selected pack say CC0 and link to CC0 1.0 Universal. Selected official pack pages:

- Car Kit: https://kenney.nl/assets/car-kit
- City Kit Roads: https://kenney.nl/assets/city-kit-roads
- City Kit Commercial: https://kenney.nl/assets/city-kit-commercial
- City Kit Industrial: https://kenney.nl/assets/city-kit-industrial
- City Kit Suburban: https://kenney.nl/assets/city-kit-suburban
- Road Block Kit: https://kenney.nl/assets/road-block-kit
- Racing Kit: https://kenney.nl/assets/racing-kit
- Survival Kit: https://kenney.nl/assets/survival-kit
- Animated Characters Protagonists: https://kenney.nl/assets/animated-characters-protagonists
- Animated Characters Survivors: https://kenney.nl/assets/animated-characters-survivors
- Mini Characters: https://kenney.nl/assets/mini-characters
- Blaster Kit: https://kenney.nl/assets/blaster-kit
- Nature Kit: https://kenney.nl/assets/nature-kit

Mini Characters, Blaster Kit, the city kits, Survival Kit and Road Block Kit use shared `Textures/colormap.png` images, retained at the relative paths expected by their GLBs and listed once per pack. Where supplied, alternate color-map PNGs are included as separate materials, not automatically assigned to the models. Racing Kit contributes 112 GLB models; the current official pack page lists 110 assets, so the manifest follows the downloaded archive's GLB file count. Nature Kit contributes 329 GLB models; its selected GLBs have no external image references, and alternate model formats were omitted. Survivors is FBX-only: the model and animation clips are separate, along with the supplied PNG skin textures. Those skin PNGs are not bound to the model in this library. See the manifest notes for those entries.
