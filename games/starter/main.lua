-- Move the gold square with the arrow keys or WASD.
-- Change something and save: the game restarts with your change.

-- "local" keeps a variable private to this file, like a private field in C#.
local x, y = 152, 112
local size = 16
local speed = 2 -- pixels per step

-- Runs 60 times a second, like Unity's FixedUpdate.
function update()
  if button("left") then x = x - speed end
  if button("right") then x = x + speed end
  if button("up") then y = y - speed end
  if button("down") then y = y + speed end
end

-- Runs after update. (0, 0) is the top left, and y goes down.
function draw()
  clear("navy")
  rect(x, y, size, size, "gold")
end
