# American street surface handoff

These surface sets are library assets for the existing dressed street. This batch adds materials only; it does not add, replace, or upgrade street props. The manifest retains all downloaded source maps and each authored tile size in metres.

| Surface | Source set | Authored size per tile | Library source | Runtime target |
|---|---|---:|---:|---:|
| Red brick facade | Red Brick | 1.40 × 1.40 m | 4K | 2048 |
| Older/darker brick facade | Dark Brick Wall | 1.05 × 1.05 m | 4K | 2048 |
| Painted facade, blue | Blue Plaster Wall | 2.00 × 2.00 m | 4K | 2048 |
| Painted facade, alternate color | Painted Plaster Wall | 2.00 × 2.00 m | 4K | 2048 |
| Rough concrete frontage/plinth | Concrete Wall 008 | 2.71 × 2.71 m | 4K | 1024 |
| Sidewalk slab surface (library candidate, currently unused) | Concrete Floor 01 | 2.00 × 2.00 m | 4K | 2048 if assigned |
| Road asphalt | Asphalt 02 | 3.00 × 3.00 m | 4K | 2048 |
| Shutter/fire-escape metal | Corrugated Iron 02 | 2.70 × 2.70 m | 2K | 1024 |

## Runtime loading policy

- Keep every source map at its downloaded resolution in the library. Do not rewrite or downsample the library master files.
- On the hero frontage and pavement, load brick, plaster, sidewalk, and asphalt maps at 2048. Load other sets, including the concrete wall and metal, at 1024. Do not ship at 512.
- Generate/use mipmaps so distant materials cost less than near materials. If the budget is exceeded, reduce the smallest contributors first rather than reducing hero surfaces first.
- All selected normal maps are Poly Haven `nor_gl` maps, using OpenGL tangent-space convention (+Y). Do not invert the green channel as if these were DirectX normal maps.
- Important implementation requirement: the current scene parser exposes only one scene-wide `texture.maxSize` cap, and `scenes/street-real.nawah` is still set to 512. A single cap cannot express 2048 on the frontage and pavement but 1024 elsewhere; add per-material or per-asset caps (or separate capped load paths). Mipmaps are required so distant surfaces cost less and the budget remains affordable. Do not ship at 512: that is why the current surfaces look flat. Keep the 4K library masters unchanged.

## Sidewalk geometry

Concrete Floor 01 is a continuous granular poured-concrete surface, not a tile-patterned paver mesh. The current main branch provides transverse sidewalk joints every 1.5 m in `scenes/street/kerb-pavement-20.glb`, plus a longitudinal groove at local x=1.20 m from the road-edge origin. With the 0.16 m kerb face, this is about 1.04 m inward from the inside kerb edge. This wide border strip is intentional and should not be moved or duplicated. The generator cools the pavement tint towards grey-blue. The joint overlay used in the earlier candidate crop was only a visual preview. The current main scene has production joint geometry in `scenes/street/kerb-pavement-20.glb`.\n\nThe main sidewalk still uses the existing Concrete040 placeholder, which read as cooler and less olive than Concrete Floor 01 in the latest crop. Concrete Floor 01 remains in the library but is not assigned to the sidewalk. A standalone 2048 render with a near-neutral base-color factor of [0.85, 0.90, 1.00] still looked warm/sandy; the stronger tint darkened it too much. Keep the current placeholder unless a later visual pass finds a better use for Concrete Floor 01.

## Validation status

The earlier eye-height single-frontage comparison at 2048 texture max size succeeded for both existing and new material scenes with zero skipped models. A current-main crop with the updated sidewalk and one frontage also succeeded at 2048 with six models and zero skips; the full-block render was OOM-killed at 2048, so use a one-facade-plus-pavement crop for material checks. Asphalt 02 passed the focused repeat-seam check: a 2×2 render of its 3.00 m tile at 2048 showed no abrupt boundary; the nearby crack is irregular and offset from the seam. A plainer Rough Concrete candidate was tested but not selected; see `SKIPPED.md`. The scene still declares `texture.maxSize 512`, so it does not meet the stated runtime target yet.
