# Wet asphalt — the stills that settle it

Taken with the offscreen renderer at 1280×720, one frame each, from
`scenes/street-wet.nawah` (a bare road: the generated four-lane surface and
nothing else). 26 December 2026, commit `2c2377b`, engine with
`material.wetness 0.85`.

Every frame here was taken with the camera the scene asked for. The offscreen
renderer used to fly the camera forward after the first frame, so a still at
frame 5 was not the scene's camera and two stills could not be compared; that
is fixed (`NAWAH_FLY` now has to be asked for).

| File | Camera | What it is here to prove |
| --- | --- | --- |
| `angle-a.png` | eye height, 6 m south of the puddle at x=5, z=103.5, looking north | The puddle is **bright** and carries a specular streak along its edge: it is reflecting the sky toward the sun. |
| `angle-b.png` | the same puddle from 90° away, looking east | The same puddle is **dark**, and the asphalt's cracks are visible outside it but gone inside it. Different picture from the same water means the surface reflects a direction, not a colour. |
| `eye-level-sun.png` | eye height on the centre line at z=86, pitched up 6° | The sun disc in the sky, three puddles with hard edges, and the double yellow and white lines still legible through them. |
| `close-up.png` | 1.3 m up, 9 m back from the water | The surface at close range: damp asphalt everywhere, standing water in patches, paint unbroken under it. |

## Why the pair matters more than either one

A puddle painted on as a pale patch looks convincing in a single frame and
identical from every angle. The two angles are the test: if A and B show the
same puddle with different brightness, something is being reflected; if they
match, nothing is. This is automated in `tests/wet_reflection.mjs`, which also
asserts that the wet frame contains a highlight the dry frame does not — a flat
patch can only ever be as bright as the asphalt around it.

## What these stills do not show

- **No reflection of anything but the sky.** The reflection is a prefiltered
  environment probe, so a car standing in a puddle is not reflected in it. The
  puddle reads as water, not as a mirror.
- **No ripples.** The surface inside a puddle is flat, which is why the
  reflection is one clean shape.
- The road markings darken and lose their edge under the water, but they do not
  bend: there is no refraction.
