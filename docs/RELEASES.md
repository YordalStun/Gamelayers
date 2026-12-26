# Releases and updates

Updates come from this repository's **GitHub Releases**. Pushing code never updates anyone: that only
happens when a release is made on purpose.

## Making one

1. Write what's new under the first heading of `NEWS.md`, one plain line each. It goes on the release page
   and in the note the app shows after updating.
2. The name people see ("V0.2 beta") is in the file `VERSION_NAME`. The number that decides who updates is the build.
3. Any of these works:
   - GitHub → **Releases** → **Draft a new release**, new tag `build-<number>`, the branch as target, **Publish release**.
     The build then puts the files in, about 20 minutes later.
   - GitHub → **Actions** → **Build** → **Run workflow**, pick the branch, tick **Release it**. (GitHub shows
     this button once the workflow is on the default branch.)
   - Put the tag `build-<number>` on the commit. The number is the commit count, as in every build's name.
4. The build runs all its tests, then puts the release up. Every copy of Lobby Tapes updates to it within a few hours.

A release needs a higher build number than the last one. If a release turns out bad, delete it on GitHub: from
then on nobody new gets it. Copies that already have it get the next higher one.

## What's in one

| File | For |
|---|---|
| `Lobby-Tapes-Setup.exe` | What people download: the splash, then everything else |
| `LobbyTapes-<version>-full.exe` | The installer itself. Also works without internet |
| `update.json` | The list the app and the small setup read: build, news, and each file's size and fingerprint (SHA-256) |
| `LobbyTapesServer-…` | The crew server. Servers get it from here by themselves (`servers` in `update.json`) |

Videos go in a release of their own (tag `media-1`, `media-2`…), marked as a pre-release so it never counts as
the newest. `installer/media.json` lists them (name, tag, size, sha256). The setup and the app get what they
don't have yet and put it in `%LOCALAPPDATA%\LobbyTapes\media`, so an update doesn't bring big videos again.

1. `tools/make-media.py <folder> media-<number> <out>` with **all** the film's files in one folder. It writes the list
   and puts only what's new or changed into the out folder.
2. Make the pre-release with that tag and the files from the out folder. It has to be up **before** the app's release.
3. Commit `installer/media.json`, then make the app's release as above.

## How the app does it

- Looks 20 seconds after it opens and every 4 hours (`client/src/updater.cpp`). Off: **Settings › About › Update by itself**.
- Downloads in the background, waits while a game is open, carries on after a dropped line, and throws away a
  file that doesn't match its fingerprint (`client/src/update_fetch.cpp`).
- Big videos: a half-downloaded one carries on even when a newer version comes out. Checked videos are remembered
  (`updates\checked.json`), so a small update doesn't read them again. With more than 500 MB to get, 1 GB has to stay
  free, and if the drive fills up on the way the download is taken away again. A file can be 2 GB at most (GitHub's limit).
- Installs when the app is opened again, when nobody has used the PC for 5 minutes and its window is closed, or
  when someone presses **Restart to update**. The release's own small setup does it (`client/setup/main.cpp`).
- An update that doesn't get in is tried twice, then only when asked.
- `tests/windows_update.py` goes the whole way on a real Windows PC in every build, with a stand-in for GitHub.

## How the crew server does it

- `server/src/updater.cpp` looks, downloads, checks and unpacks. `server/src/versions.cpp` puts a version in place and takes
  it out again if it doesn't run. The program that was started stays, and starts the newer one beside itself (`main.cpp`).
- **An old program may be starting a new server**, so these have to keep working: `--worker <build>`, ending with code 75 when
  a newer version waits, the packages having one folder at the top, and the fields in `update/state.json`.
- What a crew sees is in `docs/SERVER.md`. `tests/server_update.py` goes the whole way in every build, on Windows and Linux.

## Not yet

- **Signing.** Windows warns about the setup because nobody vouches for it. That takes a code-signing certificate.
- Our own signature on `update.json`. Whoever can make a release on our GitHub decides what every PC and server runs. A
  signature with a key that isn't on GitHub would stop that.
