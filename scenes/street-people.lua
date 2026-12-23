-- People on the pavement.
--
-- Six walk a there-and-back line, each at their own speed and phase so the
-- street fills up instead of marching in step. Two more stand beside the
-- pavement and talk, which the engine does by itself once two standing people
-- are close enough.
local walkers = {
    { "scenes/player/person-a.glb",  5.6, 92.0, 1.30, 34.0 },
    { "scenes/player/person-b.glb",  6.4, 104.0, 1.12, 26.0 },
    { "scenes/player/person-c.glb",  5.2, 118.0, 1.42, 30.0 },
    { "scenes/player/person-b.glb", -5.8, 96.0, 1.22, 32.0 },
    { "scenes/player/person-c.glb", -6.6, 110.0, 1.34, 24.0 },
    { "scenes/player/person-a.glb", -5.4, 124.0, 1.16, 28.0 },
}
for _, walker in ipairs(walkers) do
    local who = people.spawn(walker[1], walker[2], walker[3])
    people.route(who, { walker[2], walker[3], walker[2], walker[3] + walker[5] }, walker[4])
end

people.spawn("scenes/player/person-c.glb", 4.4, 100.0)
people.spawn("scenes/player/person-a.glb", 3.4, 100.3)

print("street: " .. people.count() .. " people")
