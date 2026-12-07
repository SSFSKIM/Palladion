-- LuaLaTeX side of the first registration's layout measure (S2 3.1; ported from S2's
-- layout/measure.lua, used by score_lualatex.py). Walks a typeset box and emits every glyph
-- and rule with its box (pt, y up, origin at the box's left baseline: a glyph's box is its
-- advance width by its height and depth) and the value of the term attribute it carries.
local json_items = {}
local GLYPH, HLIST, VLIST, RULE, GLUE, KERN, MATH, DISC =
  node.id("glyph"), node.id("hlist"), node.id("vlist"), node.id("rule"),
  node.id("glue"), node.id("kern"), node.id("math"), node.id("disc")
local RUNNING = -1073741824
local sp = 65536
local attr

local function emit(k, x0, y0, x1, y1, a, ch)
  json_items[#json_items + 1] = string.format(
    '{"k":"%s","x0":%.5f,"y0":%.5f,"x1":%.5f,"y1":%.5f,"term":%d,"ch":%d}',
    k, x0 / sp, y0 / sp, x1 / sp, y1 / sp, a or -1, ch or -1)
end

local hwalk, vwalk

hwalk = function(box, x, y, pa)
  local n = box.head
  while n do
    local id = n.id
    local a = node.has_attribute(n, attr) or pa
    if id == GLYPH then
      local gx, gy = x + (n.xoffset or 0), y + (n.yoffset or 0)
      emit("g", gx, gy - n.depth, gx + n.width, gy + n.height, a, n.char)
      x = x + n.width
    elseif id == HLIST then
      hwalk(n, x, y - n.shift, a)
      x = x + n.width
    elseif id == VLIST then
      vwalk(n, x, y - n.shift + n.height, a)
      x = x + n.width
    elseif id == RULE then
      local h = (n.height == RUNNING) and box.height or n.height
      local d = (n.depth == RUNNING) and box.depth or n.depth
      if n.width > 0 and (h + d) > 0 then emit("r", x, y - d, x + n.width, y + h, a) end
      x = x + n.width
    elseif id == GLUE then
      x = x + node.effective_glue(n, box)
    elseif id == KERN then
      x = x + n.kern
    elseif id == MATH then
      x = x + (n.surround or 0) + (n.width or 0)
    elseif id == DISC then
      -- no discretionaries expected in math boxes
    end
    n = n.next
  end
end

vwalk = function(box, x, top, pa)
  local y = top
  local n = box.head
  while n do
    local id = n.id
    local a = node.has_attribute(n, attr) or pa
    if id == HLIST then
      y = y - n.height
      hwalk(n, x + n.shift, y, a)
      y = y - n.depth
    elseif id == VLIST then
      vwalk(n, x + n.shift, y, a)
      y = y - n.height - n.depth
    elseif id == RULE then
      local w = (n.width == RUNNING) and box.width or n.width
      local hd = n.height + n.depth
      if w > 0 and hd > 0 then emit("r", x, y - hd, x + w, y, a) end
      y = y - hd
    elseif id == GLUE then
      y = y - node.effective_glue(n, box)
    elseif id == KERN then
      y = y - n.kern
    elseif id == GLYPH then
      y = y - n.height
      emit("g", x, y - n.depth, x + n.width, y + n.height, a, n.char)
      y = y - n.depth
    end
    n = n.next
  end
end

function pld_measure(boxnum, outpath)
  attr = luatexbase.attributes["termattr"]
  json_items = {}
  local b = tex.box[boxnum]
  hwalk(b, 0, 0, -1)
  local f = io.open(outpath, "w")
  f:write(string.format('{"width":%.5f,"height":%.5f,"depth":%.5f,"items":[%s]}\n',
    b.width / sp, b.height / sp, b.depth / sp, table.concat(json_items, ",")))
  f:close()
end
