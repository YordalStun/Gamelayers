# Which games can tell us what happened

The user's list of 404 names (24 December 2026). The funny names for recordings are built in (`common/src/game_lines.inc`).
The part that talks to a game comes as a **separate game pack** for each game, in `packs/`. There are 38 now; each was tested with a made-up sample, none with its real game yet.

"Try first" means that it should work like its neighbours, or that only other people's tools show it, so it needs a test with the real game.

## While you play

| Game | What it tells us | Needs | |
|---|---|---|---|
| Counter-Strike 2 (also Counter-Strike Nexon) | Kills, deaths, bombs and rounds |  | in the app |
| League of Legends | Kills, multikills, dragons, towers, win or loss |  | in the app |
| Rocket League® | Goals, saves, demolitions and the score | a switch in one of the game's files, which the pack can set |  |
| Dota 2 | Kills, deaths, assists, streaks, win or loss | a start setting in Steam |  |
| War Thunder | Your kills and losses, and what you were driving or flying |  |  |
| F1 25 | Overtakes, crashes, penalties, fastest laps and the finish | telemetry switched on in the game |  |
| Forza Horizon 6 | Speed, laps and race position, plus crashes from the jolt | "Data Out" switched on in the game |  |
| iRacing | Laps, position and incidents |  |  |
| Assetto Corsa Competizione | Laps, position and accidents |  |  |
| Euro Truck Simulator 2 | Deliveries, fines, damage and speed | a small file in the game's folder, which the pack can add |  |
| Microsoft Flight Simulator 2024 | Take-offs, landings and crashes |  |  |
| StarCraft II | When a match starts, who it's against, win or loss | a start setting in Battle.net |  |
| PlanetSide 2 (also PlanetSide 2 - Test) | Every kill and death, over the internet | a free key from Daybreak |  |
| BeamNG.drive | Speed, and crashes from a sudden stop | OutGauge switched on in the game |  |
| DiRT Rally 2.0 | Stage start and finish, speed, and crashes from the jolt | a setting in one of the game's files |  |
| DiRT Rally | The same as DiRT Rally 2.0 | a setting in one of the game's files |  |
| GRID Autosport | Speed, laps, and crashes from the jolt | a setting in one of the game's files | try first |
| GRID 2 | The same as GRID Autosport | a setting in one of the game's files | try first |
| DiRT 3 Complete Edition | The same as GRID Autosport | a setting in one of the game's files | try first |
| DiRT Showdown | The same as GRID Autosport | a setting in one of the game's files | try first |
| Guild Wars 2 | Which map you're on and when a fight starts, no kills |  |  |
| Counter-Strike:Global Offensive | The same as Counter-Strike 2 |  | try first |

## Through a log file

| Game | What it tells us | Needs | |
|---|---|---|---|
| World of Warcraft | Bosses beaten or lost, deaths and Mythic+ runs | combat logging switched on |  |
| Star Wars: The Old Republic | Fights, kills and deaths | combat logging switched on |  |
| Hearthstone | Every turn, win or loss | a small settings file, which the pack can add |  |
| Magic: The Gathering Arena | Matches and games, win or loss | "Detailed Logs" ticked in the game |  |
| Minecraft | Deaths, kills and advancements that show in chat | Java Edition only |  |
| Path of Exile 2 | Deaths, level ups and which area you're in |  |  |
| Team Fortress 2 | Every kill, crits included | a start setting in Steam |  |
| VRChat | Which worlds you joined and who was there |  |  |
| EVE Online | Fights and damage while you play, lost ships afterwards |  | try first |
| Warframe | When a mission starts and ends |  | try first |
| Escape from Tarkov | Raid start, raid end and the map. Kills need picture recognition |  |  |
| Tarkov Arena | The same as Escape from Tarkov |  | try first |
| Half-Life 2: Deathmatch | Every kill, the same way as Team Fortress 2 | a start setting in Steam | try first |
| Half-Life Deathmatch: Source | Every kill, the same way as Team Fortress 2 | a start setting in Steam | try first |
| Double Action: Boogaloo | Every kill, the same way as Team Fortress 2 | a start setting in Steam | try first |
| Dino D-Day | Every kill, the same way as Team Fortress 2 | a start setting in Steam | try first |
| NEOTOKYO° | Every kill, the same way as Team Fortress 2 | a start setting in Steam | try first |

## After the game

