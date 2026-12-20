# American street surface handoff

These surface sets are library assets for the existing dressed street. This batch adds materials only; it does not add, replace, or upgrade street props. The manifest retains all downloaded source maps and each authored tile size in metres.

| Surface | Source set | Authored size per tile | Library source | Runtime target |
|---|---|---:|---:|---:|
| Red brick facade | Red Brick | 1.40 × 1.40 m | 4K | 2048 |
| Older/darker brick facade | Dark Brick Wall | 1.05 × 1.05 m | 4K | 2048 |
| Painted facade, blue | Blue Plaster Wall | 2.00 × 2.00 m | 4K | 2048 |
| Painted facade, alternate color | Painted Plaster Wall | 2.00 × 2.00 m | 4K | 2048 |
| Rough concrete frontage/plinth | Concrete Wall 008 | 2.71 × 2.71 m | 4K | 1024 |
| Sidewalk slab surface | Concrete Floor 01 | 2.00 × 2.00 m | 4K | 2048 |
| Road asphalt | Asphalt 02 | 3.00 × 3.00 m | 4K | 2048 |
| Shutter/fire-escape metal | Corrugated Iron 02 | 2.70 × 2.70 m | 2K | 1024 |

## Runtime loading policy

- Keep every source map at its downloaded resolution in the library. Do not rewrite or downsample the library master files.
- On the hero frontage and pavement, load brick, plaster, sidewalk, and asphalt maps at 2048. Load other sets, including the concrete wall and metal, at 1024. Do not ship at 512.
- Generate/use mipmaps so distant materials cost less than near materials. If the budget is exceeded, reduce the smallest contributors first rather than reducing hero surfaces first.
- All selected normal maps are Poly Haven `nor_gl` maps, using OpenGL tangent-space convention (+Y). Do not invert the green channel as if these were DirectX normal maps.
- Important implementation detail: the current scene parser exposes `texture.maxSize` as one scene-wide cap, not a per-material cap. It cannot express the 2048/1024 split by itself. Add per-material/asset caps or load the materials through separate capped paths before claiming the differentiated policy is active.

## Sidewalk geometry

Concrete Floor 01 is a continuous granular poured-concrete surface, not a tile-patterned paver mesh. Add sidewalk expansion joints every 1.5 m along the sidewalk length. Add a narrow scored longitudinal border approximately 0.25 m inward from the kerb. Keep the concrete joint material subtle, darker/cooler than the slab rather than bright white. The crop preview included a geometry overlay as a visual check; that preview mesh is not a production replacement for the street's sidewalk geometry.

## Validation status

The eye-height single-frontage comparison at 2048 texture max size succeeded for both existing and new material scenes with zero skipped models. The full-block render was OOM-killed at 2048, so use a one-facade-plus-pavement crop for material checks. Asphalt 02 has not yet passed a focused tile-repeat seam check. Concrete Floor 01's cooler-grey tint and a plainer grey sibling check are also pending; the current comparison uses the untinted source map.
