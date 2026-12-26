# The new opening, rendered in 4K on someone's own PC

A folder to unzip and open, made like the walk's (`docs/mockups/setup/pc` on the setup branch). `RENDER.bat` gets portable
Blender and the scans, `run.py` runs the test, the render and the video, and carries on where it stopped. `open.py` runs
inside Blender: it is `../shot.py` on the graphics card. `film.py` adds mist and film colours and writes two videos: one to
look at and one with every light level, for the finishing here (`../join.py` does the same for the pictures made here).

`pack.py` builds the folder, `urls.py` the list of downloads (`files.json`, all CC0: Poly Haven, ambientCG). The scene and
the light map aren't in here. `.github/workflows/opening-folder.yml` opens it on a Windows PC with a cube instead.
