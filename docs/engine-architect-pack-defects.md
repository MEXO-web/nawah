# Engine Architect Pack - defects found while integrating it

Every line number is from the delivered document (`engine-architect-pro.js`, 542
lines). "In our scene" means the street scene in this repo, run through
`tools/run-audit.mjs`. Nothing here is a style opinion: each row has the code
that does it and a number or a frame that shows it.

---

## 1. It fails open: no data reads as a clean scene
**`constructor`, line 83-91** - every provider defaults to a function that
returns nothing:
```js
getRoads: providers.getRoads || (() => []),
sampleGroundY: providers.sampleGroundY || ((x, z) => 0),
```
**`auditScene`, lines 195-200** - `summary.total` is the sum of findings, so
with no providers it is 0, and 0 is what a clean scene returns.
**In our scene:** wiring the class with no providers prints
`total: 0` - indistinguishable from a scene with no defects.
**Fix:** count what each provider returned. A category with an empty list is
`no_data`, and the run is never reported clean while any category is `no_data`.

## 2. `sampleGroundY` defaults to 0, not to unknown
**Line 89:** `((x, z) => 0)`. A scene whose ground is at y 1.45 has every object
reported as floating by 1.45 m, with no hint that the provider was never wired.
**In our scene:** the buildings sit at y 1.2 on ground at 1.40. With the default
provider every one of the ten buildings is `building_floating_or_sunk` by 1.2 m
instead of the true 0.20 m.
**Fix:** default to `null` and report `ground_unknown` instead of a distance.

## 3. Box intersection against whole models, so one big mesh poisons everything
**Lines 141-142, 158-159, 168, 175** - every test is
`box.intersectsBox(this._box(other))`, and `_box` (line 498) is
`THREE.Box3().setFromObject(obj)` - the axis-aligned box of the whole object.
**In our scene:** the road model carries a `GENERIC_SIDEWALKS` material whose
box is x -51.5..135.5, z -170.6..181 - the entire map. Every node in the scene
"intersects a sidewalk". Of the 20 findings the audit produced, 16 rested on
that one box; 4 were real.
**Fix:** intersect against the mesh's own parts, not the model's box, and mark
any finding that rests on a box spanning more than the area of interest as
unconfirmed rather than as an error.

## 4. `fixGrass` hides the overlap instead of fixing it
**Lines 278-282:**
```js
if (hitsObstacle) { g.position.y -= 0.3; ... }
```
Lowering the grass does not remove the overlap; it buries it. It also shows as
short grass, and the vertices are now below the surface the player walks on.
**In our scene:** the grass field overlaps the road; sinking it 0.3 m leaves the
same intersection in x/z and moves the field under the pavement.
**Fix:** scale the grass about its centre until its box clears the obstacles -
no translation, no clipping (clipping changes the UVs and the grass reads cut).

## 5. `fixVehicles` drops cars onto whatever is underneath
**Lines 340-352** - it sets `v.position.y += groundY - box.min.y` and stops.
A car parked on grass is "fixed" by lowering it onto the grass.
**In our scene:** the three cars that are off the asphalt are reported and
"fixed" without ever asking whether they are over a road.
**Fix:** a vehicle that overlaps no road at all is a finding, and the fix is to
project it to the nearest lane, not to drop it.

## 6. `fixBuildings` can walk a building into another building
**Lines 300-316** - it rounds to a 1 m grid, snaps y to the ground, then nudges
`2 m` along `Math.sign` when it touches a sidewalk, and re-checks nothing.
**In our scene:** the ten buildings are already on the 1 m grid; the nudge would
move each one 2 m toward the road, into the pavement it was trying to leave.
**Fix:** search the nearest free cell in both axes, bounded, and reject a move
that creates a new intersection.

