# Packs that read the screen (a plan, nothing built)

The first idea for game packs, for the games that tell us nothing (`docs/GAMES.md`, "Needs picture recognition").
The packs that exist now are in `packs/` and described in `GAME_PACKS.md`; this would become another kind of source in them.

A **game pack** is a versioned folder of data that teaches Lobby Tapes how to detect a game and find its big moments. Packs are data only: no executable code is loaded from a pack in v1. This keeps packs small, safe and updatable without an app update.

---

## 1. Decisions that shape this spec

- **Publishers:** only the project owner publishes packs.
- **Integrity:** each pack has a **SHA-256 checksum manifest**. The app verifies it before loading. This detects corruption and accidental changes, but **does not prove who made the pack**. See section 9.
- **Marker sources:** game API where one exists; template matching for icons; manual markers. **No OCR in v1.**
- **Multiple games:** if two supported games run at once, the **focused** game is recorded.
- **Discord:** desktop app only. The Discord audio layer is not part of any pack.

---

## 2. Folder layout

```
packs/
  valorant/
    pack.json            # identity, compatibility, matching rules for detection
    regions.json         # screen regions, as fractions of the frame
    rules.json           # what each template means and how to match it
    templates/           # PNG reference images
      kill_feed/
        ace.png
        headshot.png
      round/
        round_win.png
    tests/
      clip_01.mp4        # short clip recorded in the game
      clip_01.expect.json  # expected markers for that clip
    manifest.sha256      # checksum of every file above (see section 9)
  league-of-legends/
    pack.json
    api.json             # API adapter settings
    manifest.sha256
```

Rules:
- Paths inside a pack are relative and use forward slashes.
- File names are lowercase with underscores.
- A pack must not contain executables, scripts, or files outside its folder.

---

## 3. pack.json

```json
{
  "schema": 1,
  "id": "valorant",
  "name": "VALORANT",
  "version": "1.0.0",
  "min_app_version": "1.0.0",
  "detection": {
    "process_names": ["VALORANT-Win64-Shipping.exe"],
    "window_titles": ["VALORANT"],
    "window_class_names": []
  },
  "capture": {
    "reference_resolution": [1920, 1080],
    "supported_aspect_ratios": ["16:9"]
  },
  "marker_sources": ["template"],
  "notes": "Kill feed and round banners only."
}
```

| Field | Required | Meaning |
|---|---|---|
| `schema` | yes | Version of this file format. Starts at 1. |
| `id` | yes | Lowercase, unique, matches the folder name. |
| `version` | yes | Semantic version of the pack content. |
| `min_app_version` | yes | Oldest app that can run this pack. |
| `detection.process_names` | yes | Any one match starts detection. Case-insensitive. |
| `detection.window_titles` | no | Used to disambiguate when process names are shared. |
| `capture.reference_resolution` | yes | Resolution that `regions.json` fractions were measured at. |
| `marker_sources` | yes | Any of `api`, `template`. Manual markers are always available. |

### 3.1 Detection rules

- A game is "running" when a listed process exists **and** a window is visible.
- A game is "focused" when its window is the foreground window.
- If two packs match, the focused one wins. If neither is focused, the first started wins.

---

## 4. Regions (regions.json)

Regions define where to look on screen. Coordinates are fractions of the frame, so they work at any resolution.

```json
{
  "schema": 1,
  "regions": {
    "kill_feed": { "x": 0.74, "y": 0.02, "w": 0.25, "h": 0.30 },
    "round_banner": { "x": 0.35, "y": 0.10, "w": 0.30, "h": 0.12 }
  }
}
```

- `x`, `y`, `w`, `h` are in the range 0.0 to 1.0.
- The region must lie inside the frame.
- Templates are matched at the frame's real resolution. The app scales the template by the ratio of the real resolution to `reference_resolution`, and rejects the match if the scale is outside 0.8–1.25. If the scale is outside that range, the pack shows "unsupported resolution" for that session.

---

## 5. Rules (rules.json)

Each rule ties a template to a marker.

```json
{
  "schema": 1,
  "matching": {
    "method": "normalized_cross_correlation",
    "scan_interval_ms": 250,
    "grayscale": false
  },
  "rules": [
    {
      "id": "ace",
      "region": "kill_feed",
      "template": "templates/kill_feed/ace.png",
      "threshold": 0.90,
      "cooldown_ms": 3000,
      "marker": { "label": "Ace", "source": "template", "weight": "high" }
    },
    {
      "id": "headshot",
      "region": "kill_feed",
      "template": "templates/kill_feed/headshot.png",
      "threshold": 0.92,
      "cooldown_ms": 1500,
      "marker": { "label": "Headshot", "source": "template", "weight": "normal" }
    }
  ]
}
```

