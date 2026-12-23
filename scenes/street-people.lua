-- People and traffic on the street.
--
-- Walkers go both ways along each pavement, so they meet in the middle; what
-- happens when they do is the engine's: it rolls for a greeting, and when it
-- lands both stop, turn to each other and talk for a few seconds. Somebody who
-- reaches a corner may stop for a cigarette instead of walking on. Nothing here
-- schedules that - the script only says where people walk.
local walkers = {
    -- Two on the near pavement walking towards each other: they meet inside the
    -- first few seconds, which is what the proof is for.
    { "scenes/player/person-a.glb",  3.9, 98.0,  3.9, 134.0, 1.25 },
    { "scenes/player/person-b.glb",  3.9, 108.0, 3.9, 88.0,  1.10 },
    -- Two more further down, and two on the far pavement.
    { "scenes/player/person-c.glb",  4.4, 120.0, 4.4, 142.0, 1.35 },
    { "scenes/player/person-b.glb", -3.9, 104.0, -3.9, 138.0, 1.20 },
    { "scenes/player/person-c.glb", -4.2, 116.0, -4.2, 92.0, 1.30 },
    { "scenes/player/person-a.glb", -3.4, 128.0, -3.4, 96.0, 1.15 },
}
for _, walker in ipairs(walkers) do
    local who = people.spawn(walker[1], walker[2], walker[3])
    people.route(who, { walker[2], walker[3], walker[4], walker[5] }, walker[6])
end

-- Two standing beside the pavement, close enough to be talking.
people.spawn("scenes/player/person-c.glb", 5.6, 104.0)
people.spawn("scenes/player/person-a.glb", 6.3, 104.6)

-- Traffic: one lane each way.
local car = people.car("scenes/player/car-a.glb", -1.4, 90.0)
people.route(car, { -1.4, 90.0, -1.4, 150.0, -1.4, 90.0 }, 7.0)
local car2 = people.car("scenes/player/car-b.glb", 1.4, 145.0)
people.route(car2, { 1.4, 145.0, 1.4, 85.0, 1.4, 145.0 }, 6.0)

print("street: " .. people.count() .. " actors")
