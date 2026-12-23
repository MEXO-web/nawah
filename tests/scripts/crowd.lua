-- People on the pavement.
--
-- Three walk a line down the pavement and back, each at a different speed so the
-- group spreads out instead of marching. Two more stand still beside the road and
-- talk, which the engine does by itself once two standing people are close.
local walkers = {
    { "scenes/player/person-a.glb", 2.2, 94.0, 1.30 },
    { "scenes/player/person-b.glb", 3.0, 88.0, 1.15 },
    { "scenes/player/person-c.glb", 1.4, 100.0, 1.45 },
}
for _, walker in ipairs(walkers) do
    local who = people.spawn(walker[1], walker[2], walker[3])
    people.route(who, { walker[2], walker[3], walker[2], walker[3] + 30.0 }, walker[4])
end

local a = people.spawn("scenes/player/person-b.glb", -2.4, 105.0)
local b = people.spawn("scenes/player/person-c.glb", -1.2, 105.4)
print("crowd: " .. people.count() .. " people")
