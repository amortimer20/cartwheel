-- Left/right selects cyan (graphics), gold (audio), or red (errors).
background("navy")
local colors = {"cyan", "gold", "red"}
local mode, frame, flash = 1, 0, 0
local looping, music, overlap = false, 0, false
local held = {}
local function pressed(key)
  local down = button(key)
  local edge = down and not held[key]
  held[key] = down
  return edge
end

local sprites = {}
local function sprite(x, y, odd)
  local o = object(x, y)
  o:add(Sprite, {image = odd and "assets/odd_5x7.png" or "assets/box_16x16.png"})
  sprites[#sprites + 1] = o
  return o
end

sprite(-8, 68)
sprite(312, 68)
sprite(78, -3, true)
sprite(238, 236, true)
local box = sprite(152, 112)
local dot = sprite(60, 116, true)
box:add(Collider, {w=16, h=16})
dot:add(Collider, {w=5, h=7})
local Sensor = component("Sensor")
function Sensor:on_collide(other)
  if other == dot then overlap = true end
end
box:add(Sensor)

function update()
  local left, right = pressed("left"), pressed("right")
  local a, b, start = pressed("a"), pressed("b"), pressed("start")
  if left ~= right then
    mode = (mode - 1 + (right and 1 or -1)) % 3 + 1
    for _, o in ipairs(sprites) do o.active = mode == 1 end
    if mode ~= 2 then
      stop_music()
      music, flash = 0, 0
    end
  end
  overlap = false
  if mode == 1 then
    frame = (frame + 1) % 400
    dot.x = 58 + math.abs(frame - 200)
  elseif mode == 2 then
    flash = math.max(0, flash - 1)
    if music > 0 then music = music - 1 end
    if a then
      for i = 1, 20 do play_sound("assets/blip.wav") end
      flash = 15
    end
    if b then
      play_music("assets/jingle.wav", looping)
      music = looping and -1 or 60
      looping = not looping
    end
    if start then
      stop_music()
      music = 0
    end
  elseif a then
    error("Deliberate suite error")
  elseif b then
    while true do end
  end
end

function draw()
  for i = 1, 3 do
    rect(30 + (i-1)*90, 24, 80, 10, i == mode and colors[i] or "darkgray")
  end
  if mode == 1 then
    rect(-10000, 144, 10016, 24, "cyan")
    rect(304, 144, 10016, 24, "cyan")
    rect(148, -10000, 24, 10012, "cyan")
    rect(148, 228, 24, 10012, "cyan")
    rect(100, 180, 120, 12, overlap and "lime" or "darkgray")
  elseif mode == 2 then
    for i = 0, 19 do
      rect(42+i*12, 84, 8, 32, flash > 0 and "gold" or "darkgray")
    end
    rect(42, 144, 236, 16, "darkgray")
    if music < 0 then rect(42, 144, 236, 16, "lime")
    elseif music > 0 then rect(42, 144, music*236/60, 16, "gold") end
  else
    -- A single fault on the left, a closed loop on the right.
    rect(80, 84, 16, 52, "red")
    rect(80, 148, 16, 16, "red")
    rect(192, 84, 80, 80, "orange")
    rect(208, 100, 48, 48, "navy")
  end
end
