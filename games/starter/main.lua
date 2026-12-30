-- Move with the arrow keys or WASD. Collect the coin, then press R to reset.
background("navy")

local Player = component("Player")

-- The colon gives the method a "self", like "this" in C#.
function Player:update()
  local p = self.object
  if button("left") then p.x = p.x - self.speed end
  if button("right") then p.x = p.x + self.speed end
  if button("up") then p.y = p.y - self.speed end
  if button("down") then p.y = p.y + self.speed end
end

function Player:on_collide(other)
  if other.tag == "coin" then
    play_sound("assets/coin.wav")
    other:destroy()
  end
end

-- Positions mark the top-left corner. Right and down are positive.
local coin = object(216, 112, "coin")
coin:add(Sprite, { image = "assets/coin.png" })
coin:add(Collider, { w = 16, h = 16 })

local player = object(152, 112)
player:add(Sprite, { image = "assets/player.png" })
player:add(Collider, { w = 16, h = 16 })
player:add(Player, { speed = 2 })