| Game | What it tells us | Needs | |
|---|---|---|---|
| Deadlock | Every kill and death with its time, the score and who won, from deadlock-api.com, a community website | the pack from the store: that's saying yes to asking it with your Steam number | **done** |
| PUBG: BATTLEGROUNDS | Every kill with its exact time, from PUBG's own website | a free key from PUBG |  |
| Fortnite | Eliminations with their time, from the replay the game saves | replays switched on in the game |  |
| Tom Clancy's Rainbow Six Siege | Kills and rounds, from the replay the game saves | match replays switched on in the game |  |
| VALORANT | Kills and rounds, from Riot's website | Riot has to approve the app first |  |
| Teamfight Tactics | Where you finished and your team, from Riot's website | a key from Riot |  |
| Destiny 2 | Final scores only. The moments need picture recognition | a free key from Bungie |  |
| World of Tanks | Damage, kills and the result, from the replay the game saves | replays switched on in the game |  |
| World of Warships | The result, from the replay the game saves | replays switched on in the game | try first |
| Heroes of the Storm | Kills and deaths with their time, from the replay |  |  |
| Age of Empires II: Definitive Edition | Who won and who gave up, from the recorded game |  | try first |

## Needs picture recognition

No signal from the game was found, so the app has to read the screen.

**Kills, wins and losses (kill feed, score, victory and defeat screens):** ROB RUN, Crab Game, Marvel Rivals, Call of Duty®, Apex Legends™, Rust, Overwatch®, Dead by Daylight, Grand Theft Auto V Enhanced, ARC Raiders, EA SPORTS FC™ 27, Delta Force, WARDOGS, ARK: Survival Ascended, DayZ, Grand Theft Auto V Legacy, Battlefield™ 6, The Isle, NARAKA: BLADEPOINT, Unturned, Marathon, EA SPORTS FC™ 26, THE FINALS, ARK: Survival Evolved, NBA 2K27, Halo Infinite, Sea of Thieves, Call of Duty: Modern Warfare 4, Fall Guys, Albion Online, Star Citizen, Smite 2, Rogue Company, Evolve Stage 2, Arma 2: Operation Arrowhead, Guns of Icarus Online, Dirty Bomb, Robocraft, Natural Selection 2, DEAD OR ALIVE 6, Battlerite, Among Us, Chivalry: Medieval Warfare, The Jackbox Party Pack 6, Warface: Clutch, Spectre Divide, SMITE, Loadout, THE FINALS PLAYTEST, ROUNDS, UNO, Paladins, Battlefield: Bad Company™ 2, Arma 2, Blacklight: Retribution, Insurgency, Awesomenauts, The Jackbox Megapicker, The Ship, Infestation: The New Beginning, Happy Wars, Worms Revolution, Star Wars: Battlefront 2 (Classic, 2005), Titanfall® 2, ORION: Prelude, Predator: Hunting Grounds, The Jackbox Party Pack 8, Memoir '44 Online, Heroes & Generals, The Jackbox Survey Scramble, Ace of Spades, Ultra Street Fighter IV, SCP: Secret Laboratory, The Jackbox Party Pack, HAWKEN, The Jackbox Party Pack 7, Worms Crazy Golf, Drawful 2, Wreckfest, Vegas Infinite by PokerStars, Wreckfest Throw-A-Santa + Sneak Peek 2.0, Sportsfriends, Street Fighter V, FragPunk, ACE - Arena: Cyber Evolution, The Jackbox Party Pack 5, Cubemen, Archeblade, The Jackbox Party Pack 4, Race: The WTCC Game, Arma 2: DayZ Mod, Crucible, Battlefield™ 6 Open Beta, Arma 2: Free, The Cycle: Frontier, Quake Live, Gear Up, Highguard, Arma 2: Operation Arrowhead Beta (Obsolete), Colin McRae Rally, Dead or Alive 5 Last Round, GRID, Paladins - Public Test, Quake Champions, RACE: Caterham Expansion, Ridge Racer™ Unbounded, Rust - Staging Branch, SMITE - Public Test.

