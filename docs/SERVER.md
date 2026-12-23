# Lobby Tapes server (self-hosted)

One program, `gl_server` (`gl_server.exe` on Windows). It keeps your crew's shared videos and
tells everyone who's online. It runs the same on Windows and Linux, on a PC that stays on or on a
small rented server.

## Start it

**Windows:** unpack `LobbyTapesServer-…-win64.zip` into a folder that can stay there, and start
`gl_server.exe`. If Windows asks about the firewall, allow it.

**Linux:** unpack the `.tar.gz`, install ffmpeg (`sudo apt install ffmpeg`), and run `./gl_server`.

The first start sets everything up by itself and shows **one line**, like

```
203.0.113.7/K7QF-9TMB-X4/ABCDEFGHJKLMNPQRSTUV
```

In Lobby Tapes on your PC, open **Crew**, paste the line under **Self-hosted**, and choose your name,
a user name, a password and the name of your crew. That makes you the owner. The line works once,
so nobody else can use it afterwards. Need it again before you've used it? `gl_server --setup-code`.

Everything else is in the app from then on, under **Crew › Admin**. Only you see those pages.

## Let your friends in

1. **Crew › Admin › Speed & address**: fill in the address friends use to reach your server.
   - Rented server: its name or its internet address.
   - At home: your home's internet address (search for "what is my IP") or a free name that follows it.
     In your router, forward port **8443 (TCP)** to the PC the server runs on.
2. **Crew**: press **Copy invite** and send the line to your friends. They paste it in the same place
   and pick their own name and password. Anyone with the line can join, until you press
   **New invite** under **Admin › People**.

A friend on the same home network as the server can use its local address. Friends elsewhere can't,
and the Overview page warns you while the address is a local one.

## What the Admin pages do

| Page | For |
|---|---|
| Overview | Who's online, what's being sent, space, how busy the machine is, warnings |
| People | Names, weekly space, new PC lines, one-time passwords, blocking a PC, removing someone, the invite |
| Storage | How much room shared videos get, how long they stay, deleting one |
| Encoding | Quiet hours in which shared games are made smaller, format, size, a speed test |
| Speed & address | The public address and speed limits |
| Log | Who changed what |

It starts with 5 places, 55 GB for shared videos (10 GB of that for full-quality clips), 9 GB a week
for each friend, and videos kept for 7 days. All of it can be changed.

**Encoding** is off until you switch it on under **Encoding**. Press **Try this server's speed** there first, to see
what the machine can keep up with. It then works between 01:00 and 07:00 by your clock, and waits while someone is
playing. Only the copies of whole games are made smaller. Clips keep their full quality and sound is never changed. It
needs ffmpeg: the Windows package has it, on Linux it comes from your system.

## Keep it running

**Linux (systemd):** put the program in `/opt/gamelayers`, make a user for it, and save this as
`/etc/systemd/system/gamelayers.service`:

```
[Unit]
Description=Lobby Tapes server
After=network-online.target

[Service]
User=gamelayers
ExecStart=/opt/gamelayers/gl_server --data /var/lib/gamelayers
StateDirectory=gamelayers
Restart=on-failure

[Install]
WantedBy=multi-user.target
```

Then `sudo systemctl enable --now gamelayers`. A service has no screen, so it never prints the owner's
line. Ask for it with `sudo -u gamelayers /opt/gamelayers/gl_server --data /var/lib/gamelayers --setup-code`.

**Windows:** Task Scheduler › Create Task › trigger **At startup**, action `gl_server.exe`, and tick
**Run whether user is logged on or not** and **Restart if the task fails**.

## Updating

Stop the server, replace the program, start it again. The data stays where it is, and an older server's
data is brought up to date by itself. App and server from the same build work best together. The app
says so when they differ.

## Backups and moving

Everything is in the data folder (`%ProgramData%\LobbyTapesServer` on Windows, `./gl-data` on Linux, or
what you give with `--data DIR`). Copy that folder while the server is stopped. It holds the server's
private keys, so keep the copy to yourself. If the address changes when you move, set the new one under
**Speed & address** and send your friends a new-PC line, or keep a name that follows the server.

## From the console

Useful when you can't get into the app:

```
gl_server --setup-code            the owner's line, while there's no owner yet
gl_server --new-device NAME       a line that connects a new PC for NAME (also if your own PC is gone)
gl_server --reset-password NAME   a one-time password for NAME
gl_server --make-owner NAME       give NAME the Admin pages
gl_server --invite                the line to send friends
gl_server --address HOST[:PORT]   the address friends connect to
gl_server --test-encoder          how fast this machine makes videos smaller
gl_server --list-users
gl_server --status
gl_server --port 8443             use another port
gl_server --help                  everything
```

Setup files (`.gl-cert`) from before still work: `gl_server --add-user NAME --group CREW` makes one, and
the app takes it under **I have a setup file** on the Connect screen.

## How it's kept safe

- The line you paste carries a fingerprint of the server's own certificate, so the app only talks to
  the server the line came from.
- Every PC gets its own key. Without one, the server only answers people who are joining.
- Wrong codes and passwords lock for 15 minutes after 5 tries.
- Passwords are stored scrambled on the server, and encrypted by Windows on each PC.
- Codes, passwords and keys are never written to the log.
