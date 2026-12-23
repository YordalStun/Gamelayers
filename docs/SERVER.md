# Lobby Tapes friend server

One program, `gl_server` (`gl_server.exe` on Windows). It runs the same on Windows and Linux.
Every build prints its build number, for example `0.1.0 build 57 (a1b2c3d)`. The client
shows the same number, and warns if the two don't match.

## First-time setup

Pick a folder for its data (default: `%ProgramData%\LobbyTapesServer` on Windows, `./gl-data` on Linux).

```
gl_server --init --host friends.example.net --host 203.0.113.7 --port 8443
```

This creates:
- `ca.pem` / `ca.key`: the server's own certificate authority. Keep `ca.key` private.
- `server.pem` / `server.key`: the HTTPS certificate, valid for every `--host` you gave.
- `admin.gl-cert`: the admin key file for the admin panel.

Then pair the admin panel (see `DESIGN.md` 8.3):
1. Open the admin panel on your PC with `admin.gl-cert`. It shows "waiting for approval".
2. On the server console run `gl_server --accept-admin`.
3. Add the printed secret to your authenticator app, and keep the 8 recovery codes safe.

## Run

```
gl_server --port 8443
```

Open TCP port 8443 in the firewall. On Windows, run it as a service with automatic restart,
for example with the built-in Task Scheduler ("At startup", "Restart on failure") or NSSM.

## Add your group (one group of 5)

```
gl_server --create-group Crew
gl_server --add-user sam  --group Crew --role owner
gl_server --add-user alex --group Crew
```

Each `--add-user` writes `setup/<name>.gl-cert` and prints a temporary password. Give the
friend both. The setup file works on one PC only: it binds to the first PC that signs in.
For a new PC, run `gl_server --new-device <name>`.

## Limits (decided sizing: 5 friends on a 100 GB disk)

| Setting | Value |
|---|---|
| Media cap | 55 GB |
| Weekly upload cap per friend | 9 GB (caps may total at most 45 GB) |
| Full-quality reserve | 10 GB |
| Retention | 7 days |

When a friend goes over their weekly cap, their oldest copy is removed (the client warns at 80%).

## Other console commands

```
gl_server --reset-password NAME
gl_server --set-cap NAME 11
gl_server --revoke FINGERPRINT
gl_server --list-users
gl_server --status
```
