-- DOOM: a launcher, and the game on a page that fills the screen. The game is a native
-- app, src/doomgeneric_happy.c. It also finds what there is to play: src/happy_list.c.
local PROGRAM = "doom-" .. ui.arch  -- doom-mips on a Creator 5
local SKILLS = {"Very easy", "Easy", "Medium", "Hard", "Nightmare"}

local games, game = {}, nil
local episode = 1
local finder, show

-- the first page is what Open in Settings shows
local launcher = ui.page {title = "DOOM", on_open = function() finder:start() end}

-- ---- the game

local screen = ui.page {
  title = "DOOM", full = true,
  on_close = function()
    -- it has a second to save where you are
    show(nil)
    after(1.2, function() finder:start() end)
  end,
}

local doom = screen:app {
  run = PROGRAM,
  width = 320, height = 200,
  palette = true,  -- it draws in 256 colours, HappyScreen before 0.9.3 leaves this out
  fps = 35,     -- what the game itself runs at
  fingers = 5,  -- walk and shoot
  memory = 48,
  on_exit = function(_, why)
    if not why then screen:close() end  -- Quit Game, or a print has started
  end,
}

local function play(...)
  if printer.printing then
    ui.notify("DOOM waits until the print is done")
    return
  end
  local args = {game.file, ...}
  if not storage.get("sound", true) then
    args[#args + 1] = "-nosound"
  end
  doom:set("args", args)
  screen:open()
end

-- ---- the launcher

local body = ui.tall and launcher or launcher:row {}
local picture = body:image {height = ui.tall and 200 or 172}

local start = body:column {}
local go_on = start:button {text = "Continue", colour = "danger", hidden = true, on_tap = function() play("-loadgame", "8") end}
local where = start:text {text = "Looking for games...", colour = "dim", align = "center"}
local new, choose
local fresh = start:button {text = "New game", disabled = true, on_tap = function()
  start:hide()
  new:show()
end}
local other = start:button {text = "Change game", hidden = true, on_tap = function()
  for i, one in ipairs(games) do
    if one == game then
      choose(games[i % #games + 1])
      return
    end
  end
end}
local sound = start:switch {
  text = "Sound", detail = "On the printer's buzzer", value = storage.get("sound", true), hidden = true,
  on_change = function(_, on) storage.set("sound", on) end,
}

new = body:column {hidden = true}
local function back()
  new:hide()
  start:show()
end
for i = 1, #SKILLS, 2 do
  local line = new:row {}
  for skill = i, math.min(i + 1, #SKILLS) do
    line:button {text = SKILLS[skill], colour = skill == 5 and "danger" or nil, on_tap = function()
      back()
      if game.episodes > 0 then
        play("-skill", skill, "-episode", episode)
      else
        play("-skill", skill)
      end
    end}
  end
end
local last = new:row {}
local which = last:button {text = "", colour = "card", on_tap = function(self)
  episode = episode % game.episodes + 1
  self:set("text", "Episode " .. episode)
end}
last:button {text = "Back", colour = "card", on_tap = back}

-- the game that is chosen, or nil while it is not known what there is
function show(one)
  local save = one and one.save
  fresh:set {disabled = one == nil, colour = save and "card" or "danger"}
  go_on:set {disabled = save == nil, hidden = one ~= nil and save == nil}
  if one == nil then
    return
  end
  local text = one.title
  if save then
    text = ("%sevel %d, %s"):format(one.episodes > 0 and "Episode " .. save.episode .. ", l" or "L", save.map,
                                    (SKILLS[save.skill] or "?"):lower())
  end
  where:set("text", text)
  other:set("hidden", #games < 2)
  which:set {text = "Episode " .. episode, hidden = one.episodes < 2}
  picture:set("hidden", one.picture == nil)
  if one.picture then
    picture:set("file", one.picture)
  end
end

function choose(one)
  if one ~= game then
    episode = 1
  end
  game = one
  storage.set("game", one.file)
  show(one)
end

finder = app {
  run = PROGRAM, args = {"--list"},
  on_message = function(_, found)
    games = found.games
    sound:set("hidden", not found.sound)
    local before = storage.get("game")
    game = nil
    for _, one in ipairs(games) do
      if one.file == before then
        game = one
      end
    end
    game = game or games[1]
    if game then
      show(game)
    else
      go_on:hide()
      where:set("text", "There is no game file. Run get-game.sh in the plugin's folder, or put a .wad of your own there.")
    end
  end,
}

ui.tile {id = "doom", title = "DOOM", icon = "resume", colour = "#a01818", page = launcher}
