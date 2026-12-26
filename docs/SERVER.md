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

## When strangers knock

An open port gets found. An address nobody has signed in from is blocked when it connects more than 60 times a minute:
15 minutes, then an hour, then a day. It's hung up on before the server does any work. All strangers together never take
more than half the server. Friends who signed in in the last day, and your own network, are never blocked. Overview says
when somebody is blocked now, **Log** keeps who it was, and starting the server again forgives everybody.

Five wrong passwords or codes lock an address out of signing in for 15 minutes, as always. This doesn't stop a flood that
fills your whole internet line; only your provider can. Some routers show every visitor as the router itself: then the
server can't tell them apart, and only the wrong tries count.

## What the Admin pages do

| Page | For |
|---|---|
| Overview | Who's online, what's being sent, space, how busy the machine is, warnings |
| People | Names, weekly space, new PC lines, one-time passwords, blocking a PC, removing someone, the invite |
| LAN Mode | For a LAN party: everyone's games in full quality, straight to this server. See below |
| Storage | How much room shared videos get, how long they stay, deleting one or several |
| Encoding | Quiet hours in which shared games are made smaller, format, size, a speed test |
| Speed & address | The public address and speed limits |
| Log | Who changed what |

It starts with 5 places, 55 GB for shared videos (10 GB of that for full-quality clips), 9 GB a week
for each friend, and videos kept for 7 days. All of it can be changed.

**Encoding** is off until you switch it on under **Encoding**. Press **Try this server's speed** there first, to see
what the machine can keep up with. It then works between 01:00 and 07:00 by your clock, and waits while someone is
playing. Only the copies of whole games are made smaller. Clips keep their full quality and sound is never changed. It
needs ffmpeg: the Windows package has it, on Linux it comes from your system.

## LAN Mode

For a LAN party. The server keeps everyone's original recordings, in full quality.

1. Run the server on a PC with a big drive, on the same network as everyone else. A cable is much faster
   than Wi-Fi.
2. To keep the videos on another drive, start it with `gl_server --data D:\LobbyTapes`. Do that the first
   time you start it: everything about the crew lives in that folder.
3. Everyone joins the crew as usual and has the newest Lobby Tapes.
4. **Crew › Admin › LAN Mode**: switch it on. Within half a minute the app opens its Crew screen on every PC it's
   connected to and says "You are now in LAN Mode". Whoever is in a game sees it right after.
5. The LAN Mode page shows for every PC how it's connected (cable or Wi-Fi, and how fast) or what's wrong, what's
   still being sent, and how much fits on the drive.

From then on:

- Every PC of the crew on that network sends its original recording as soon as a game ends, also while the next
  one is running (then a little slower, to leave room for the game).
- The size limit, weekly shares, speed limits, quiet hours and cleaning up don't apply to these videos. The server
  only stops when 2 GB are left on the drive.
- They have a small **LAN** tag in the app. They stay until you delete them: **Storage** has a box to tick
  next to each video.
- A game that hasn't been sent yet isn't removed or made smaller on its own PC, for up to two weeks.

Highest quality is about 11 GB an hour for each person: five people for 24 hours is about 1.3 TB.

**Someone isn't found?** The server listens on port **8443, TCP and UDP**. When Windows asks about the firewall, allow
private networks. The rule Windows makes then covers both. Guest Wi-Fi often keeps PCs apart: use the normal one, or a cable.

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

The server updates itself. It looks at our releases on GitHub a minute after it starts and every 4 hours, and
changes over when nobody in the crew is in a game and no video is on its way. Never in LAN Mode. It's away for a
few seconds, and videos on their way carry on afterwards.

In the app, **Crew › Admin › Overview › Server version** shows what it runs and what's new. **Update now** does it straight
away. Turn **Update by itself** off if you'd rather always press the button.

- The app can only say "update". What to get and from where is fixed in the server: the newest release of our own
  project, checked against its fingerprint.
- A new version has to run for a little while before the old one is thrown away. If it doesn't, the server goes back
  by itself, database included, and Overview and Log say so. That version isn't tried again unless you press the button.
- On Windows the files change where they are, so the firewall keeps letting the server through. The server needs to be
  allowed to write in its own folder: don't put it in `Program Files`. On Linux new versions live in `program` in the
  data folder, and the program you installed starts them. The service file above needs no change.

**Servers from build 231 and before can't do this yet.** Replace those by hand one last time: stop the server, replace the
program, start it again. The data stays where it is and is brought up to date by itself. By hand always works,
also later: the newest one wins.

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
