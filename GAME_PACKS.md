# Game packs

A game pack makes one game tell the app what happens: kills, goals, best laps, bosses. The moments in the
recording come from that, and so does lining up friends' videos. A pack is **one file of data**, `packs/<id>/pack.json`.
Nothing in it runs. The app does the reading; the pack says where, and what counts as a moment.

The app gets the list (`packs/index.json`) and the packs straight from this folder on GitHub, so a new or better pack
reaches everyone without an app update. The ones on a PC update themselves.

## Changing or adding a pack

1. `packs/<id>/pack.json`. For a pack that's out already: raise `version`.
2. `tests/packs/<id>.json`: what the game says (`feed`) and the moments that should come of it (`marks`). `gl_tests "packs"` plays every one.
3. `python3 tools/make-pack-index.py` makes the list again, with each pack's fingerprint.

## What's in it

| Key | What |
|---|---|
| `schema` | 2 |
| `id`, `name`, `version` | The folder's name; the game's name; 1, 2, 3 ... |
| `min_build` | The oldest build of the app that understands it, 0 = any |
| `tells`, `note` | What it marks, in plain words; anything the player should know |
| `runs` | The game's programs: `"game.exe"`, or `{"exe": "javaw.exe", "title": "Minecraft"}` when the program's name says too little. The title is the start of the window's title or of Steam's name |
| `from` | Where the game says it, by name (below) |
| `vars` | What the pack remembers, and how it starts (`null` = not known yet) |
| `ask` | What only the player knows, like their name in the game: `[{"name", "text"}]`. The answer is a var |
| `fresh` | Vars that start again with every match |
| `names` | What the game calls it → what we call it. `name(x)` looks it up |
| `reads` | Values out of JSON or bytes |
| `rules` | What to do with them |
| `match` | `playing` (true in a match), `id` (which match, the same for everyone in it), `split` (a recording for every match) |
| `clock` | The game's own clock, the same for everyone: `on` (a read), `when`, `ms`, `key`, `unique`. Lines friends' videos up exactly |
| `stats` | The score that's kept with the recording |
| `setup` | What the app switches on in the game's own settings files |
| `guide` | What the player has to switch on: `steps` with `text`, `copy` (something to paste) and `draw` (a menu, drawn by the app), and a `link` |

### Where it comes from (`from`)

| `kind` | |
|---|---|
| `http` | Asks a page on this PC: `url` (only `http://127.0.0.1:...`), `every_ms` |
| `tcp`, `udp` | Listens to a `port` on this PC. `inner`: a key whose text is JSON again |
| `http_in` | The game posts to a `port` on this PC, with our token in `auth.token` |
| `memory` | Shared memory by `name` and `size`; `make` when the game waits for somebody to make it |
| `irsdk` | iRacing's memory, which describes itself |
| `log` | `files` that the game writes. `time`: a pattern with hours, minutes, seconds (and a fraction) at the start of a line; `utc`; `running` when it's seconds since the start. `json`: lines that are JSON are read too |
| `replay` | `files` that the game saves after a match, in a `format` the app can read: `storm` (Heroes of the Storm) or `tanks` (World of Tanks, World of Warships). What they tell is in `common/include/gl/pack_replay.h` |
| `after` | Not the game: a website that knows the match afterwards, by the name of its `service`, never by an address. There's one, `deadlock-api` (deadlock-api.com, by players). Getting the pack is the player's yes to asking it with their Steam number. `server_s`: from the match's start time there until the game server runs, measured on live broadcasts (34.6 to 36.3 s). Such a pack needs no `reads` or `rules`; see `common/src/deadlock.cpp` and `client/src/after_match.cpp` |

`udp` with `json`: the packets are JSON.

Files start with a place: `{game}` (the folder of the program), `{game1}`..`{game3}` (that many folders up), `{documents}`,
`{local}`, `{locallow}`, `{roaming}`. `*` and `?` work in files that are read, never in files that are changed, and no path leaves its place.

### Reads

`{"as": "car", "of": "udp", "least": 252, "take": {"speed": ["f32", 28]}}` for bytes: `u8 i8 u16 i16 u32 i32 u64 f32 f64`, `strN`, `wstrN`,
and `["u8", 61, {"each": 57, "at": "me"}]` for one of many alike.
`{"as": "s", "of": "api", "take": {"goals": "/Players/[Name=%me%]/Goals"}}` for JSON: a path, where `[Name=%me%]` picks the one in a list.
`when` skips the ones that aren't meant. `each` and `id` go through a list, every item once.

### Rules

```json
{"on": "s", "when": "rose(s.goals)", "mark": {"label": "Goal {s.goals}", "high": true, "kind": "goal"}}
{"on": "log", "has": "slain", "line": "^%me% was slain by (.+)$", "set": {"deaths": "deaths + 1"}, "mark": {"label": "Slain by {$1}"}}
```

`on` is a read or a log. `has` is a quick look, `line` a pattern (`%me%` = the var `me`, letter for letter), `in` lets them look at a value.
`old` also takes lines from before the recording, to remember things (never to mark). `set` changes vars, `gap_ms` keeps quiet for a while,
`sync` is a moment that everyone in the match has too (`unique` when its name is unique in the world).
A `mark` has a `label`, `high` (makes a highlight), `kind`, `back_ms` (it happened that long ago), `detail` and `streak`
(`{"ms": 18000, "2": "Double kill"}`).

What can be in `when` and between `{ }` is in `common/include/gl/pack_expr.h`. What isn't known makes the whole of it unknown, and that never counts as true.

### Setup

```json
{"kind": "ini", "file": "{local}/Game/settings.ini", "section": "Log", "set": {"Level": "1"}}
{"kind": "xml", "file": "{documents}/My Games/Game/config.xml", "tag": ["udp"], "set": {"enabled": "true"}}
{"kind": "file", "file": "{game}/cfg/our.cfg", "text": "... {token} ..."}
```

`{"kind": "add_on", "name": "truck"}` puts one of the app's own add-ons in the game's folder: the one for Euro Truck Simulator 2
(`client/truck/plugin.cpp`, made with the game's official kit). A pack can only name add-ons that come with the app.

Only `.ini .cfg .config .xml .json .txt`, only in those places. A copy of a changed file stays next to it, and removing the pack puts it back.

## Safety

Packs are published by the owner of this repository only. The list has every pack's SHA-256; a pack that doesn't match isn't taken.
That finds broken downloads, not a stolen GitHub account: but a pack can only read the places above and make moments, and only change settings files there.
Only this PC is ever asked or listened to.
