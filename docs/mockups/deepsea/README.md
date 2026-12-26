# Deep Sea theme pack (second drafts, full-quality render running)

The second theme pack. Every page is a place under water, each deeper than the last. It uses the same rules as Forest: the in-game badge keeps its size and place, sound plays only while the window is in use, and never in a game.

While any video plays in the app, every theme sound is muted.

| Page | Place | Sound |
|---|---|---|
| Library | Sunlit shallows, ripples of light on sand | Soft deep water, a few bubbles |
| Game | Coral reef with anthias and chromis | Soft water, bubbles |
| Match | Shipwreck | Low hum, creaking hull |
| Crew | Black smoker vents with tube worms | Deep rumble, slow bubbles |
| Settings | Kelp forest with sea nettles | Quiet water, a far-off whale |

| Page change | How it hides the switch |
|---|---|
| Library / Settings | A rush of bubbles |
| Library / Game | A shoal of sardines |
| Game / Match | The light goes, the wreck appears |
| Library / Crew | One long fall |
| Game / Crew | A huge sea nettle jellyfish |
| Match to Crew | A silt cloud that starts to glow |
| Crew to Match | Vent smoke |
| Game / Settings | Sunbeams |
| Match / Settings | One giant bubble |
| Crew / Settings | A manta ray |

In game: coral and a small fish on the normal badge. Shark teeth count the kills for Quadra, Pentakill and Ace.

The app's purple-black panels become deep navy in this theme.

## Changed after the first drafts

The first drafts looked too much like a cartoon, and the sound had a crackle and static in it.

- Corals, fish, jellyfish, vents and kelp now follow real species.
- Light on the sand and the sunbeams come from the same moving waves.
- The reef crackle, the fire and the water hiss are gone.

## How the drafts are made

1. `get.py` and `get2.py` fetch the models, `patterns.py` draws the coral skin, `build.py` builds the world. `render.py` renders one still picture per place, with the sunlight kept apart.
2. `creatures.py` and `cuts.py` render the fish, jellyfish and coral cut-outs.
3. `waves.py` works out how real waves bend sunlight. `water.py` uses that for the light on the sand, the sunbeams and the surface seen from below. `life.py` adds fish, bubbles and smoke. `loops.py` saves 10 seconds of each place.
4. `ui.py` lays the real client screens on top. `screens.py`, `moves.py` and `extras_sea.py` make the clips. `sound.py` makes the sound.
5. `all.sh` runs step 4, `mux.sh` joins picture and sound. `review/index.html` is the approval page.
6. `resize/` draws the page changes at other window sizes and checks them for jumps.
7. `hqs.sh` renders the full-quality stills at 2560 x 1440 and `hql.sh` turns them into moving water at 30 pictures a second. Both can be stopped and started. Run `HQ=1 python waves.py` first.

`extras_sea.py` and `sound.py` reuse files from `../forest`.

## Sources

- Ship, cannon, chest, barrel, rock and sand models and textures: Poly Haven, CC0.
- Coral, kelp, fish, jellyfish, vent and manta ray: made from scratch.
- Sound: made from scratch. It uses no noise layer, so there is no hiss. `hiss.py` measures that.