**Deaths, bosses and levels ("You died", boss bars, level finished):** Slay the Spire 2, AION 2, Limbus Company, Palworld, Cyberpunk 2077, Baldur's Gate 3, Red Dead Redemption 2, Left 4 Dead 2, HELLDIVERS™ 2, Geometry Dash, Project Zomboid, Hollow Knight: Silksong, Terraria, ELDEN RING, The Binding of Isaac: Rebirth, The Elder Scrolls V: Skyrim Special Edition, Valheim, Mount & Blade II: Bannerlord, tModLoader, Monster Hunter Wilds, MapleStory, Don't Starve Together, FINAL FANTASY XIV Online, R.E.P.O., Total War: WARHAMMER III, 7 Days to Die, Enshrouded, Phantom Blade Zero, Black Desert, Hollow Knight, Wuthering Waves, The Witcher 3: Wild Hunt — Remastered, Warhammer 40,000: Dawn of War IV, PEAK, Diablo IV, Genshin Impact, Honkai: Star Rail, Zenless Zone Zero, Old School RuneScape, RuneScape, Gears of War: E-Day, Starfield, DOOM: The Dark Ages, Assassin's Creed Black Flag Resynced, The Division 2, Watch Dogs: Legion, Alan Wake 2, Trackmania, Dragon Age: The Veilguard, Star Wars Jedi: Survivor, It Takes Two, Dead Space, Resident Evil Requiem, Monster Hunter: World, Phasmophobia, Lethal Company, Portal 2, Dying Light 2: Reloaded Edition, The Last of Us™ Part I, Far Cry® 3, Haste, Rise of the Tomb Raider, Horizon Forbidden West™ Complete Edition, London 2012: The Official Video Game of the Olympic Games, The Elder Scrolls V: Skyrim, Mirror's Edge, Tomb Raider, Risk of Rain 2, Assassin's Creed IV Black Flag, Far Cry® 3 Blood Dragon, Just Cause 2: Multiplayer Mod, Overcooked! 2, Bully: Scholarship Edition, Borderlands 2, Abiotic Factor, Just Cause 3, Sanctum 2, Cry of Fear, Horizon Zero Dawn™ Complete Edition, Tom Clancy's Ghost Recon Future Soldier, Just Cause 2, The Forest, BIT.TRIP Presents... Runner2: Future Legend of Rhythm Alien, No More Room in Hell, Monster Hunter Wilds: Ascendance Beta test, Dustforce, Beat Saber, Portal, Gunpoint, Half-Life 2, Crawl, Driver San Francisco, Subterror, Tiny Tina's Assault on Dragon Keep: A Wonderlands One-shot Adventure, Slender: The Arrival, Sir, You Are Being Hunted, Hitman: Absolution, SYNCED, NieR:Automata™, ENDLESS Dungeon™ – Closed Beta, Ghostbusters: Sanctum of Slime, skate., Super Splatters, Dead Space 2, Sven Co-op, Trine 2, Intralism, Hextech Mayhem: A League of Legends Story™, Hotline Miami, ZOMBI, Rayman Origins, Fallen Earth Classic, Killing Floor 2, Geometry Wars: Retro Evolved, Thief, Sniper Elite 3, Outlast, PAC-MAN Championship Edition DX+, Middle-earth™: Shadow of Mordor™, One-armed robber, DLC Quest, The Darkness II, Once Human, The First Descendant, Arma: Cold War Assault Remastered, Helltaker, The Binding of Isaac, Defiance, Monaco, Muse Dash, Space Hack, Half-Life 2 RTX, The Ship Single Player, Dead Island: Epidemic, Tomb Raider: Legend, Firefall, Loadout Campaign Beta, Tiny and Big: Grandpa's Leftovers, Human Fall Flat, Star Trek Online, DeadCore, OlliOlli, Prologue: Go Wayback!, 140, ACE COMBAT™ ASSAULT HORIZON Enhanced Edition, Call of Juarez Gunslinger, Deus Ex: Human Revolution - Director's Cut, ENSLAVED™: Odyssey to the West™ Premium Edition, How to Survive, Kane & Lynch: Dead Men, Kane & Lynch 2: Dog Days, La-Mulana, Lara Croft and the Guardian of Light, Lost Ark, MURDERED: SOUL SUSPECT™, NeuroVoider, Operation Flashpoint: Dragon Rising, Operation Flashpoint: Red River, Overlord, Overlord: Raising Hell, Overlord II, Platformines, Rise of the Argonauts, Sleeping Dogs™, Super Meat Boy.

**Nothing to spot, these just record:** Bongo Cat, TBH: Task Bar Hero, Stardew Valley, Sid Meier’s Civilization® VI, Football Manager 27, RimWorld, Probably Stolen - Cyberpunk Shopkeeper Sim, Hearts of Iron IV, Melvor Idle 2: A RuneScape Adventure, The Sims™ 4, Moon Sweepers, Garry's Mod, Dirt Town, Satisfactory, Dressmaker, Crusader Kings III, Schedule I, 奇兽杂货铺, Farming Simulator 25, Stellaris, Sid Meier's Civilization® V, Roblox, Anno 1800, Prison Architect, OpenTTD, Cities: Skylines, Space Engineers, Planet Coaster, Rocksmith® 2014 Edition - Remastered, Raft, Big Walk, Game Dev Tycoon, RollerCoaster Tycoon 3: Platinum!, Crazy Machines 2, GONE Fishing, Besiege, The Long Drive, theHunter Classic, DEEP SPACE WAIFU, Reus, Viscera Cleanup Detail: Santa's Rampage, Portal 2 - The Final Hours, The Lab, Hand Simulator, Aperture Desk Job, Planet Zoo, Papers, Please, SNOW, Shelter 2, TUG, House Flipper, Aperture Hand Lab, Grow Home, Contraption Maker, FEZ, Cities in Motion, Max Gentlemen, Universe Sandbox Legacy, Floating Point, Only If, Project Highrise, Hospital Tycoon, MirrorMoon EP, Pixel Piracy, Planar Conquest, The Ship Tutorial, Startopia.

**Tools, never recorded:** Wallpaper Engine, Crosshair X, OBS Studio, Blender, 3DMark, Movavi Video Converter 2024, Movavi Video Editor Plus 2021, LIV, Google Earth VR, YouTube VR, SKYBOX VR Video Player, VeeR VR.
