-- One person, one pavement, one camera standing still beside it: the shot that
-- shows whether the feet are actually planted.
local who = people.spawn("scenes/player/person-a.glb", 3.6, 99.4)
people.route(who, { 3.6, 99.4, 3.6, 113.0 }, 1.28)
print("walk-test: " .. people.count() .. " actors")
