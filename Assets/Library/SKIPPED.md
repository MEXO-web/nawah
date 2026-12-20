# Skipped assets and sources

This file records sources reviewed but excluded from the redistributable library, plus deliberate duplicate or format omissions. Inclusion requires source evidence that permits redistribution of the asset files in a project.

## Sources excluded for license terms

- **Quaternius, current QAL v1.0 terms** ([license](https://quaternius.com/license.html)): the current terms prohibit redistributing the raw asset files, including as part of a bundle. No specific pack-level CC0 grant was found for the reviewed source, so no files from it were copied. Recheck the exact pack terms before considering a later addition.

## Duplicate or out-of-scope files omitted

- **Kenney Animated Characters Retro** ([pack](https://kenney.nl/assets/animated-characters-retro)): SHA-256 checks show all 14 GLB models and animations in the downloaded pack are byte-identical to the corresponding files in Animated Characters Protagonists. The duplicate GLBs were not added. Retro's different standalone skin PNGs were left out of that batch because the included GLB models do not reference them; no binding or ready-to-use character skin setup is claimed.
- **Kenney Nature Kit** ([pack](https://kenney.nl/assets/nature-kit)): only the 329 GLB models were selected. Other model formats and the pack's additional PNG files were omitted because this batch selected one model format; the included GLBs have no external image references.
- **Kenney Survival Kit, City Kits, and Road Block Kit** ([Survival Kit](https://kenney.nl/assets/survival-kit), [Commercial](https://kenney.nl/assets/city-kit-commercial), [Industrial](https://kenney.nl/assets/city-kit-industrial), [Suburban](https://kenney.nl/assets/city-kit-suburban), [Road Block Kit](https://kenney.nl/assets/road-block-kit)): the library keeps one GLB model format, required shared color maps, and supplied alternate color-map textures. FBX/OBJ alternatives, conversion materials, previews, and other archive extras were not copied because the selected GLBs do not need them.
- **Kenney Racing Kit** ([pack](https://kenney.nl/assets/racing-kit)): only the 112 GLB models were selected. The archive's DAE, FBX, OBJ and STL alternatives and its additional PNG view images were not copied. Eleven GLBs contain image data internally; no model has an external image dependency.
- Kenney archive previews, sample images, source SVG skin art and other unselected archive extras were not copied. The Survivors pack's FBX model, FBX animation clips, and PNG skin textures are retained separately; the textures are not claimed to be linked to the FBX model.


## Realistic vegetation, ground and paving pass

- **Poly Haven Fir Tree 01** ([asset page](https://polyhaven.com/a/fir_tree_01)) was reviewed but not copied because its current 2K FBX mesh file is 249,298,460 bytes and its glTF buffer is 478,462,204 bytes, both above the 90 MB per-file cap. Smaller green broadleaf models were selected instead.
- **Poly Haven Jacaranda Tree** ([asset page](https://polyhaven.com/a/jacaranda_tree)) was not selected because it is a blossom tree rather than an ordinary green roadside tree.
- **Water ripple normals:** the current Poly Haven texture search and ambientCG Material API search did not return a dedicated tiling water-ripple normal set. Foam maps and wet soil are different surfaces, so none were relabeled as water. The current main branch now generates a tiling normal map from directional waves in the engine water shader. Source queries: https://api.polyhaven.com/search?q=water&t=textures and https://ambientCG.com/api/v2/full_json?q=water&type=Material&limit=100&sort=Popular.
- The current main branch already contains generated kerb/pavement geometry in `scenes/street/kerb-pavement-20.glb`; this batch adds realistic stone/pavement material sets and does not duplicate the geometry.

## Realistic street-prop pass

- Poly Haven Wet Floor Sign 01 and Standing Chalkboard 01 were previewed but not included: one is an indoor safety sign and the other is a shop chalkboard, not road signage. The scoped batch contains curbside furniture, barriers, bins, lamps, planters and crates instead.


## American street surface pass

- **Stone Pavers** ([asset page](https://polyhaven.com/a/stone_pavers)) and **Pavement 01** ([asset page](https://polyhaven.com/a/pavement_01)) were previewed from existing library entries. In the street-scale engine comparison they read as block/paver surfaces, so they were not used for the poured-concrete sidewalk and were not duplicated.
- **Concrete Pavement 02** ([asset page](https://polyhaven.com/a/concrete_pavement_02)) and **Concrete Pavement 03** ([asset page](https://polyhaven.com/a/concrete_pavement_03)) showed rectilinear concrete-block patterns in the real-scale previews, not the continuous poured sidewalk surface wanted here.
- **Rough Concrete** ([asset page](https://polyhaven.com/a/rough_concrete)) was tested as a plainer grey sidewalk candidate. It is smoother but reads like coarse plaster rather than a poured sidewalk. Its 4K map set is 349,154,003 bytes; replacing the 52,597,244-byte Concrete Floor 01 set with it would raise the current library to about 2.174 GB, above the 2 GB cap. The 2K set is smaller, but the preview still reads plaster-like, so neither resolution was selected.
- **Clean Asphalt** ([asset page](https://polyhaven.com/a/clean_asphalt)), **Asphalt 01** ([asset page](https://polyhaven.com/a/asphalt_01)), and **Road Damaged Clean** ([asset page](https://polyhaven.com/a/road_damaged_clean)) were too flat in the preview; **Worn Asphalt** ([asset page](https://polyhaven.com/a/worn_asphalt)) was too warm and debris-heavy. Asphalt 02 was selected for the more natural aggregate and crack variation, and passed the 2048 focused repeat-seam render with no visible boundary.
- **Beige Wall 001** ([asset page](https://polyhaven.com/a/beige_wall_001)) was too smooth, and **Worn Brick Wall** ([asset page](https://polyhaven.com/a/worn_brick_wall)) was too pale for the chosen frontage palette; its 4K normal file also approached the project's individual-file ceiling.
