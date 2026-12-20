# Asset Licenses

This library contains 1,108 curated entries and 1,146 unique payload files (135,488,757 bytes, about 129.21 MiB). The manifest records each entry's category, format, size, source, author, license evidence, payload path, and SHA-256. Shared texture dependencies are listed once and referenced by path. Deliberate exclusions and the reasons for them are recorded in [`Assets/Library/SKIPPED.md`](Assets/Library/SKIPPED.md).

All included assets are under Creative Commons Zero (CC0) 1.0 Universal. The exact per-item source and evidence are in [`Assets/Library/manifest.json`](Assets/Library/manifest.json). The downloaded Kenney `License.txt` files state CC0 and link to CC0 1.0 Universal. The official pack pages also identify the selected packs as CC0. Kenney says credit is optional.

## CC0 1.0 Universal

Canonical license: [Creative Commons CC0 1.0 Universal](https://creativecommons.org/publicdomain/zero/1.0/). CC0 permits copying, modifying, distributing, and commercial use without asking permission or paying a fee. Attribution is not required.

### Poly Haven

Poly Haven states that all its HDRIs, textures, and models are CC0 and may be redistributed.

Source license: https://polyhaven.com/license

- Modern Evening Street
- Urban Street 01
- Urban Street 02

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
