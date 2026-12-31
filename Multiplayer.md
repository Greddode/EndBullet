# Multiplayer

Up to 65 players in one game, over the internet or a local network. One player **hosts**: their machine runs the game
that counts. The others **join** and see what it shows them. There is no server to rent and no account to make.

To try it, make a new project from the **Multiplayer** template. In the **Game** panel set **Players** to 2 or more and
press Play: the editor hosts, and each other player gets a window of their own on your computer.

## The idea

- The host is player 0. The others are 1 and up.
- With no network at all, you are player 0 and the host of a game with one player. So the same scripts run a
  single-player game, the host and those who join. You do not write the game twice.
- The host decides everything. The others ask it, with messages.
- One exception: a player's own character moves on their own machine, so it answers the keys without delay.

## Hosting and joining

```lua
Network.SetPlayerName("Ann")
Network.Host(7777, 8)                    -- port, and the most players (with the host)
Network.Join("192.168.1.20", 7777)       -- an address or a name
Network.Leave()
```

`Join` returns at once. What happened comes as an event:

```lua
Events.on("network.connected", function() end)               -- the level and everything on it are here
Events.on("network.disconnected", function(reason) end)      -- could not join, left, or the host is gone
Events.on("network.joined", function(player, name) end)      -- someone else came
Events.on("network.left", function(player, name, reason) end)
```

To list the games on the local network:

```lua
Events.on("network.found", function(game)
    print(game.title, game.players, game.max_players, game.address, game.port)
end)
Network.Search(7777)
```

`Network.SetPassword` before hosting or joining keeps strangers out. `Network.Players()` gives everyone's number, name
and ping. `Network.Kick(player, reason)` removes one. A player whose machine stops answering counts as gone after 20
seconds.

Only machines with the same project name and version can join each other.

**Over the internet** the host's router has to forward the port (UDP) to their computer. The engine has no relay that
gets around this.

## Sharing entities

Add a **NetworkEntity** component to what every player should see.

- Entities in the scene are matched up by themselves.
- To place one while playing, put NetworkEntity on the top entity of a **prefab** and place it on the host:

```lua
local e = Network.Spawn("assets/prefabs/player.prefab", vector3(0, 1, 0), { owner = player })
```

It appears for everyone, and for those who join later. What the host destroys goes everywhere. An entity made while
playing without a prefab cannot be shared.

| Field | What it does |
|---|---|
| `owner_moves` | the player it belongs to decides where it is; for characters. Off: the host does |
| `sync_transform`, `sync_scale` | share where it is and how it is turned; its size |
| `smooth` | glide between updates |
| `components` | components whose fields the host shares, by name: `Health, Light` |
| `owner_components` | the same for ones its owner decides: `Animator` |
| `rate` | updates a second at most (0: every network tick, 30 a second) |
| `far_distance` | further than this from a player's own character they get one update a second (0: never) |
| `max_speed` | with `owner_moves`: the host refuses faster movement, falling included (0: not checked) |
| `keep_without_owner` | it stays when its owner leaves the game, and the host has it |

Only what changed is sent. Physics and character controllers leave an entity alone on the machines that only watch it.

## Whose is it

Every script runs on every machine. Ask before acting:

```lua
function Player.update(self, dt)
    if not Network.IsMine(self.entity) then return end     -- only its own player reads the keys
    ...
end

function Door.update(self, dt)
    if not Network.IsHost() then return end                -- only the host decides when it opens
    ...
end
```

`Network.SetOwner(entity, player)` (host) gives an entity away. `Network.Teleport(entity, position)` puts it somewhere
with no gliding, also when another player owns it.

## Named values

For health, scores and the like. The host sets them, everyone can read them, and late joiners get them.

```lua
Network.Set(self.entity, "health", 80)            -- on a shared entity
Network.Set(nil, "round", 3)                      -- on the game
Network.Get(self.entity, "health", 100)           -- 100 if it was never set

function Player.on_network_changed(self, name, value, old) end     -- on the entity's script
Events.on("network.changed", function(entity, name, value, old) end)
```

A value is a number, text, true or false, or a table of those, up to 4 KB.

## Messages

```lua
Network.On("open_door", function(sender, id)      -- on the host
    local door = Network.EntityFromId(id)
    -- check that the sender may do this, then do it
end)
Network.SendHost("open_door", Network.EntityId(door))     -- on any machine; the host's own come straight back
```

`Network.SendAll(name, ...)` and `Network.SendTo(player, name, ...)` go from the host to the others. Messages always
arrive, and in order. Entities have different numbers on each machine, so send `Network.EntityId(entity)`.

To run a function of an entity's script on another machine, start its name with `net_`:

```lua
function Player.net_wave(self, sender) end

Network.CallAll(self.entity, "wave")              -- host: on every machine
Network.CallOwner(self.entity, "wave")            -- host: on its owner's
Network.CallHost(self.entity, "wave")             -- on the host
```

**Do not trust what you are sent.** Anyone can change their copy of the game. On the host treat each message as a
request: check the types, the distance, the price, and only then do it.

## Levels

When the host calls `Level.load("scenes/two.scene")`, everyone follows. Someone who joins goes to the level the host is
on first. A level made by code raises `network.level` with its name on the others, and they load it the same way as the
host did: `Level.load(name, { build = ... })`.

## Testing

- **Players** in the Game panel (or `ebeditor <project> --play --players 3`). The other windows play the project as it
  is saved, without sound. A game with C code needs its program built first; Export does that.
- `Network.Simulate(100, 20, 5)` makes the connection bad on purpose: 100 ms and up to 20 more each way, 5 % lost.
- `Network.BytesPerSecond()` tells what it costs. At most 256 KB a second of entity updates go to each player.
- Two copies of a game can be started joined: `EB_NETWORK=host:7777` and `EB_NETWORK=join:127.0.0.1:7777` in their
  environment.

## In other languages

JavaScript has the same functions under the same names, and in visual scripts those with plain parameters are nodes. A game in C
uses [`engine/network.h`](https://github.com/Greddode/EndBullet/blob/main/engine/include/engine/network.h).

## What it does not do

- Nothing is encrypted. The password is not sent, but what is said in a game can be read on the way.
- IPv4 only, and no relay or matchmaking.
- No rollback or prediction beyond "your own character moves at once". Shared physics objects are moved by the host,
  so pushing one feels as slow as the ping.
- A server with no player at all is a dedicated server: start the game's program with `--server` (see the Dedicated-Server page).
- When the host leaves, the game ends for the others.
