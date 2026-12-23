-- Seven people on one pavement, and no two of them alike: each walks at its own
-- speed, keeps its own lane, may stand for a moment at a corner, and carries its
-- own height and cloth colour. The walk clip is shared, so what separates them
-- here is speed, route and behaviour - the animation itself is the same cycle.
--
-- The last column is where in the walk cycle the person starts. Without it every
-- body begins on frame zero at clip time zero and the pavement lifts the same leg
-- on the same frame; with it the seven are spread right across the cycle.
--
-- Lane x, start z, end z, speed m/s, pause seconds, height, tint r g b, phase s
local walkers = {
    { 3.30,  97.0, 114.0, 0.95, 0.0, 0.96, 1.00, 1.00, 1.00, 0.00 },
    { 4.10, 112.0,  95.0, 1.05, 2.5, 1.03, 0.85, 0.90, 1.05, 0.14 },
    { 3.70, 100.0, 117.0, 1.15, 0.0, 1.00, 1.10, 0.92, 0.80, 0.29 },
    { 4.70, 118.0,  99.0, 1.25, 3.0, 0.92, 0.80, 1.00, 0.95, 0.43 },
    { 3.45, 106.0, 122.0, 1.35, 0.0, 1.05, 1.05, 1.05, 0.90, 0.57 },
    { 4.35, 103.0,  90.0, 1.45, 1.8, 0.98, 0.95, 0.85, 1.10, 0.71 },
    { 3.90, 109.0, 100.0, 1.10, 0.0, 1.02, 1.00, 0.95, 0.88, 0.86 },
}
local models = { "scenes/player/person-a.glb", "scenes/player/person-b.glb", "scenes/player/person-c.glb" }
for i, w in ipairs(walkers) do
    local who = people.spawn(models[(i - 1) % 3 + 1], w[1], w[2])
    people.stride(who, 1.13)
    people.scale(who, w[6])
    people.tint(who, w[7], w[8], w[9])
    people.pause(who, w[5])
    people.route(who, { w[1], w[2], w[3], w[4] }, w[4])
    people.phase(who, w[10])
end
print("people-varied: " .. people.count() .. " actors")
