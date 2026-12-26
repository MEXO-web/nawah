# Measuring a frame

The engine has two ways to be run, and only one of them gives numbers worth
comparing.

## The native offscreen build (use this)

    tools/run-tests.sh                 # once, to configure build-native
    cmake --build build-native -j4 --target nawah_native
    ./build-native/nawah_native scenes/street-life.nawah

It opens no window, draws the scene, and prints two lines every half second:

    nawah: 0.1 fps, 2817022 triangles, 1497 draws (11 decimated, 0 culled by distance)
    nawah: passes: main 1497 draws / 2817022 tris, shadow 910 draws / 2778301 tris (587 culled by the shadow sphere), sky 1, ao 1

* **main** is the frame the camera sees. This is what a person looks at.
* **shadow** is the second pass into the depth map. It used to be every model in
  the street; the count after the parenthesised figure is what the shadow
  sphere left out.
* **fps** here is meaningless as a frame rate - it is a headless software GL
  context on a shared machine. Compare the draw and triangle counts, and use
  the same scene on both sides of a change.

The first interval after a scene opens is not stable: level of detail has not
settled, so its triangle count is several times the steady state. Read the
second and later lines.

## The browser

    ?scene=scenes/street-life.nawah

The counter at the bottom left reports `fps`, triangles, draw calls, the frame
time window, and the settings the frame was drawn under (`low x1.50 tex512
shadow1024 msaa4`). It is the only place a real device's numbers exist.

Two things it is not: it is not comparable between machines (the cloud browser
runs throttled in a background tab, at 25 Hz, and reports an average that
includes the load), and it is not a decision on its own. A number without the
device name next to it is a number about the machine it ran on.

## Changing a scene

Scene files are fetched with the build id on the URL (`?v=<commit>`), so a
publish is a new URL and the browser cannot answer with the previous scene. A
change that does not appear is almost always a publish that has not reached the
edge yet - check `VERSION` on the site before concluding the change did nothing.
