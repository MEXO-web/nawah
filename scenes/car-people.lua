-- One shot: a car passing close to a camera that does not move, with people
-- walking on the pavement behind it.
local car = people.car("scenes/player/car-a.glb", 1.4, 92.0)
people.route(car, { 1.4, 92.0, 1.4, 128.0 }, 7.0)

local car2 = people.car("scenes/player/car-c.glb", 1.4, 130.0)
people.route(car2, { 1.4, 130.0, 1.4, 160.0 }, 7.0)

local walkers = {
    { 3.5,  97.5, 3.5, 112.0, 1.26 },
    { 4.3, 111.0, 4.3,  96.0, 1.18 },
    { 3.2, 104.0, 3.2, 116.0, 1.32 },
    { 4.7, 116.0, 4.7, 100.0, 1.22 },
    { 3.9, 100.0, 3.9, 110.0, 1.30 },
}
for _, w in ipairs(walkers) do
    local who = people.spawn("scenes/player/person-a.glb", w[1], w[2])
    people.route(who, { w[1], w[2], w[3], w[4] }, w[5])
end
print("car-people: " .. people.count() .. " actors")
