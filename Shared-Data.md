# Shared data blocks

Entities, `Network.Set` values (4 KB) and messages cover most games. For state that is bigger, or is not entities (a simulation's tables, a map, a save of the world), the host can share **data blocks**: named bytes that every player holds a copy of.

```lua
-- the host
Network.SetData("empire", world_state_as_bytes)          -- up to 512 MB, 32 blocks
Network.PatchData("empire", offset, new_bytes)           -- change a few bytes inside it
-- a player (after joining)
Events.on("network.data", function(name) ... end)        -- a block is complete and as the host has it
if Network.DataReady() then local state = Network.GetData("empire") end
```

C: `Network_SetData`, `Network_PatchData`, `Network_GetData` (a pointer, no copy), `Network_DataReady`, `Network_DataVersion`, `Network_DataChecksum`, `Network_VerifyData`, `Network_SetDataRate`.

**How it travels.** A block is cut into 4 KB chunks with a checksum each. The host remembers the checksum of every chunk each player holds, so it sends only the chunks that differ: a changed block costs what changed
(patching 100 bytes of a 2 MB block cost about 4.7 KB), and a player who joins late, holding nothing, is sent all of it, a little every network tick (1 MB a second to each player by default; `Network.SetDataRate`)
so the game is not held up. Joining finishes first (`network.connected`); `Network.DataReady()` turns true when everything the host had is here, and `network.data` fires as each block completes.
10 MB reached a late player in about 150 frames at 4 MB/s.

**Checking.** When a block has all arrived its whole checksum is compared with the host's; on a difference the player sends what it holds and the host sends back only the chunks that differ.
`Network.VerifyData()` does the same on request (for example after the game suspects a bug). Blocks stay across level changes; a player who leaves loses them.

Offline everything works on this machine alone. Only the host sets, patches or removes a block. `GetData` in Lua copies the bytes; keep a big block in C if you read it every frame.
