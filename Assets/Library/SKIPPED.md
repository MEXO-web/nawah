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
