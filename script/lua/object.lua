-- Private bindings and records stay inside this chunk.
local create, read, write, destroy, sprite, collider, next_collision = ...
local type = type
local setmetatable, pairs, error = setmetatable, pairs, error
local tostring, remove = tostring, table.remove
local math_type, tointeger = math.type, math.tointeger
local records, by_id, components, pending = {}, {}, {}, {}
local methods = {}

-- Component names, for error messages. Instances look up missing fields in their
-- component, so a name stored there would show up as a field of every instance.
local kind_names = setmetatable({}, { __mode = "k" })

function component(name)
  local kind = {}
  kind_names[kind] = name
  return kind
end

-- What compiled CartScript (tools/cartscript/) needs beyond the normal API.
Component = component("Component")
function Component.__init() end

function __class(name, base)
  return setmetatable(component(name), { __index = base })
end

-- list[index] = value, counting from 0. Lua would accept any index and leave gaps.
function __set(list, index, value)
  if index < 0 or index >= #list or index % 1 ~= 0 then
    error("cannot set item " .. __str(index) .. ": the array has " .. #list .. " items"
      .. (index == #list and ". Use push() to add one" or ""), 2)
  end
  if value == nil then error("an array item was set to undefined", 2) end
  list[index + 1] = value
end

function __push(list, value)
  if value == nil then error("push() was given undefined", 2) end
  list[#list + 1] = value
end

function __remove_at(list, index)
  if index < 0 or index >= #list or index % 1 ~= 0 then
    error("removeAt(" .. __str(index) .. "): the array has " .. #list .. " items", 2)
  end
  return remove(list, index + 1)
end

-- Text for a value inside a string, without the ".0" Lua adds to whole floats.
function __str(value)
  if math_type(value) == "float" and value % 1 == 0 and value > -2^53 and value < 2^53 then
    value = tointeger(value)
  end
  return tostring(value)
end

local SpriteType, ColliderType = component("Sprite"), component("Collider")
Sprite, Collider = SpriteType, ColliderType

local function record(obj)
  local r = records[obj]
  if not r then error("not a GameObject - did you mean ':' instead of '.'?", 3) end
  if r.dead then error("GameObject has been destroyed", 3) end
  return r
end

local function proxy(r, fields)
  return setmetatable({}, {
    __metatable = false,
    __index = function(_, key)
      if fields[key] then return read(r.id, key) end
    end,
    __newindex = function(_, key, value)
      if not fields[key] then error("unknown component property", 2) end
      write(r.id, key, value)
    end
  })
end

function methods:add(kind, props)
  local r = record(self)
  if type(kind) ~= "table" then error("expected a component", 2) end
  if r[kind] then error("component already attached: " .. tostring(kind_names[kind] or "unnamed"), 2) end
  props = props or {}
  local instance
  if kind == SpriteType then
    instance = proxy(r, { image = true, visible = true })
    sprite(r.id, props.image, props.visible)
  elseif kind == ColliderType then
    instance = proxy(r, { ox = true, oy = true, w = true, h = true })
    collider(r.id, props.ox or 0, props.oy or 0, props.w, props.h)
  else
    instance = setmetatable({ object = self }, { __index = kind })
    if kind.__init then kind.__init(instance) end   -- CartScript field values
    for k, v in pairs(props) do instance[k] = v end
    instance.object = self
    local c = { owner = r, instance = instance }
    components[#components + 1], r.callbacks[#r.callbacks + 1] = c, c
  end
  r[kind] = instance
  return instance
end

function methods:get(kind)
  local r = record(self)
  if type(kind) ~= "table" then error("expected a component", 2) end
  return r[kind]
end

function methods:destroy()
  local r = record(self)
  destroy(r.id)
  r.dead = true
  pending[#pending + 1] = r
end

local mt = {
  __metatable = false,
  __index = function(obj, key)
    local r = records[obj]
    if key == "alive" then return r ~= nil and not r.dead end
    if not r then error("GameObject has been destroyed", 2) end
    if key == "tag" then return r.tag end
    if key == "x" or key == "y" or key == "active" or key == "layer" then
      return read(r.id, key)
    end
    return methods[key]
  end,
  __newindex = function(obj, key, value)
    local r = record(obj)
    if key == "alive" then error("GameObject.alive is read-only", 2) end
    if key == "tag" then r.tag = value
    elseif key == "x" or key == "y" or key == "active" or key == "layer" then
      write(r.id, key, value)
    else error("unknown GameObject property", 2) end
  end
}

function object(x, y, tag)
  local obj = setmetatable({}, mt)
  local r = { obj = obj, tag = tag, id = create(x or 0, y or 0), callbacks = {} }
  records[obj], by_id[r.id] = r, r
  return obj
end

-- Snapshot the list so additions during a callback start next step.
local function tick()
  local n = #components
  for i = 1, n do
    local c = components[i]
    if not c.started and not c.owner.dead and read(c.owner.id, "active") then
      c.started = true
      local v = c.instance
      if v.start then v:start() end
    end
  end
  for i = 1, n do
    local c = components[i]
    if c.started and not c.owner.dead and read(c.owner.id, "active") then
      local v = c.instance
      if v.update then v:update() end
    end
  end
end

local function collide(r, other)
  for i = 1, #r.callbacks do
    local c = r.callbacks[i]
    local v = c.instance
    if c.started and v.on_collide then v:on_collide(other.obj) end
  end
end

local function events()
  for a, b in next_collision do
    collide(by_id[a], by_id[b])
    collide(by_id[b], by_id[a])
  end
  if #pending == 0 then return end
  -- on_destroy may destroy another object.
  local i = 1
  while i <= #pending do
    local r = pending[i]
    for j = 1, #r.callbacks do
      local c = r.callbacks[j]
      local v = c.instance
      if c.started and v.on_destroy then v:on_destroy() end
    end
    i = i + 1
  end
  for j = 1, #pending do
    local r = pending[j]
    records[r.obj], by_id[r.id] = nil, nil
  end
  pending = {}
  local kept = 0
  for j = 1, #components do
    if not components[j].owner.dead then
      kept = kept + 1
      components[kept] = components[j]
    end
  end
  for j = #components, kept + 1, -1 do components[j] = nil end
end

return tick, events
