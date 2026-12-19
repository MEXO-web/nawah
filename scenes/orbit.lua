-- Orbits the camera around downtown Dallas. Loaded by a scene with:
--   script scenes/orbit.lua
-- Every frame the engine calls onUpdate(dt); onStart runs once.

local angle = 0.0
local announced = false

function onStart()
    local stats = scene.stats()
    print(string.format("scene '%s': %d triangles, %d draws, %d textures",
                        scene.name(), stats.triangles, stats.draws, stats.textures))
    local minx, miny, minz, maxx, maxy, maxz = model.bounds()
    print(string.format("bounds x %.0f..%.0f  y %.0f..%.0f  z %.0f..%.0f",
                        minx, maxx, miny, maxy, minz, maxz))
end

function onUpdate(dt)
    angle = angle + dt * 0.20
    local radius = 650.0
    local cx, cy, cz = -78.0, 120.0, -599.0
    camera.set(cx + math.cos(angle) * radius, cy, cz + math.sin(angle) * radius)
    camera.lookAt(cx, 70.0, cz)

    if not announced and time.now() > 0.9 then
        local x, y, z = camera.get()
        print(string.format("t=%.2f  camera %.0f %.0f %.0f  fov %.0f",
                            time.now(), x, y, z, camera.fov()))
        announced = true
    end
end
