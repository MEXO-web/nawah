-- Two pairs talking on one pavement, seen from across the road with a camera that
-- does not move. Each pair takes turns: one speaks, the other listens, and now
-- and then neither speaks.
local function pair(firstModel, secondModel, x1, z1, x2, z2)
    local a = people.spawn(firstModel, x1, z1)
    local b = people.spawn(secondModel, x2, z2)
    people.talkWith(a, b)
    return a, b
end

pair("scenes/player/person-a.glb", "scenes/player/person-b.glb", 3.30, 102.6, 3.95, 102.9)
pair("scenes/player/person-c.glb", "scenes/player/person-a.glb", 4.25, 106.4, 4.90, 106.7)
print("conversation: " .. people.count() .. " actors")