## 7. The snapshot cannot undo the fixes that change geometry
**Lines 205-221** - `takeSnapshot` stores `position`, `rotation`, `scale` only.
`clipGrassToBounds` (line 272) rewrites vertices, and a scale-based fix changes
the matrix - neither is restored.
**In our scene:** with a `clipGrassToBounds` provider wired, `undoLastSnapshot`
returns true and the grass stays clipped.
**Fix:** snapshot the transform *and* a flag for every destructive fix, and
refuse to claim a rollback that cannot be performed.

## 8. `undoLastSnapshot` reports success unconditionally
**Line 236** - `return true` after the traverse, whatever it matched. A snapshot
of a scene that has since been replaced restores nothing and says it worked.
**Fix:** count the restored nodes and return `restored > 0`.

## 9. The rollback condition ignores severity
**Line 252** - `after.summary.total > before.summary.total`. One high-severity
defect replaced by one low-severity defect is a tie, so it is kept.
**In our scene:** `fixGrass` "fixing" one overlap by creating a floating field
is a net zero and passes the gate.
**Fix:** weight by severity, and keep the snapshot when any severity got worse.

## 10. An API failure triggers a full, silent mutation
**Lines 416-421:**
```js
const actions = Array.isArray(parsed.actions) && parsed.actions.length
  ? parsed.actions : ["fix_grass","fix_buildings","fix_vehicles","fix_pedestrians"];
```
If the model returns nothing - network error, quota, a bad key - the fallback is
*run every fix*. The one case where the tool is least informed is the case where
it changes the most.
**Fix:** no parseable answer means no action.

## 11. The API key travels in the URL
**Line 387:** `...generateContent?key=${encodeURIComponent(this.apiKey)}` - the
key lands in browser history, proxy logs and any error report that keeps the
URL.
**Fix:** send it in the `x-goog-api-key` header.

## 12. `_box` degrades to a lie
**Lines 498-502:** without `THREE`, it returns
`{ intersectsBox: () => false, min: { y: obj.position?.y || 0 } }` - every
intersection test silently passes and the object's bottom is reported as its
origin.
**In our scene:** this engine is C++ with no Three.js, so this branch is the one
that would have run - the audit would have reported a clean scene.
**Fix:** throw, or return `null` and let the caller mark the check unmeasurable.

## 13. `assetRules` is declared and never read
**Lines 37-42 and 50-55** - `originMinX`, `originYZero`, `frontFacadeZZero` are
in both profiles and no function reads `this.profile.assetRules`. A profile that
promises asset checks that do not exist.
**Fix:** implement them or delete them.

## 14. No teardown for the panel
**`mount`, lines 427-490** - it appends a fixed-position panel to
`document.body` with inline handlers and keeps no reference for removal. On a
page that rebuilds the scene, the panel stacks.
**Fix:** a `dispose()` that removes the element and the listeners.

## 15. `_parseJson` is greedy
**Line 507:** `raw.match(/\{[\s\S]*\}/)` takes the first `{` to the *last* `}`.
A reply with a code block before the JSON, or two objects, parses to nothing or
to the wrong object, which then falls into defect 10.
**Fix:** parse the first balanced object.

## 16. `captureMultiAngle` leaves the camera matrix dirty
**Lines 108-119** - it moves the camera, renders, and copies the position back,
but never restores the projection or calls `updateMatrixWorld` on the parent
chain. It also forces three synchronous full renders, which on a real scene is
seconds of stall.
**Fix:** snapshot and restore the full camera state, and render to an offscreen
target.

---

## What worked, and is worth keeping
- The rule set itself is right: grass/road/sidewalk overlap, floating or sunk
  buildings, off-grid placement, vehicles off the ground, pedestrians off the
  pavement. Every one of those found something real in our scene once the
  providers were honest.
- Snapshot-before-fix and a gate on the result is the correct shape for an
  automatic fixer, even where the implementation leaks.
- Splitting the audit from the fixer is what made it usable here: the audit now
  runs headless on every render, and nothing changes the scene automatically.