| Field | Meaning |
|---|---|
| `threshold` | Minimum match score, 0.0 to 1.0. A higher value gives fewer false hits. |
| `cooldown_ms` | After a hit, the same rule is ignored for this long. Prevents one kill from creating many markers. |
| `weight` | `high`, `normal` or `low`. Used by the highlight keeper to choose which markers to keep. |
| `scan_interval_ms` | How often the region is checked. Default 250 ms. |

Matching rules:
- Only the rule's own region is searched, never the full frame, to save CPU.
- A marker is written once per hit, with the time of the frame that matched.
- Matching runs on a worker thread and must stay under 2 ms per region per frame. If it cannot, it skips frames and logs the count.

---

## 6. API adapters (api.json)

Some games expose events. An adapter maps those events to markers.

```json
{
  "schema": 1,
  "adapter": "league_live_client",
  "endpoint": "https://127.0.0.1:2999/liveclientdata/eventdata",
  "poll_interval_ms": 1000,
  "event_map": {
    "ChampionKill": { "label": "Kill", "source": "api", "weight": "high" },
    "Multikill": { "label": "Multi-kill", "source": "api", "weight": "high" }
  }
}
```

- Adapters are **built into the app** (one per supported API). A pack only chooses which adapter to use and maps its events.
- The app never sends data to an adapter endpoint outside `127.0.0.1` or the game's own local API.
- Each event is keyed by its ID, so the same event is never recorded twice.

Known adapters for v1:
- `league_live_client`: League of Legends local live client data.
- `cs2_gsi`: Counter-Strike 2 Game State Integration (the game sends JSON to a local listener set up by the app).

---

## 7. Markers written by a pack

Every marker a pack writes has the same shape as in `DESIGN.md` section 4.1, plus:

```json
{
  "source": "template",
  "pack": "valorant",
  "pack_version": "1.0.0",
  "rule": "ace",
  "score": 0.94
}
```

Storing the pack and rule lets a bad rule be found and removed later.

---

## 8. Testing a pack

Each pack ships with **at least 5 test clips**, each with an expected-marker file:

```json
{
  "clip": "clip_01.mp4",
  "resolution": [1920, 1080],
  "expected": [
    { "rule": "ace", "time_ms": 12340, "tolerance_ms": 500 },
    { "rule": "headshot", "time_ms": 45010, "tolerance_ms": 500 }
  ],
  "max_false_positives": 1
}
```

- A pack passes when, across all its clips, at least **95%** of expected markers are found within their tolerance, and no clip produces more than `max_false_positives` (default **1**) extra markers.
- Tests run on the Linux build machine under Wine for the logic, and on a Windows machine for real-clip matching.
- A pack is not published until its tests pass.

---

## 9. Distribution and integrity

- Packs are published by the project owner to a server endpoint.
- The app downloads a pack, checks its `manifest.sha256` against the files, and only then loads it.
- **Decision:** the manifest is **not signed** in v1. The app verifies checksums only.

> **Known risk (accepted):** a checksum does not stop someone who controls the download server from replacing a pack and its manifest together. Packs are data only, with no code, so the damage is limited to bad markers, not malware. Adding a signature later is a small change if this becomes a concern.

Update flow:
1. App checks the server for pack versions once a day, and on startup.
2. A newer pack is downloaded to a staging folder.
3. Checksums are verified. If they fail, the update is discarded.
4. The app swaps the pack in when no game is running for that pack.
5. The old version is kept for one update, so it can be rolled back.

---

## 10. Failure handling

- **Unsupported resolution:** the pack is disabled for that session, a notice appears, and the game is still recorded.
- **Bad template file:** the rule is skipped and logged. Other rules still run.
- **Adapter endpoint not reachable:** the adapter retries every 5 s. Template markers still work.
- **Pack checksum fails:** the pack is not loaded. The previous version stays active.

---

## 11. Open questions

1. **Pack server:** where are packs hosted, and how is the owner's upload done?
3. **Template count:** how many reference images per game are enough before a pack ships? Needs testing on real clips.
4. **Riot and developer terms:** check each game's terms before shipping an adapter. Some games restrict data use or local APIs.
