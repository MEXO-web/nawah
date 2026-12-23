-- Nathan: a scanned human, walking his own scanned walk cycle past the camera.
local who = people.spawn("/downloads/nathan-walk.glb", 3.6, 100.6)
people.route(who, { 3.6, 100.6, 3.6, 109.0 }, 1.28)
print("nathan: " .. people.count() .. " actors")
