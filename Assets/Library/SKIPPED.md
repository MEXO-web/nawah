# Skipped assets and sources

This file records sources reviewed but excluded from the redistributable library, plus deliberate duplicate omissions. Inclusion requires source evidence that permits redistribution of the asset files in a project.

## Sources excluded for license terms

- **Quaternius, current QAL v1.0 terms** ([license](https://quaternius.com/license.html)): the current terms prohibit redistributing the raw asset files, including as part of a bundle. No specific pack-level CC0 grant was found for the reviewed source, so no files from it were copied. Recheck the exact pack terms before considering a later addition.

## Duplicate or out-of-scope files omitted

- **Kenney Animated Characters Retro** ([pack](https://kenney.nl/assets/animated-characters-retro)): SHA-256 checks show all 14 GLB models and animations in the downloaded pack are byte-identical to the corresponding files in Animated Characters Protagonists. The duplicate GLBs were not added. Retro's different standalone skin PNGs were also left out of this batch because the included GLB models do not reference them; no binding or ready-to-use character skin setup is claimed.
- Kenney archive previews, sample images, source SVG skin art, FBX/OBJ alternatives for packs where the GLB version was selected, and other archive extras were not copied. They are not needed by the selected library entries. The Survivors pack's FBX model, FBX animation clips, and PNG skin textures are retained separately; the textures are not claimed to be linked to the FBX model.
