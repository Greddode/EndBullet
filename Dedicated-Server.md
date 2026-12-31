# Running a game without a window

Any game made with EndBullet can run as a **dedicated server**: the same program the players start, with no window, no
graphics and no sound. It uses almost no processor while it waits (about 5% of one core for the multiplayer template with
nobody joined) and runs on a machine with no screen or graphics card.

```
./MyGame --server                 # headless, and hosts on port 7777
./MyGame --server 7000 --max-players 16 --password secret
./MyGame --headless               # no window, but it does not host (the game decides what to do)
```

`MyGame` is the program the editor's Export makes, or `ebplayer` when running a project from the editor's folder with
`EB_PROJECT=<project folder>`. Press Ctrl+C (or send SIGTERM) to stop it: scripts get their `stop` call and the game
shuts down in order.

| Option | What it does |
|---|---|
| `--headless` | no window, no graphics, no sound |
| `--server [port]` | `--headless` and `--host` together |
| `--host [port]` | host a multiplayer game as it starts (7777 unless given); also works with a window |
| `--max-players N` | most players with the host (8 unless given, 65 at most) |
| `--password TEXT` | what joiners must have set with `Network.SetPassword` |
| `--player-name TEXT` | the host's name in `Network.Players()` |

`EB_HEADLESS=1` in the environment is the same as `--headless`, and `EB_TICK_RATE=30` changes how many updates a second
it runs (60 to begin with, 5 to 240). A server that sends fewer updates costs less to host; the network's own rate is
set with `Network.SetTickRate`.

## What your scripts see

- The server is player 0, the host, as always. It has **no one at the keyboard**, so do not give it a character:
  `Network.IsDedicated()` is true on it.

```lua
if Network.IsHost() and not Network.IsDedicated() then add_player(0) end
```

  The Multiplayer template does this.
- Scripts run as on any machine, with `update`, physics, levels, `Save` and everything else. Input functions report
  nothing pressed.
- **Nothing is drawn.** Models, textures and sounds still load (so mesh colliders have their triangles), but
  nothing is uploaded to a graphics card and `Audio.play` does nothing. Do not put game rules in `draw`.
- A script error is written to the log and the console, never shown in a message box.
- `Network.PlayerCount()` and `Network.Players()` include the server, as player 0.

## Where the output goes

It prints its log to the console and to `log.txt` in the game's data folder. On Windows the release program has no
console of its own: when started from a Command Prompt or PowerShell it writes there.

## Limits

- Only the game's own program runs headless: the editor's Play mode always has a window.
- There is no remote console and no way to type commands to it. Put admin actions in a script (a message from a player
  you trust, a file it reads).
- Tested on Linux with two copies on one machine. Not yet tried on Windows or over the internet.
