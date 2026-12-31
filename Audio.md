# Audio

Sounds can be heard from where they are, and the player can turn groups of sounds up and down.

## Buses (volume groups)

Every sound plays on a **bus**: `master`, `music`, `sfx`, `voice`, `ambient` or `ui`. A bus volume (0 to 1) multiplies every sound on it, and `master` multiplies all of them. Build an options screen on these:

```lua
Audio.SetBusVolume("music", 0.5)
Audio.SetBusMuted("sfx", true)
print(Audio.BusVolume("music"))
```

Bus volumes and mutes are **remembered between runs** by the engine: they are saved a moment after a change and when the
game stops, and loaded when it starts, so an options screen needs no saving code. The file (`audio.cfg`, plain text) lives
in the game's data folder next to its saves (in the editor, the project's `.saves` folder). `Audio.SaveSettings()` writes
it now, `Audio.LoadSettings()` reads it again, and `Audio.ResetBuses()` puts every bus back to full volume and unmuted
(a "Reset to defaults" button).

The finished mix has a limit on loudness: while it is louder on average than usual music (above -14 dB), all of it is turned down, and it never goes over full scale. Normal and quiet sounds, and short hits, are not changed. The computer's own volume is applied after that; the engine never changes it.

## Playing sounds

Sound files (`.wav`, `.ogg`, `.mp3`, `.flac`) are found in the project folder.

```lua
Audio.Play("sounds/click.wav", "ui", 1)                          -- the same in both ears
local h = Audio.PlayAt("sounds/hit.wav", pos, "sfx", 1, 2, 40)   -- position, bus, volume, near distance, far distance
Audio.PlayLoop("sounds/fire.wav", pos, "ambient", 1, 2, 30)      -- until Audio.Stop(handle)
Audio.SetPosition(h, newpos)   Audio.Stop(h)   Audio.IsPlaying(h)
Audio.PlayMusic("music/town.ogg", 2.0)   -- fades in over 2 s while the old track fades out
Audio.StopMusic(1.0)
```

Inside the near distance a sound is at full volume; it fades to silence at the far distance. A sound is panned left or right by where it is from the listener, which is the entity with an **AudioListener** component (put it on the player's head), or the main camera if there is none.

## Sources in the scene

Add an **AudioSource** component to any entity (a campfire, a waterfall, a door): choose the sound, bus, volume, pitch, Loop, Spatial and the near and far distances (Linear fades straight down, Inverse is loud near and drops fast). It starts when the game starts (Play On Start) and follows its entity. From Lua: `Audio.PlaySource(entity)`, `Audio.StopSource(entity)`.

Up to 48 sounds play at once; when more are asked for, the quietest one-shot is replaced. A computer with no sound device runs the game silently.
