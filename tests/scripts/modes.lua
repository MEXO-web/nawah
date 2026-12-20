-- Reads the three modes, changes one at runtime, and proves a bad word is
-- refused with a reason instead of quietly doing nothing.
local names = { "solid-copy", "ghost-copy", "physical-copy" }
for _, name in ipairs(names) do
  print("mode " .. name .. " = " .. tostring(model.mode(name)))
end

local ok, why = model.setMode("ghost-copy", "physical")
print("set ghost-copy -> physical: " .. tostring(ok))
print("ghost-copy is now " .. tostring(model.mode("ghost-copy")))

local ok2, why2 = model.setMode("ghost-copy", "melted")
print("set ghost-copy -> melted: " .. tostring(ok2) .. " (" .. tostring(why2) .. ")")

local ok3, why3 = model.setMode("no-such-thing", "solid")
print("set no-such-thing -> solid: " .. tostring(ok3) .. " (" .. tostring(why3) .. ")")
