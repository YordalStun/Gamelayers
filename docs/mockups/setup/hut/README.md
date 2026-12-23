# The hut (draft)

A cosy log hut in the glade at the end of the setup's forest path. The user walks in when they say yes to joining a crew.

- `get.py`: fetches the free models and textures (Poly Haven, CC0).
- `hut.py`: builds the hut and puts it in the glade. `forest2.blend` becomes `forest3.blend`.
- `path2.py`: the camera's way along the path, up to the hut, through the door and to the fire.
- `hutr.py`: renders pictures along that way. `SHADOW=1` makes the sun's shadow map.
- `look.py`: quick look at a rendered picture.

All of them run from the forest's working folder, next to the scripts in `docs/mockups/forest`.

Status: hut built, first test pictures look right. The walk, the new screens and the sound are being made.
What joining a crew needs from the app and server: `docs/CREW_JOIN.md`.
