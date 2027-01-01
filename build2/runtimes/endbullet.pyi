# What scripts can call, for editors: completion, and what every function takes and gives.
# Generated from the engine's script API: do not edit.
from typing import Any, Callable, Iterator, Literal, Sequence, overload

Entity = int
"""An entity's number. No entity is None."""

class Vector2:
    x: float
    y: float
    @overload
    def __init__(self, x: float = ..., y: float = ...) -> None: ...
    @overload
    def __init__(self, parts: Vector2 | Vector3 | Vector4 | Quaternion | Color | Sequence[float] | dict[str, Any], /) -> None: ...
    def copy(self) -> Vector2: ...
    def __len__(self) -> int: ...
    def __iter__(self) -> Iterator[float]: ...
    def __getitem__(self, part: int | str) -> float: ...
    def __setitem__(self, part: int | str, value: float) -> None: ...
    def length(self) -> float: ...
    def normalized(self) -> Vector2: ...
    def dot(self, other: _Vector2) -> float: ...
    def distance(self, other: _Vector2) -> float: ...
    def lerp(self, other: _Vector2, t: float) -> Vector2: ...
    def __neg__(self) -> Vector2: ...
    def __add__(self, other: _Vector2) -> Vector2: ...
    def __radd__(self, other: _Vector2) -> Vector2: ...
    def __sub__(self, other: _Vector2) -> Vector2: ...
    def __rsub__(self, other: _Vector2) -> Vector2: ...
    def __mul__(self, other: float | _Vector2) -> Vector2: ...
    def __rmul__(self, other: float | _Vector2) -> Vector2: ...
    def __truediv__(self, other: float | _Vector2) -> Vector2: ...
    def __rtruediv__(self, other: float | _Vector2) -> Vector2: ...

class Vector3:
    x: float
    y: float
    z: float
    @overload
    def __init__(self, x: float = ..., y: float = ..., z: float = ...) -> None: ...
    @overload
    def __init__(self, parts: Vector2 | Vector3 | Vector4 | Quaternion | Color | Sequence[float] | dict[str, Any], /) -> None: ...
    def copy(self) -> Vector3: ...
    def __len__(self) -> int: ...
    def __iter__(self) -> Iterator[float]: ...
    def __getitem__(self, part: int | str) -> float: ...
    def __setitem__(self, part: int | str, value: float) -> None: ...
    def length(self) -> float: ...
    def normalized(self) -> Vector3: ...
    def dot(self, other: _Vector3) -> float: ...
    def distance(self, other: _Vector3) -> float: ...
    def lerp(self, other: _Vector3, t: float) -> Vector3: ...
    def __neg__(self) -> Vector3: ...
    def __add__(self, other: _Vector3) -> Vector3: ...
    def __radd__(self, other: _Vector3) -> Vector3: ...
    def __sub__(self, other: _Vector3) -> Vector3: ...
    def __rsub__(self, other: _Vector3) -> Vector3: ...
    def __mul__(self, other: float | _Vector3) -> Vector3: ...
    def __rmul__(self, other: float | _Vector3) -> Vector3: ...
    def __truediv__(self, other: float | _Vector3) -> Vector3: ...
    def __rtruediv__(self, other: float | _Vector3) -> Vector3: ...
    def cross(self, other: _Vector3) -> Vector3: ...

class Vector4:
    x: float
    y: float
    z: float
    w: float
    @overload
    def __init__(self, x: float = ..., y: float = ..., z: float = ..., w: float = ...) -> None: ...
    @overload
    def __init__(self, parts: Vector2 | Vector3 | Vector4 | Quaternion | Color | Sequence[float] | dict[str, Any], /) -> None: ...
    def copy(self) -> Vector4: ...
    def __len__(self) -> int: ...
    def __iter__(self) -> Iterator[float]: ...
    def __getitem__(self, part: int | str) -> float: ...
    def __setitem__(self, part: int | str, value: float) -> None: ...
    def length(self) -> float: ...
    def normalized(self) -> Vector4: ...
    def dot(self, other: _Vector4) -> float: ...
    def distance(self, other: _Vector4) -> float: ...
    def lerp(self, other: _Vector4, t: float) -> Vector4: ...
    def __neg__(self) -> Vector4: ...
    def __add__(self, other: _Vector4) -> Vector4: ...
    def __radd__(self, other: _Vector4) -> Vector4: ...
    def __sub__(self, other: _Vector4) -> Vector4: ...
    def __rsub__(self, other: _Vector4) -> Vector4: ...
    def __mul__(self, other: float | _Vector4) -> Vector4: ...
    def __rmul__(self, other: float | _Vector4) -> Vector4: ...
    def __truediv__(self, other: float | _Vector4) -> Vector4: ...
    def __rtruediv__(self, other: float | _Vector4) -> Vector4: ...

class Quaternion:
    x: float
    y: float
    z: float
    w: float
    @overload
    def __init__(self, x: float = ..., y: float = ..., z: float = ..., w: float = ...) -> None: ...
    @overload
    def __init__(self, parts: Vector2 | Vector3 | Vector4 | Quaternion | Color | Sequence[float] | dict[str, Any], /) -> None: ...
    def copy(self) -> Quaternion: ...
    def __len__(self) -> int: ...
    def __iter__(self) -> Iterator[float]: ...
    def __getitem__(self, part: int | str) -> float: ...
    def __setitem__(self, part: int | str, value: float) -> None: ...
    def length(self) -> float: ...
    def normalized(self) -> Quaternion: ...
    def dot(self, other: _Quaternion) -> float: ...
    def __neg__(self) -> Quaternion: ...
    @overload
    def __mul__(self, other: Quaternion) -> Quaternion: ...
    @overload
    def __mul__(self, other: Vector3) -> Vector3: ...

class Color:
    r: int
    g: int
    b: int
    a: int
    @overload
    def __init__(self, r: float = ..., g: float = ..., b: float = ..., a: float = ...) -> None: ...
    @overload
    def __init__(self, parts: Vector2 | Vector3 | Vector4 | Quaternion | Color | Sequence[float] | dict[str, Any], /) -> None: ...
    def copy(self) -> Color: ...
    def __len__(self) -> int: ...
    def __iter__(self) -> Iterator[int]: ...
    def __getitem__(self, part: int | str) -> int: ...
    def __setitem__(self, part: int | str, value: float) -> None: ...

vector2 = Vector2
_Vector2 = Vector2 | Sequence[float] | dict[str, float]
vector3 = Vector3
_Vector3 = Vector3 | Sequence[float] | dict[str, float]
vector4 = Vector4
_Vector4 = Vector4 | Sequence[float] | dict[str, float]
quaternion = Quaternion
_Quaternion = Quaternion | Sequence[float] | dict[str, float]
color = Color
_Color = Color | Sequence[float] | dict[str, float]

# A field of a component: it gives a vector, and takes a list or a dict too
class _Vector2Field:
    def __get__(self, instance: Any, owner: Any = ...) -> Vector2: ...
    def __set__(self, instance: Any, value: _Vector2) -> None: ...
class _Vector3Field:
    def __get__(self, instance: Any, owner: Any = ...) -> Vector3: ...
    def __set__(self, instance: Any, value: _Vector3) -> None: ...
class _Vector4Field:
    def __get__(self, instance: Any, owner: Any = ...) -> Vector4: ...
    def __set__(self, instance: Any, value: _Vector4) -> None: ...
class _QuaternionField:
    def __get__(self, instance: Any, owner: Any = ...) -> Quaternion: ...
    def __set__(self, instance: Any, value: _Quaternion) -> None: ...
class _ColorField:
    def __get__(self, instance: Any, owner: Any = ...) -> Color: ...
    def __set__(self, instance: Any, value: _Color) -> None: ...

class Table(dict[Any, Any]):
    """A table with names: its values are attributes too, and one it does not have is None."""
    def __getattr__(self, name: str) -> Any: ...
    def __setattr__(self, name: str, value: Any) -> None: ...

class Ray(Table):
    position: Vector3
    direction: Vector3

class Component:
    """A component of an entity, in place: reading and writing its fields reads and writes the entity's."""

Lua: Any
"""Everything Lua scripts and the game's own C code define: Lua.name"""

class EngineError(Exception): ...

class _ModuleAccessibility:
    def TextScale(self) -> float:
        """UI text size, 0.75 .. 1.75 times what the game designed"""
    def SetTextScale(self, scale: float) -> None: ...
    def HighContrast(self) -> bool:
        """Every UI in black, white and yellow, whatever its theme and colours (pictures are left alone)"""
    def SetHighContrast(self, on: bool) -> None: ...
    def ReduceMotion(self) -> bool:
        """Tweens go straight to where they end (looping ones rest where they started). A game should also leave out screen shake and flashes of its own when this is on."""
    def SetReduceMotion(self, on: bool) -> None: ...
    def Reset(self) -> None:
        """Every option here, and the look settings, back to normal (bindings: Input_ResetBindings)"""
Accessibility: _ModuleAccessibility

class _ModuleAnimationGraph:
    def SetFloat(self, entity: Entity, name: str, value: float) -> bool: ...
    def SetBool(self, entity: Entity, name: str, value: bool) -> bool: ...
    def Trigger(self, entity: Entity, name: str) -> bool: ...
    def GetFloat(self, entity: Entity, name: str) -> float: ...
    def State(self, entity: Entity) -> str:
        """the state's name ("" if none yet)"""
AnimationGraph: _ModuleAnimationGraph

class _ModuleAudio:
    def BusVolume(self, bus: str) -> float:
        """0..1; 1 for an unknown name"""
    def SetBusVolume(self, bus: str, volume: float) -> None:
        """"master", "music", "sfx", "voice", "ambient", "ui\""""
    def SetBusMuted(self, bus: str, muted: bool) -> None: ...
    def BusMuted(self, bus: str) -> bool: ...
    def LoadSettings(self) -> bool:
        """false: no file, or none set; the buses are left as they were"""
    def SaveSettings(self) -> bool:
        """now, instead of waiting; false: none set, or it could not be written"""
    def ResetBuses(self) -> None:
        """every bus back to full volume, unmuted (and saved, with a file)"""
    def Play(self, sound: str, bus: str, volume: float) -> int:
        """not positioned (UI, a stinger)"""
    def PlayAt(self, sound: str, position: _Vector3, bus: str, volume: float, min_distance: float, max_distance: float) -> int:
        """positioned; 0 distances: 2 and 40 m"""
    def PlayLoop(self, sound: str, position: _Vector3, bus: str, volume: float, min_distance: float, max_distance: float) -> int:
        """positioned, until stopped"""
    def Stop(self, handle: int) -> None: ...
    def IsPlaying(self, handle: int) -> bool: ...
    def SetPosition(self, handle: int, position: _Vector3) -> None: ...
    def SetVolume(self, handle: int, volume: float) -> None: ...
    def VoiceCount(self) -> int:
        """sounds playing now"""
    def PlayMusic(self, sound: str, fade_seconds: float) -> None:
        """Music: one track on the music bus; a new track fades in while the old one fades out."""
    def StopMusic(self, fade_seconds: float) -> None: ...
    def MusicPlaying(self) -> bool: ...
    def PlaySource(self, entity: Entity) -> None:
        """A source component by hand"""
    def StopSource(self, entity: Entity) -> None: ...
Audio: _ModuleAudio

class _ModuleDecal:
    def Place(self, material: str, at: _Vector3, normal: _Vector3, size: float, turn: float, seconds: float) -> Entity | None:
        """A new entity with a Decal lying on a surface: at a point, on a surface facing 'normal' (a raycast gives both), 'size' metres across, turned 'turn' degrees, gone after 'seconds' (0: stays)."""
Decal: _ModuleDecal

class _ModuleInput:
    def Bind(self, action: int, key: int) -> None:
        """up to 2 keys per action"""
    def Down(self, action: int) -> bool:
        """held this frame"""
    def Pressed(self, action: int) -> bool:
        """went down this frame"""
    def MouseDelta(self) -> tuple[float, float]:
        """with the player's look settings"""
    def SetMouseLocked(self, locked: bool) -> None:
        """Lock and hide the mouse cursor (the camera then follows mouse movement); false gives it back. The editor and a game's exit always release it."""
    def MouseLocked(self) -> bool: ...
    def KeyDown(self, key: int) -> bool:
        """Keys and mouse buttons directly (raylib codes; in Lua, Key.W, Mouse.LEFT ...)"""
    def KeyPressed(self, key: int) -> bool: ...
    def KeyReleased(self, key: int) -> bool: ...
    def MouseDown(self, button: int) -> bool: ...
    def MousePressed(self, button: int) -> bool: ...
    def AddAction(self, action: str, key: int, other_key: int, pad: int) -> None:
        """Declares an action and its default bindings (again is harmless). A binding the player already changed is kept."""
    def ActionDown(self, action: str) -> bool: ...
    def ActionPressed(self, action: str) -> bool: ...
    def ActionValue(self, action: str) -> float:
        """0..1: how far a stick is pushed, 1 for a held key"""
    def ActionCount(self) -> int: ...
    def ActionName(self, index: int) -> str:
        """0 .. count-1, in the order they were added"""
    def Binding(self, action: str, slot: int) -> int:
        """0 .. INPUT_SLOTS-1"""
    def Rebind(self, action: str, slot: int, code: int) -> None:
        """the player's choice; code 0 empties the slot"""
    def ResetBindings(self) -> None:
        """every action back to its defaults, held again"""
    def CodeName(self, code: int) -> str:
        """"W", "Left mouse", "Pad A" ... "-" for 0"""
    def Conflict(self, action: str, code: int) -> str:
        """Another action already using code, or "" (for a warning on a rebinding screen)"""
    def StartRebind(self, action: str, slot: int) -> None:
        """For a "press a key" screen: the next key, button or stick push goes into the slot. Escape or pad Start cancels. While it waits (and on the frame it takes one) the game and UI get no input."""
    def Rebinding(self) -> bool: ...
    def CancelRebind(self) -> None: ...
    def SetToggle(self, action: str, toggle: bool) -> None:
        """Hold or toggle: a toggle action is down from one press to the next"""
    def Toggle(self, action: str) -> bool: ...
    def LookSensitivity(self) -> float:
        """Looking around: a multiplier (0.1 .. 5) and inverted up/down, applied to Input_MouseDelta, the right stick and the FollowCamera"""
    def SetLookSensitivity(self, multiplier: float) -> None: ...
    def LookInvertY(self) -> bool: ...
    def SetLookInvertY(self, invert: bool) -> None: ...
Input: _ModuleInput

class _ModuleLog:
    def Print(self, text: str) -> None:
        """Log_Info("%s", text)"""
    def PrintWarning(self, text: str) -> None:
        """Log_Warning("%s", text)"""
    def PrintError(self, text: str) -> None:
        """Log_Error("%s", text)"""
Log: _ModuleLog

class _ModuleMaterial:
    def PicturesLeft(self) -> int:
        """still being compressed: for a loading screen"""
    def WaitForPictures(self) -> None:
        """until none are left"""
Material: _ModuleMaterial

class _ModuleNavigation:
    def SetTarget(self, entity: Entity, target: _Vector3) -> bool:
        """Sends the agent to a point. False if the entity has no NavAgent."""
    def Stop(self, entity: Entity) -> None: ...
    def State(self, entity: Entity) -> NavigationState: ...
    def SetGroupTarget(self, group: int, target: _Vector3) -> int:
        """Sends every agent whose NavAgent.group is 'group' to a target, together: one flow field is made for the squad (not a path each) and each agent walks to target + its formation slot, turned to face the way the squad goes. Returns how many agents were sent. Agents with a radius keep from overlapping, whether they are in a squad or not."""
    def SetObstacle(self, entity: Entity, enabled: bool) -> bool:
        """Switches an entity's NavObstacle on or off. False if it has none."""
    def SetPathBudget(self, spans: int) -> None:
        """Path searching an Update may do, in floor spans looked at (default 3000: about 2 ms on a desktop processor). Agents over it stand until a later frame, so that many new targets at once do not stall one frame. At least one path is found each frame. 0 = no limit."""
    def find(self, from_: _Vector3, to: _Vector3, partial: bool | None = ...) -> list[Vector3] | None:
        """the way as points; partial: as near as it gets"""
    def nearest(self, point: _Vector3, max_distance: float | None = ...) -> Vector3 | None:
        """the closest walkable point"""
    def walkable(self, from_: _Vector3, to: _Vector3) -> bool:
        """whether the straight line between them can be walked"""
    def blocked(self, point: _Vector3) -> bool:
        """whether a NavObstacle blocks the mesh there"""
    def ready(self) -> bool:
        """a mesh is loaded"""
    def bake(self) -> tuple[bool, int | None]:
        """bakes the colliders now; also the number of spans"""
    def bake_cells(self, overwrite: bool | None = ...) -> int | None:
        """bakes each loaded world cell to its own .navmesh (worldcells.h); agents then walk across cells"""
    def load(self, path: str) -> bool:
        """a .navmesh file in the project"""
    def save(self, path: str) -> bool: ...
Navigation: _ModuleNavigation

class _ModuleNetwork:
    def Host(self, port: int, max_players: int) -> bool:
        """opens this game to others (port 0: any free one); it goes on as it was. max_players counts the host. False if the port cannot be used"""
    def Join(self, address: str, port: int) -> bool:
        """returns at once; the event "network.connected" or "network.disconnected" (with the reason) follows"""
    def Leave(self) -> None:
        """or stop hosting; back to playing alone"""
    def IsHost(self) -> bool:
        """this machine decides: hosting, or playing alone"""
    def IsOnline(self) -> bool:
        """hosting, or joined to a host"""
    def Status(self) -> str:
        """"offline", "hosting", "connecting" or "connected\""""
    def IsDedicated(self) -> bool:
        """this program runs with no window (a server): there is no local player, so do not place a character for player 0"""
    def Port(self) -> int:
        """the port this machine hosts on; 0 if it does not"""
    def SetPlayerName(self, name: str) -> None:
        """what the others see; up to 31 bytes"""
    def SetPassword(self, password: str) -> None:
        """a host's joiners must have set the same one; "" = none"""
    def SetGameTitle(self, title: str) -> None:
        """what a search shows for this host; "" = hide from searches"""
    def LocalPlayer(self) -> int:
        """which player this machine is; the host is 0"""
    def PlayerCount(self) -> int:
        """with the host; 1 when playing alone"""
    def HasPlayer(self, player: int) -> bool: ...
    def PlayerName(self, player: int) -> str:
        """"" if there is no such player"""
    def Ping(self, player: int) -> float:
        """milliseconds there and back; the host knows everyone's, others only the host's"""
    def Kick(self, player: int, reason: str) -> None:
        """host"""
    def Search(self, port: int) -> None:
        """looks for hosts on the local network; the event "network.found" follows for each"""
    def EntityId(self, entity: Entity) -> int:
        """its number, the same on every machine, to put in a message; 0 if it is not shared"""
    def EntityFromId(self, id: int) -> Entity | None:
        """nothing if there is no such entity (any more)"""
    def Owner(self, entity: Entity) -> int:
        """the player it belongs to; 0 (the host) unless given away"""
    def IsMine(self, entity: Entity) -> bool:
        """it belongs to the player at this machine"""
    def SetOwner(self, entity: Entity, player: int) -> None:
        """host"""
    def Teleport(self, entity: Entity, position: _Vector3) -> None:
        """puts it there with no gliding; the host for any entity, an owner for theirs"""
    def Time(self) -> float:
        """seconds, the same moment on every machine (to within a few hundredths)"""
    def SetTickRate(self, per_second: int) -> None:
        """host: updates sent a second; 30 to begin with, 5 to 120"""
    def Simulate(self, latency_ms: float, jitter_ms: float, loss_percent: float) -> None:
        """a bad connection on purpose, each way; 0, 0, 0 ends it"""
    def BytesPerSecond(self) -> int:
        """sent and received lately"""
    def RemoveData(self, name: str) -> bool:
        """host"""
    def DataVersion(self, name: str) -> int:
        """goes up with every change; 0 if there is no such block"""
    def DataReady(self) -> bool:
        """everything the host shared is here (always true on the host)"""
    def VerifyData(self) -> None:
        """client: tell the host what is held; it sends whatever differs"""
    def SetDataRate(self, bytes_per_second: int) -> None:
        """host: what each player is sent a second"""
    def Spawn(self, prefab: str, position: _Vector3 | None = ..., options: NetworkSpawnOptions | dict[str, Any] | None = ...) -> Entity:
        """host: places a prefab for every player, those who join later too"""
    def Players(self) -> list[NetworkPlayer]:
        """everyone in the game, the host (0) first; when playing alone, just you"""
    def Set(self, entity: Entity | None, name: str, value: Any) -> None:
        """host: a named value every player can Get, on a shared entity or (no entity) on the game; plain data up to 4 KB; nothing removes it"""
    def SetData(self, name: str, bytes: str) -> bool:
        """host: a block of bytes every player holds a copy of (a simulation's state; up to 512 MB). Only what changed is sent, a little each tick; a late joiner is brought up to date"""
    def PatchData(self, name: str, offset: int, bytes: str) -> bool:
        """host: change bytes inside a block (offset from 0); only the chunks it touches are sent"""
    def GetData(self, name: str) -> str | None:
        """the block's bytes (a copy), nil if there is none. Check Network.DataReady() on a client first"""
    def Get(self, entity: Entity | None, name: str, default: Any | None = ...) -> Any:
        """the value the host set"""
    def On(self, name: str, handler: Callable[..., Any] | None) -> None:
        """what to do with a message of that name; one handler each, a new one replaces it"""
    def SendHost(self, name: str, *values: Any) -> bool:
        """a message to the host; the host's own come straight back. Plain data, up to 64 KB, always arrives and in order"""
    def SendAll(self, name: str, *values: Any) -> bool:
        """host: to every player, this one too"""
    def SendTo(self, player: int, name: str, *values: Any) -> bool:
        """host: to one player"""
    def CallHost(self, entity: Entity, name: str, *values: Any) -> bool:
        """runs net_<name>(self, sender, ...) of the entity's script on the host"""
    def CallAll(self, entity: Entity, name: str, *values: Any) -> bool:
        """host: runs it on every machine, this one too"""
    def CallOwner(self, entity: Entity, name: str, *values: Any) -> bool:
        """host: runs it on the machine of the entity's owner"""
Network: _ModuleNetwork

class _ModuleNoise:
    def SetSeed(self, seed: int) -> None:
        """a different seed gives a different world"""
    def Seed(self) -> int: ...
    def Value3(self, x: float, y: float, z: float) -> float:
        """range -1..1"""
    def Fractal3(self, x: float, y: float, z: float, octaves: int) -> float:
        """layered, range -1..1"""
Noise: _ModuleNoise

class _ModulePhysics2D:
    def SetGravity(self, gravity: _Vector2) -> None:
        """world units / s / s; default 0, -20"""
    def MoveAndSlide(self, entity: Entity, velocity: _Vector2, dt: float) -> Vector2:
        """Moves an entity with a Collider2D by velocity * dt, sliding along what stops it, and returns the velocity that is left (0 on an axis that was blocked). Sets the Body2D's on_floor..."""
    def OnFloor(self, entity: Entity) -> bool: ...
    def OnWall(self, entity: Entity) -> bool: ...
    def OnCeiling(self, entity: Entity) -> bool: ...
    def Raycast(self, from_: _Vector2, to: _Vector2) -> Entity | None:
        """The first solid thing from 'from' to 'to' (nil: nothing, or a tile: see RaycastPoint)."""
    def RaycastPoint(self, from_: _Vector2, to: _Vector2) -> Vector2:
        """where the ray stops: 'to' if nothing"""
    def OverlapBox(self, centre: _Vector2, size: _Vector2) -> Entity | None:
        """a solid thing in the box"""
    def OverlapCircle(self, centre: _Vector2, radius: float) -> Entity | None: ...
Physics2D: _ModulePhysics2D

class _ModuleQuality:
    def Level(self) -> str:
        """For the game's options menu. "Low", "Medium", "High", "Ultra", or "Custom" when a setting was changed by itself"""
    def SetLevel(self, name: str) -> bool:
        """false: no such level"""
    def Get(self, name: str) -> float:
        """One setting by its name: "render_scale", "shadow_size", "shadow_cascades", "shadow_distance", "lamp_shadows", "draw_distance", and 0 or 1 for "relief", "bloom", "occlusion", "screen_reflections", "sun_rays", "focus", "motion_blur", "mist", "flares". "antialiasing" is 0, 1 or 2, "texture_size" pixels (0: no limit), "texture_filter" 1 to 16, "grass" 0 to 1. Get gives 0 for an unknown name"""
    def Set(self, name: str, value: float) -> bool:
        """false: no such setting. Values out of range are brought into it"""
    def Reset(self) -> None:
        """back to the level this computer starts with"""
Quality: _ModuleQuality

class _ModuleReflectionProbe:
    def Capture(self, entity: Entity) -> None:
        """Takes a probe's picture again, over the next frames. ENTITY_NULL: every probe's."""
ReflectionProbe: _ModuleReflectionProbe

class _ModuleScatter:
    def Count(self, entity: Entity) -> int:
        """For Lua: the Scatter component of entity e"""
    def Add(self, entity: Entity, position: _Vector3, yaw: float, scale: float) -> None: ...
    def Clear(self, entity: Entity) -> None: ...
    def Erase(self, entity: Entity, centre: _Vector3, radius: float) -> int: ...
    def Save(self, entity: Entity) -> bool: ...
    def Fill(self, entity: Entity, x1: float, z1: float, x2: float, z2: float, density: float, min_scale: float, max_scale: float, max_slope: float, min_h: float, max_h: float, spacing: float, seed: int) -> int:
        """Fills a rectangle (x1, z1)..(x2, z2) of the terrain: density per 100 m2, scale between min and max, ground no steeper than max_slope degrees, between min_h and max_h metres, no two closer than spacing."""
    def FillCircle2(self, entity: Entity, centre: _Vector3, radius: float, density: float, min_scale: float, max_scale: float, max_slope: float, min_h: float, max_h: float, spacing: float, seed: int) -> int: ...
Scatter: _ModuleScatter

class _ModuleScene:
    def WorldToScreen(self, point: _Vector3, width: int, height: int) -> tuple[bool, Vector2]:
        """Where a world point is on a screen of width x height pixels, seen through the main camera (call Scene_UpdateTransforms first). False (and *out untouched) when there is no camera or the point is behind it."""
    def DestroyTree(self, root: Entity) -> None:
        """it and everything under it"""
    def Parent(self, entity: Entity) -> Entity | None: ...
    def FirstChild(self, entity: Entity) -> Entity | None: ...
    def NextSibling(self, entity: Entity) -> Entity | None: ...
    def IsAncestor(self, ancestor: Entity, entity: Entity) -> bool: ...
    def FirstRoot(self) -> Entity | None:
        """Root entities in order: Scene_FirstRoot, then Scene_NextSibling."""
    def Name(self, entity: Entity) -> str:
        """"" if it has none"""
    def SetName(self, entity: Entity, name: str) -> None: ...
    def UpdateTransforms(self) -> None:
        """every WorldTransform, parents first"""
    def Animate(self, dt: float) -> None:
        """moves every playing Animator on by dt seconds"""
    def WorldPosition(self, entity: Entity) -> Vector3: ...
    def SetWorldPosition(self, entity: Entity, p: _Vector3) -> None: ...
    def SetHiding(self, on: bool) -> None:
        """So are models, Scatter chunks and grass behind something large: still, solid models and the ground hide what is behind them. On by default."""
    def Hiding(self) -> bool: ...
    def SetDrawDistance(self, metres: float) -> None:
        """0 = no limit"""
    def DrawDistance(self) -> float: ...
Scene: _ModuleScene

class _ModuleAnimator:
    def Play(self, entity: Entity, clip: str, fade: float) -> bool:
        """Starts clip ("" = the first one) on e's Animator, fading from what it plays now over fade seconds (0 = cut). Playing it again while it is already the current clip changes nothing. Adds no Animator: false if e has none. Starts it playing from time 0."""
    def Clip(self, entity: Entity) -> str:
        """the clip it plays ("" if none)"""
    def Fading(self, entity: Entity) -> bool:
        """a crossfade is still running"""
Animator: _ModuleAnimator

class _ModuleSpline:
    def PointCount(self, entity: Entity) -> int:
        """0 if it has no Spline"""
    def IsClosed(self, entity: Entity) -> bool: ...
    def Length(self, entity: Entity) -> float:
        """metres, in the world"""
    def PointAt(self, entity: Entity, distance: float) -> tuple[bool, Vector3, Vector3]:
        """Where the entity's curve is a distance along it, and the unit direction it runs there. False if it has no curve."""
    def Closest(self, entity: Entity, point: _Vector3) -> tuple[bool, float, Vector3]:
        """The point on the entity's curve nearest to a world point: how far along it is, and where. False if it has no curve."""
    def Point(self, entity: Entity, number: int) -> Vector3:
        """Control point number (from 1) in the world; zero when there is none"""
    def SetPoint(self, entity: Entity, number: int, position: _Vector3) -> bool:
        """moves a control point (world position)"""
    def AddPoint(self, entity: Entity, position: _Vector3) -> bool:
        """at the end"""
    def RemovePoint(self, entity: Entity, number: int) -> bool: ...
Spline: _ModuleSpline

class _ModuleCamera2D:
    def Shake(self, camera: Entity, strength: float, seconds: float) -> None:
        """strength: world units"""
Camera2D: _ModuleCamera2D

class _ModuleSpriteAnimator:
    def Play(self, entity: Entity, clip: str) -> bool:
        """Plays a clip from its start ("" = the sheet's first). Asking for the clip already playing changes nothing. False if the entity has no SpriteAnimator."""
    def Finished(self, entity: Entity) -> bool:
        """a clip that does not loop is at its end"""
SpriteAnimator: _ModuleSpriteAnimator

class _ModuleOverheadCamera:
    def GroundAt(self, x: float, y: float, view_w: float, view_h: float) -> tuple[bool, Vector3]:
        """Pixels of the game view (x, y: from its top left; width and height of the view) to the ground"""
    def CursorGround(self) -> tuple[bool, Vector3]:
        """The same for the mouse, in the game view"""
    def LookAt(self, x: float, z: float) -> bool:
        """Moves the camera rig's focus to x, z (a click on the minimap). False without a rig."""
OverheadCamera: _ModuleOverheadCamera

class _ModuleFog:
    def Setup(self, width: int, height: int, x: float, z: float, size_x: float, size_z: float, teams: int) -> bool:
        """Makes the fog: a grid of width x height cells over the rectangle (x, z, size_x, size_z), unexplored for every team (teams 1 .. FOG_MAX_TEAMS). Heights come from the terrain, so run Fog.RefreshHeights after it changes."""
    def Clear(self) -> None:
        """no fog at all: hidden models are seen again, and its overlay leaves the ground at the next Fog_Step"""
    def Active(self) -> bool: ...
    def RefreshHeights(self) -> None: ...
    def SetInterval(self, seconds: float) -> None:
        """Every Vision's sight is worked out this often (seconds, default 0.2); 0: only when Fog.Update is called"""
    def Update(self) -> None:
        """the teams' sight now: what was seen stays explored"""
    def Reveal(self, team: int, x: float, z: float, radius: float, eye_height: float) -> None:
        """Uncovers a circle by hand for this frame's sight (Fog.Update starts again from what Vision components see)"""
    def StateAt(self, team: int, x: float, z: float) -> int:
        """0 unexplored, 1 explored, 2 in sight; -1: no fog there"""
    def Visible(self, team: int, x: float, z: float) -> bool: ...
    def Explored(self, team: int, x: float, z: float) -> bool:
        """seen once, now or before"""
    def ExploreAll(self, team: int, explored: bool) -> None:
        """the whole map (a cheat, a scouting reward), or back to dark"""
    def SetViewer(self, team: int) -> None:
        """whose eyes the screen shows: Vision.hide_in_fog models of other teams hide; -1: nobody's"""
    def Viewer(self) -> int: ...
    def Show(self, slot: int) -> bool:
        """Shows the viewer's fog on the terrain as overlay 'slot' (0 or 1); -1 takes it off. The overlay is the fog's own grid."""
    def Dump(self, team: int) -> str:
        """A team's explored cells for a save file, and back. The text is run-length coded; valid until the next call."""
    def Restore(self, team: int, text: str) -> bool:
        """A Fog.Setup later in the same frame, or the first one when there is no fog yet, starts with it (a saved game is read before its level's scripts start)."""
Fog: _ModuleFog

class _ModuleMinimap:
    def Bake(self, size: int, x: float, z: float, size_x: float, size_z: float) -> bool:
        """The ground seen from above, baked into a picture for the Minimap widget (gui.h) to draw. Colours follow the height, shaded by the slope; 'size' pixels a side (up to 1024)."""
    def Clear(self) -> None: ...
    def orders(self, element: Entity, options: dict[Any, Any] | None = ...) -> None:
        """a right click on the map sends the selection there"""
Minimap: _ModuleMinimap

class _ModuleStrategy:
    def ViewSize(self) -> tuple[float, float]:
        """The game view's size in pixels (what UI.entities_in_rect and the mouse use); the window's when it is all of it"""
    def add_markers(self, name: str, fn: Callable[..., Any]) -> None:
        """a part of the ground markers: fn calls add(x, z, half_x, half_z, angle, shape, color, thickness) for each"""
    def remove_markers(self, name: str) -> None: ...
Strategy: _ModuleStrategy

class _ModuleGameSpeed:
    def Set(self, speed: float) -> None:
        """How fast the game runs: the scripts, physics, navigation, timers and the Clock all get the time times this. The UI, the camera rig and the sound settings keep real time, so a paused game can still be looked around and given orders in. Not saved. 0 pauses; up to 16."""
    def Get(self) -> float: ...
    def Pause(self, paused: bool) -> None:
        """pauses, keeping the speed to come back to"""
    def Paused(self) -> bool: ...
    def Scale(self) -> float:
        """what the frame's time is multiplied by: 0 paused, else the speed"""
    def RealTime(self) -> float:
        """seconds of real time since the game started: keeps counting while paused (double clicks, key repeats)"""
    def Step(self) -> None:
        """while paused: the next frame runs once at the normal 1/60 s step"""
GameSpeed: _ModuleGameSpeed

class _ModuleTerrain:
    def Cells(self) -> int: ...
    def Spacing(self) -> float: ...
    def Size(self) -> float:
        """metres per side"""
    def Center(self) -> Vector3:
        """middle of the grid, on the ground"""
    def HeightAt(self, x: float, z: float) -> float:
        """outside: the nearest edge"""
    def NormalAt(self, x: float, z: float) -> Vector3:
        """the ground's up direction"""
    def Contains(self, x: float, z: float) -> bool: ...
    def Raycast(self, ray: Ray | dict[str, Any], max_dist: float) -> tuple[bool, Vector3]:
        """First point where the ray meets the ground within max_dist metres; false if none."""
    def GetSample(self, ix: int, iz: int) -> float:
        """0 outside the grid"""
    def SetSample(self, ix: int, iz: int, h: float) -> None: ...
    def GetWeight(self, ix: int, iz: int, layer: int) -> int: ...
    def GetSplat(self, ix: int, iz: int) -> Color:
        """The same for layers 0..3 alone, in r, g, b, a. SetSplat takes the others away."""
    def SurfaceAt(self, x: float, z: float) -> str: ...
    def LayerAt(self, x: float, z: float) -> int:
        """0..7, -1 over a hole or outside"""
    def LayerSurface(self, layer: int) -> str: ...
    def IsHole(self, x: float, z: float) -> bool:
        """the cell under the point"""
    def SetHole(self, ix: int, iz: int, hole: bool) -> None: ...
    def HoleCount(self) -> int: ...
    def Raise(self, x: float, z: float, radius: float, metres: float) -> None:
        """a smooth hill, or a crater when metres is below 0"""
    def Flatten(self, x: float, z: float, radius: float, height: float) -> None:
        """level ground at that height, easing out over its outer third"""
    def Paint(self, x: float, z: float, radius: float, layer: int, amount: float) -> None:
        """amount 0..1: how much of the layer (0..7) is added"""
    def CutHole(self, x: float, z: float, radius: float, open: bool) -> None:
        """false closes the holes there"""
    def LayerTint(self, layer: int) -> Color:
        """layer 0..7"""
    def SetLayerTint(self, layer: int, tint: _Color) -> None:
        """at once and without cost: grass that turns yellow in autumn"""
    def SetOverlay(self, slot: int, width: int, height: int, x: float, z: float, size_x: float, size_z: float) -> bool:
        """width 0 removes it"""
    def OverlayAt(self, slot: int, x: float, z: float) -> float:
        """NaN outside"""
    def SetOverlayColors(self, slot: int, low: _Color, mid: _Color, high: _Color, lo: float, hi: float) -> None:
        """a three-colour ramp"""
    def FillOverlay(self, slot: int, value: float) -> None:
        """every cell"""
    def PaintOverlay(self, slot: int, x: float, z: float, radius: float, value: float) -> None:
        """the cells whose centre is within radius"""
    def SetDecal(self, index: int, center: _Vector2, size: _Vector2, angle: float, shape: int, color: _Color, thickness: float) -> None:
        """Decal number 'index' (0 up; at most one past the last set); Terrain.ClearDecals() removes them all. shape: 0 disc, 1 ring, 2 square, 3 frame, 4 image"""
    def ClearDecals(self) -> None: ...
    def IsLoadedAt(self, x: float, z: float) -> bool:
        """true if the ground under the point is in memory (a map: always)"""
    def Regions(self) -> int:
        """per side; 1 for a map"""
    def RegionCells(self) -> int:
        """cells per region side; a map: its cells"""
Terrain: _ModuleTerrain

class _ModuleTileMap:
    def Get(self, entity: Entity, x: int, y: int) -> int:
        """-1: empty"""
    def Set(self, entity: Entity, x: int, y: int, tile: int) -> bool:
        """-1 clears"""
    def Fill(self, entity: Entity, x: int, y: int, width: int, height: int, tile: int) -> None: ...
    def Cell(self, entity: Entity, point: _Vector3) -> Vector2:
        """the cell a world point is in"""
    def Solid(self, entity: Entity, x: int, y: int) -> bool:
        """a solid tile is there"""
TileMap: _ModuleTileMap

class _ModuleTimeline:
    def Play(self, entity: Entity, restart: bool) -> bool:
        """Starts the entity's timeline from its beginning (restart) or from where it is paused. False if it has none."""
    def Pause(self, entity: Entity) -> bool: ...
    def Stop(self, entity: Entity) -> bool:
        """Stops it and goes back to the start (what it changed goes back too, if its Timeline says restore)"""
    def Seek(self, entity: Entity, seconds: float) -> bool:
        """Jumps to a time: the world is set to it next update, with no events or sounds on the way"""
    def IsPlaying(self, entity: Entity) -> bool: ...
    def Finished(self, entity: Entity) -> bool:
        """played to its end (not looping)"""
    def Time(self, entity: Entity) -> float: ...
Timeline: _ModuleTimeline

class _ModuleVoxelWorld:
    def GetDensity(self, entity: Entity, x: float, y: float, z: float) -> float:
        """Density at a point (positive solid, negative air; about 1 per metre below a surface) and its material."""
    def GetMaterial(self, entity: Entity, x: float, y: float, z: float) -> int: ...
    def IsSolid(self, entity: Entity, x: float, y: float, z: float) -> bool:
        """true when the point is inside solid ground"""
    def SetVoxel(self, entity: Entity, x: int, y: int, z: int, density: float, material: int) -> bool:
        """Sets one voxel (whole metres) to a density and material. false only if the world's edit list is full."""
    def Dig(self, entity: Entity, x: float, y: float, z: float, radius: float) -> int:
        """A round brush: dig removes ground within radius metres of the point; build adds the material there. Both return how many voxels changed."""
    def Build(self, entity: Entity, x: float, y: float, z: float, radius: float, material: int) -> int: ...
    def Raycast(self, entity: Entity, origin: _Vector3, direction: _Vector3, max_distance: float) -> tuple[bool, Vector3]:
        """The first ground along a ray: true with the point where it enters in 'hit'."""
    def SaveEdits(self, entity: Entity) -> bool: ...
VoxelWorld: _ModuleVoxelWorld

class _ModuleWater:
    def LevelAt(self, x: float, z: float) -> float:
        """The surface height of the highest water over (x, z), or WATER_NONE. Needs Scene_UpdateTransforms (it reads WorldTransform)."""
    def Contains(self, p: _Vector3) -> bool:
        """Whether the point is below the surface of some water (inside its sheet)."""
    def WaveAt(self, x: float, z: float) -> float:
        """The height of the surface with its waves at this moment (LevelAt is without them), or WATER_NONE: for things that float."""
    def Depth(self, p: _Vector3) -> float:
        """How far below the surface the point is (0 when it is not in water)."""
Water: _ModuleWater

class _ModuleWind:
    def At(self, position: _Vector3) -> Vector3:
        """direction times strength now, gusts included: for smoke, flags and sails of the game's own"""
Wind: _ModuleWind

class _ModuleWorldCells:
    def LoadNow(self) -> None:
        """Loads every cell around the focus now, without waiting for the worker threads: for a start, or after a jump across the map. The game does it by itself at the start of a level."""
    def IsLoaded(self, a: float, b: float) -> bool:
        """Are all the cells that cover this point loaded? (a and b are x and z, or x and y in an XY world). True when the scene has no WorldCells."""
    def Loaded(self) -> int:
        """How many cells are loaded, and how many are still being read or made."""
    def Pending(self) -> int: ...
    def RootAt(self, a: float, b: float) -> Entity | None:
        """The root entity of the cell at a point (ENTITY_NULL if it is not loaded): put things there to keep them with the cell."""
    def State(self) -> str:
        """Everything that changed in every cell, as text (empty when nothing did). Loaded cells are compared now. The text is valid until the next call."""
    def Restore(self, state: str) -> bool:
        """Puts the changes back (as WorldCells_State gave them): cells that are loaded are made again with them."""
    def Forget(self) -> None:
        """Forgets what changed in the cells, for a new game."""
    def Split(self, scene: str, folder: str, cell_size: float, axis: int) -> int:
        """Cuts a scene file into cells: each top-level entity (with everything under it) goes into the cell its position is in (entities for the whole scene, such as the camera and lights, are left out; see WorldCells_CutScene). Writes <folder>/c<x>_<z>.scene for every cell that gets something, and returns how many (-1 on an error). Paths are in the project. axis: 0 for x and z, 1 for x and y."""
WorldCells: _ModuleWorldCells

class _ModulePath:
    def find(self, from_x: int, from_y: int, to_x: int, to_y: int, options: PathOptions | dict[str, Any] | None = ...) -> tuple[list[Any] | None, float | None]:
        """the cells to walk and what they cost"""
    def reachable(self, x: int, y: int, budget: float, options: PathOptions | dict[str, Any] | None = ...) -> list[Any]:
        """cheapest first"""
    def distance(self, from_x: int, from_y: int, to_x: int, to_y: int, options: PathOptions | dict[str, Any] | None = ...) -> float | None: ...
Path: _ModulePath

class PathOptions(Table):
    floor: int | None
    diagonals: bool | None
    walkable: Callable[..., Any] | None
    cost: Callable[..., Any] | None
    blocked: Callable[..., Any] | None
    adjacent: bool | None
    """stop next to the goal"""
    max_cost: float | None
    max_nodes: int | None

class _ModuleAI:
    def define(self, name: str, behaviour: dict[Any, Any]) -> None:
        """{ start, states = { name = { enter, think, exit } } }; states are given the brain"""
    def attach(self, entity: Entity, behaviour: str | dict[Any, Any], settings: dict[Any, Any] | None = ...) -> Brain:
        """"hunter", "patrol", "flee" and "ranged" are built in"""
    def detach(self, entity: Entity) -> None: ...
    def brain(self, entity: Entity) -> Brain | None: ...
    def occupied(self, x: int, y: int) -> Any:
        """a brain's entity stands on that cell"""
    def take_turns(self) -> None:
        """turn mode: every brain thinks once"""
AI: _ModuleAI

class Brain:
    entity: Entity
    state: str
    cfg: Any
    """the settings given to AI.attach"""
    mem: Any
    """yours to keep things in"""
    def cell(self) -> tuple[int, int, int]: ...
    def set_state(self, name: str) -> None: ...
    def sees(self, other: Entity, range: float | None = ...) -> bool: ...
    def distance_to(self, other: Entity) -> float:
        """in cells"""
    def path_to(self, x: int, y: int, options: PathOptions | dict[str, Any] | None = ...) -> tuple[list[Any] | None, float | None]: ...
    def move(self, path: Any) -> bool: ...
    def walking(self) -> bool: ...
    def wander(self, radius: int | None = ...) -> bool: ...

class _ModuleContent:
    def kind(self, kind: str, spec: ContentKind | dict[str, Any]) -> None: ...
    def define(self, kind: str, id: str, definition: dict[Any, Any]) -> bool: ...
    def load(self, path: str) -> int | None:
        """a .json or .lua file of definitions; returns how many"""
    def reload(self) -> None:
        """every file again"""
    def has(self, kind: str, id: str) -> bool: ...
    def get(self, kind: str, id: str) -> Any:
        """shared: do not change it (Content.copy)"""
    def copy(self, kind: str, id: str) -> Any: ...
    def ids(self, kind: str) -> list[str]: ...
    def kinds(self) -> list[str]: ...
    def spawn(self, kind: str, id: str, position: _Vector3 | None = ..., parent: Entity | None = ...) -> Entity | None: ...
    def of(self, entity: Entity) -> tuple[str | None, str | None, Any]:
        """the kind, id and definition an entity was made from"""
    def entities(self, kind: str | None = ..., id: str | None = ...) -> list[Entity]: ...
    def find(self, kind: str | None = ..., id: str | None = ...) -> Entity | None: ...
    def data(self, entity: Entity) -> Any:
        """a table that belongs to the entity and is saved with it"""
    def apply_pending(self) -> None:
        """gives new ContentRef entities their definitions now; the engine does it every frame"""
    def forget(self, level: str | None = ...) -> None:
        """what a level remembers of its content; no level: all of them"""
Content: _ModuleContent

class ContentKind(Table):
    defaults: Table | None
    required: list[str] | None

class _ModuleRandom:
    """repeatable random numbers: the same seed gives the same ones everywhere"""
    def seed(self, seed: int | None = ...) -> int:
        """no seed: from the time; returns the one used"""
    def int(self, low: int, high: int | None = ...) -> int:
        """low to high; with one number, 1 to it"""
    def float(self, low: float | None = ..., high: float | None = ...) -> float:
        """0 to 1; with one number, 0 to it"""
    def chance(self, probability: float) -> bool:
        """true that often (0 to 1)"""
    def roll(self, count: int, sides: int, bonus: int | None = ...) -> int:
        """dice: roll(2, 6, 1) is 2d6+1"""
    def pick(self, list: Sequence[Any]) -> Any: ...
    def shuffle(self, list: Sequence[Any]) -> list[Any]:
        """the array, shuffled; Lua's own table is changed in place"""
    def state(self) -> list[int]: ...
    def set_state(self, state: Sequence[int]) -> None: ...
    def new(self, seed: int | None = ...) -> RandomStream:
        """another stream, apart from the main one"""
Random: _ModuleRandom

class RandomStream:
    def seed(self, seed: int | None = ...) -> int: ...
    def int(self, low: int, high: int | None = ...) -> int: ...
    def float(self, low: float | None = ..., high: float | None = ...) -> float: ...
    def chance(self, probability: float) -> bool: ...
    def roll(self, count: int, sides: int, bonus: int | None = ...) -> int: ...
    def pick(self, list: Sequence[Any]) -> Any: ...
    def shuffle(self, list: Sequence[Any]) -> list[Any]: ...
    def state(self) -> list[int]: ...
    def set_state(self, state: Sequence[int]) -> None: ...

class _ModuleEvents:
    """a bus for game events; "door.*" and "*" match many names"""
    def on(self, name: str, handler: Callable[..., Any], owner: Entity | None = ...) -> int:
        """returns a handle for Events.off; with an owner it goes when that entity dies"""
    def once(self, name: str, handler: Callable[..., Any], owner: Entity | None = ...) -> int: ...
    def off(self, handle: int) -> bool: ...
    def emit(self, name: str, *values: Any) -> int:
        """calls the handlers now; returns how many ran"""
    def post(self, name: str, *values: Any) -> None:
        """the same at the start of the next frame"""
    def count(self, name: str | None = ...) -> int: ...
    def clear(self, name: str | None = ...) -> None: ...
Events: _ModuleEvents

class _ModuleStats:
    """named numbers with modifiers on an entity (stats.h)"""
    def define(self, entity: Entity, name: str, base: float | StatDefinition | dict[str, Any] | None = ...) -> float: ...
    def get(self, entity: Entity, name: str, default: float | None = ...) -> float | None: ...
    def base(self, entity: Entity, name: str) -> float: ...
    def has(self, entity: Entity, name: str) -> bool: ...
    def list(self, entity: Entity) -> list[str]: ...
    def set_base(self, entity: Entity, name: str, value: float) -> float:
        """returns the new value"""
    def change(self, entity: Entity, name: str, delta: float) -> float:
        """adds to the base; returns the new value"""
    def add_modifier(self, entity: Entity, name: str, kind: Literal["flat"] | Literal["percent"] | Literal["mult"] | Literal["set"], value: float, options: ModifierOptions | dict[str, Any] | None = ...) -> int: ...
    def remove_modifier(self, entity: Entity, id: int) -> bool: ...
    def remove_source(self, entity: Entity, source: str) -> int:
        """returns how many went"""
    def modifiers(self, entity: Entity, name: str | None = ...) -> list[StatModifier]: ...
    def dump(self, entity: Entity) -> Table | None:
        """for save files"""
    def restore(self, entity: Entity, data: dict[Any, Any]) -> None: ...
Stats: _ModuleStats

class StatDefinition(Table):
    base: float | None
    min: float | None
    max: float | None
    max_stat: str | None
    """another stat whose value is the most this one can be"""

class ModifierOptions(Table):
    source: str | None
    """a name to remove it by: "ring\""""
    duration: int | None
    """clock ticks"""

class StatModifier(Table):
    id: int
    stat: str
    kind: str
    value: float
    source: str
    expires: int | None
    """the clock tick it ends at"""

class _ModuleClock:
    """game time in ticks, and jobs that run at a tick"""
    def now(self) -> int: ...
    def time(self) -> float:
        """seconds"""
    def ticks(self, seconds: float) -> int: ...
    def mode(self) -> Literal["realtime"] | Literal["turn"]: ...
    def set_mode(self, mode: Literal["realtime"] | Literal["turn"]) -> None:
        """turn: time moves only by Clock.advance"""
    def advance(self, ticks: int) -> int:
        """runs every job due in that span, in order"""
    def rate(self) -> float:
        """ticks a second"""
    def set_rate(self, rate: float) -> None: ...
    def scale(self) -> float: ...
    def set_scale(self, scale: float) -> None: ...
    def pause(self, on: bool | None = ...) -> None: ...
    def paused(self) -> bool: ...
    def pending(self) -> int:
        """jobs waiting"""
    def schedule(self, delay: int, job: str | Callable[..., Any], data: Any | None = ...) -> int:
        """a function may return a delay to run again; a string emits that event with (data, tick)"""
    def every(self, period: int, job: str | Callable[..., Any], data: Any | None = ...) -> int:
        """repeats; returning false stops it, a number changes the period"""
    def cancel(self, id: int) -> bool: ...
    def state(self) -> Table:
        """for save files; jobs that run a function cannot be saved"""
    def restore(self, state: dict[Any, Any]) -> None: ...
Clock: _ModuleClock

class _ModuleGrid:
    def setup(self, options: GridOptions | dict[str, Any]) -> None: ...
    def config(self) -> GridOptions: ...
    def to_world(self, x: int, y: int, floor: int | None = ...) -> Vector3:
        """the cell's centre"""
    def to_cell(self, position: _Vector3) -> tuple[int, int, int]:
        """x, y, floor"""
    def set(self, x: int, y: int, tile: str, options: TileOptions | dict[str, Any] | None = ...) -> Entity | None: ...
    def get(self, x: int, y: int, floor: int | None = ...) -> str | None:
        """the tile's id"""
    def entity(self, x: int, y: int, floor: int | None = ...) -> Entity | None: ...
    def definition(self, x: int, y: int, floor: int | None = ...) -> Any: ...
    def clear(self, x: int, y: int, floor: int | None = ...) -> bool: ...
    def clear_all(self) -> None: ...
    def cells(self) -> list[GridCell]: ...
    def bounds(self) -> tuple[int | None, int | None, int | None, int | None]:
        """x1, y1, x2, y2"""
    def fill(self, x1: int, y1: int, x2: int, y2: int, tile: str, options: TileOptions | dict[str, Any] | None = ...) -> None: ...
    def box(self, x1: int, y1: int, x2: int, y2: int, tile: str, options: TileOptions | dict[str, Any] | None = ...) -> None:
        """just the outline"""
    def walkable(self, x: int, y: int, floor: int | None = ...) -> bool: ...
    def opaque(self, x: int, y: int, floor: int | None = ...) -> bool:
        """blocks sight"""
    def cost(self, x: int, y: int, floor: int | None = ...) -> float | None:
        """nothing: not walkable"""
    def neighbors(self, x: int, y: int, diagonals: bool | None = ..., only_walkable: bool | None = ..., floor: int | None = ...) -> list[Any]: ...
    def line_of_sight(self, x0: int, y0: int, x1: int, y1: int, floor: int | None = ...) -> bool: ...
    def load_map(self, source: str, legend: dict[Any, Any], options: TileOptions | dict[str, Any] | None = ...) -> Any:
        """a map drawn in text, or a file of it"""
    def generate(self, options: dict[Any, Any]) -> Any:
        """rooms and corridors, or pieces joined door to door; the same seed gives the same layout"""
    def build(self, layout: Any, tiles: dict[Any, Any], options: TileOptions | dict[str, Any] | None = ...) -> int:
        """makes the tile entities of a layout"""
    def stamp(self, piece: str | dict[Any, Any], x: int, y: int, rotation: int | None = ..., options: TileOptions | dict[str, Any] | None = ...) -> Any: ...
Grid: _ModuleGrid

class GridOptions(Table):
    cell: float | None
    """metres"""
    floor_height: float | None
    origin: Vector3 | None
    kind: str | None
    """the kind of content tiles are"""

class TileOptions(Table):
    floor: int | None
    rot: int | None
    """quarter turns"""

class GridCell(Table):
    x: int
    y: int
    floor: int
    tile: str | None
    entity: Entity

class _ModulePieces:
    """hand-made rooms and corridors in .piece files"""
    def load(self, path: str, id: str | None = ...) -> str | None: ...
    def define(self, id: str, definition: dict[Any, Any]) -> tuple[bool, str | None]: ...
    def get(self, id: str) -> Any: ...
    def has(self, id: str) -> bool: ...
    def ids(self, tag: str | None = ...) -> list[str]: ...
    def clear(self) -> None: ...
    def turned(self, piece: Any, rotation: int) -> Any:
        """a piece as it is after quarter turns"""
    def generate(self, options: dict[Any, Any]) -> Any: ...
Pieces: _ModulePieces

class _ModuleInventory:
    def new(self, size: int, options: InventoryOptions | dict[str, Any] | None = ...) -> InventoryObject: ...
    def transfer(self, from_: InventoryObject, from_slot: int, to: InventoryObject, to_slot: int, count: int | None = ...) -> bool: ...
Inventory: _ModuleInventory

class InventoryOptions(Table):
    accept: Callable[..., Any] | None
    name: str | None

class InventoryObject:
    """slots count from 1"""
    size: int
    money: float
    name: str
    def get(self, slot: int) -> ItemStack | None: ...
    def set(self, slot: int, item: str | None = ..., count: int | None = ...) -> None:
        """no item: empties it"""
    def add(self, item: str, count: int | None = ...) -> int:
        """returns how many did not fit"""
    def remove(self, item: str, count: int | None = ...) -> int:
        """returns how many went"""
    def count(self, item: str) -> int: ...
    def has(self, item: str, count: int | None = ...) -> bool: ...
    def free(self) -> int:
        """empty slots"""
    def room_for(self, item: str, count: int | None = ...) -> bool: ...
    def can_hold(self, slot: int, item: str) -> bool: ...
    def to_table(self) -> Table:
        """for save files"""
    def load_table(self, data: dict[Any, Any]) -> None: ...

class ItemStack(Table):
    item: str
    n: int

class _ModuleDialogue:
    def define(self, id: str, tree: dict[Any, Any]) -> None: ...
    def condition(self, name: str, test: Callable[..., Any]) -> None: ...
    def action(self, name: str, run: Callable[..., Any]) -> None: ...
    def start(self, dialogue: str | dict[Any, Any], context: dict[Any, Any] | None = ...) -> DialogueRunner: ...
    def set_flag(self, name: str, value: Any) -> None: ...
    def flag(self, name: str) -> Any: ...
Dialogue: _ModuleDialogue

class DialogueRunner:
    speaker: str | None
    text: str | None
    choices: list[DialogueChoice]
    done: bool
    def choose(self, index: int) -> Any: ...
    def advance(self) -> Any:
        """on to the next line when there are no choices"""
    def enter(self, node: str) -> None: ...
    def finish(self) -> None: ...

class DialogueChoice(Table):
    text: str
    index: int

class _ModuleShop:
    def new(self, options: ShopOptions | dict[str, Any]) -> ShopObject: ...
Shop: _ModuleShop

class ShopOptions(Table):
    stock: list[Table] | None
    """{ item, price, qty } each"""
    buy_rate: float | None
    sell_rate: float | None

class ShopObject:
    def price(self, item: str) -> float | None:
        """what the player pays for one"""
    def sell_price(self, item: str) -> float | None:
        """what the shop pays for one; nothing: it does not buy it"""
    def buy(self, inventory: InventoryObject, item: str, count: int | None = ...) -> tuple[bool, str | None]:
        """false and why"""
    def sell(self, inventory: InventoryObject, slot: int, count: int | None = ...) -> tuple[bool, str | None]: ...
    def entry(self, item: str) -> Any: ...
    def to_table(self) -> Table: ...
    def load_table(self, data: dict[Any, Any]) -> None: ...

class _ModulePrefab:
    def spawn(self, path: str, position: _Vector3 | None = ..., parent: Entity | None = ...) -> Entity:
        """places a prefab and returns its root"""
Prefab: _ModulePrefab

class _ModuleLevel:
    def load(self, path: str, options: LevelOptions | dict[str, Any] | None = ...) -> None:
        """next frame: the scene replaces everything but the kept entities"""
    def add(self, path: str) -> list[Entity]:
        """adds a scene now and returns its roots"""
    def resume(self, key: str, options: LevelOptions | dict[str, Any] | None = ...) -> None:
        """next frame: a parked level goes on as it was left: the same entities, script variables, ground and timers"""
    def parked(self) -> list[str]:
        """the keys of the parked levels"""
    def discard(self, key: str) -> bool:
        """forgets a parked level; its scripts are stopped"""
    def current(self) -> str:
        """the path given to the last Level.load"""
Level: _ModuleLevel

class LevelOptions(Table):
    keep: list[Entity] | None
    """stays, with what is under it (the player, a HUD)"""
    park: str | None
    """keep the level being left under this name, to Level.resume it later"""
    build: Callable[..., Any] | None
    """makes the level in code instead of from a scene file"""

class _ModuleMesh:
    def New(self) -> EditableMesh:
        """empty"""
    def Shape(self, name: str, parameters: dict[Any, Any] | None = ...) -> EditableMesh:
        """parameters by position or by name: { Radius = 2 }"""
    def Shapes(self) -> list[str]: ...
    def FromOutline(self, points: Sequence[_Vector2], height: float | None = ...) -> EditableMesh:
        """a solid raised from an outline on the ground"""
    def Load(self, path: str) -> tuple[EditableMesh | None, str | None]:
        """a .emesh file; nothing and why if it cannot be read"""
Mesh: _ModuleMesh

class EditableMesh:
    def VertexCount(self) -> int: ...
    def FaceCount(self) -> int: ...
    def AddVertex(self, position: _Vector3) -> int: ...
    def Vertex(self, index: int) -> Vector3: ...
    def SetVertex(self, index: int, position: _Vector3) -> None: ...
    def AddFace(self, vertices: Sequence[int]) -> int | None:
        """counter-clockwise seen from the front"""
    def Face(self, face: int) -> list[int]: ...
    def FaceNormal(self, face: int) -> Vector3: ...
    def FaceCenter(self, face: int) -> Vector3: ...
    def Bounds(self) -> tuple[Vector3, Vector3]: ...
    def Copy(self) -> EditableMesh: ...
    def SetColor(self, faces: int | Sequence[int] | None, color: _Color) -> None:
        """faces: one, several, or nothing for all"""
    def SetMaterial(self, faces: int | Sequence[int] | None, slot: int) -> None: ...
    def SetSmooth(self, faces: int | Sequence[int] | None, group: int | None = ...) -> None: ...
    def SetVertexColor(self, index: int, color: _Color) -> None: ...
    def VertexColor(self, index: int) -> Color: ...
    def Unwrap(self, faces: int | Sequence[int] | None, mode: Literal["planar"] | Literal["box"] | None = ...) -> None: ...
    def UV(self, face: int, corner: int) -> Vector2: ...
    def SetUV(self, face: int, corner: int, uv: _Vector2) -> None: ...
    def Extrude(self, faces: int | Sequence[int] | None, distance: float | None = ...) -> bool: ...
    def Inset(self, faces: int | Sequence[int] | None, distance: float | None = ...) -> bool: ...
    def Subdivide(self, faces: int | Sequence[int] | None = ...) -> bool: ...
    def Flip(self, faces: int | Sequence[int] | None = ...) -> bool: ...
    def DeleteFaces(self, faces: int | Sequence[int] | None = ...) -> bool: ...
    def Detach(self, faces: int | Sequence[int] | None = ...) -> bool: ...
    def Bevel(self, edges: Sequence[Sequence[int]], distance: float | None = ...) -> bool:
        """edges as pairs of vertices"""
    def Weld(self, distance: float | None = ...) -> int: ...
    def Move(self, offset: _Vector3) -> EditableMesh: ...
    def Scale(self, scale: float | _Vector3) -> EditableMesh: ...
    def Rotate(self, axis: _Vector3, degrees: float) -> EditableMesh: ...
    def Union(self, other: EditableMesh, offset: _Vector3 | None = ...) -> EditableMesh:
        """a new mesh; other is moved by offset first"""
    def Subtract(self, other: EditableMesh, offset: _Vector3 | None = ...) -> EditableMesh: ...
    def Intersect(self, other: EditableMesh, offset: _Vector3 | None = ...) -> EditableMesh: ...
    def Append(self, other: EditableMesh, offset: _Vector3 | None = ...) -> EditableMesh:
        """adds its faces to this one"""
    def Brush(self, brush: MeshBrush | dict[str, Any]) -> int:
        """one dab; returns the vertices it changed"""
    def Raycast(self, ray: Ray | dict[str, Any]) -> tuple[int | None, float | None, Vector3 | None]:
        """the first face hit, the distance and the point"""
    def Save(self, path: str) -> bool:
        """a .emesh inside the project"""
    def Show(self, entity: Entity) -> None:
        """the entity draws the mesh as it is now"""

class MeshBrush(Table):
    mode: Literal["raise"] | Literal["lower"] | Literal["smooth"] | Literal["flatten"] | Literal["pinch"] | Literal["paint"] | None
    center: Vector3
    normal: Vector3 | None
    radius: float | None
    strength: float | None
    hardness: float | None
    color: Color | None

class NetworkSpawnOptions(Table):
    owner: int | None
    """the player it belongs to; the host when left out"""
    rotation: Quaternion | None
    parent: Entity | None
    """a shared entity"""
    values: Table | None  # type: ignore
    """named values it starts with, as Set gives"""

class NetworkPlayer(Table):
    id: int
    """0 is the host"""
    name: str
    ping: float
    """milliseconds; 0 where it is not known"""

class NetworkFound(Table):
    address: str
    port: int
    title: str
    players: int
    max_players: int
    password: bool
    """it asks for one"""

class EntityScript:
    """The script of an entity: a class that extends this. The engine calls the functions it has."""
    entity: Entity
    """The entity the script is on"""
    world: World
    def on_network_changed(self, name: str, value: Any, old: Any) -> None:
        """the host set or changed a named value of this entity"""
    def start(self) -> None:
        """once, before the first update"""
    def update(self, dt: float) -> None:
        """every frame; dt is in seconds"""
    def stop(self) -> None:
        """the entity went, or its script was removed or turned off"""
    def reload(self) -> None:
        """the file was edited while the game runs"""
    def on_collision(self, other: Entity | None) -> None:
        """its body starts touching something; nothing: the terrain"""
    def on_trigger_enter(self, other: Entity) -> None:
        """on the trigger's script and on the script of what entered it"""
    def on_trigger_exit(self, other: Entity) -> None: ...
    def on_animation_event(self, name: str) -> None:
        """its SpriteAnimator's clip reached an event"""
    def on_animation_end(self, clip: str) -> None:
        """a clip that does not loop finished"""
    def on_timeline_event(self, name: str) -> None:
        """its Timeline passed an event key"""
    def on_timeline_end(self) -> None:
        """its Timeline reached its end (one that loops never does)"""
    def on_parked(self) -> None:
        """its level is about to be parked (Level.load's park option); nothing is called until it is resumed"""
    def on_loaded(self) -> None:
        """it comes from a saved game (Save.game) with its variables; called instead of start. Add its functions to Events and the Clock again"""
    def on_resumed(self) -> None:
        """its level is back: every variable and entity is as it was"""
    def on_nav_arrived(self) -> None:
        """its NavAgent arrived"""
    def on_nav_failed(self) -> None:
        """its NavAgent found no way"""
    def on_pressed(self) -> None:
        """UI: a button was pressed"""
    def on_toggled(self, on: bool) -> None: ...
    def on_text_changed(self, text: str) -> None: ...
    def on_text_submitted(self, text: str) -> None: ...
    def on_value_changed(self, value: float) -> None: ...
    def on_mouse_entered(self) -> None: ...
    def on_mouse_exited(self) -> None: ...
    def on_selected(self, index: int) -> None:
        """a ListBox, Dropdown or Tabs; from 0. A DataTable: the row; a NodeView: the node's id"""
    def on_sort(self, column: int) -> None:
        """a DataTable's title was clicked: sort your data, then give the rows again"""
    def on_view(self, first: int) -> None:
        """a DataTable shows rows you have not given (UI.view for the count): UI.set_cells them"""
    def on_map_clicked(self, button: int) -> None:
        """a Minimap was clicked (0 left, 1 right): world:get(self, "Minimap").click_x and click_z are the place"""
    def on_tween_finished(self, value: float) -> None: ...
    def on_focus_entered(self) -> None: ...
    def on_focus_exited(self) -> None: ...

class _ModulePhysics:
    def raycast(self, origin: _Vector3, direction: _Vector3, max_distance: float | None = ..., options: QueryOptions | dict[str, Any] | None = ...) -> RayHit | None:
        """the first thing hit; max_distance is 1000 when left out"""
    def screen_ray(self, x: float | None = ..., y: float | None = ...) -> tuple[Vector3 | None, Vector3 | None]:
        """the ray through a point of the game view (the mouse when left out): origin, direction; nil outside the view"""
    def pick(self, x: float | None = ..., y: float | None = ..., options: QueryOptions | dict[str, Any] | None = ...) -> RayHit | None:
        """what is under that point (the mouse): the first collider or the ground; options also take max_distance and models = true (models without colliders count)"""
    def sweep(self, shape: Shape | dict[str, Any], motion: _Vector3, options: QueryOptions | dict[str, Any] | None = ...) -> RayHit | None:
        """a sphere or capsule moved by motion: the first thing it hits"""
    def overlap(self, shape: Shape | dict[str, Any], options: QueryOptions | dict[str, Any] | None = ...) -> tuple[list[Entity], bool | None]:
        """what the shape touches; with options.terrain, also whether it touches the ground"""
    def inside(self, trigger: Entity) -> list[Entity]:
        """what is in a trigger collider now"""
    def impulse(self, entity: Entity, impulse: _Vector3) -> None:
        """adds impulse / mass to the RigidBody's velocity and wakes it"""
    def wake(self, entity: Entity) -> None:
        """after setting a sleeping body's velocity yourself"""
    def gravity(self) -> Vector3: ...
    def set_gravity(self, gravity: _Vector3) -> None: ...
Physics: _ModulePhysics

class QueryOptions(Table):
    mask: int | None
    """the layers to look at"""
    ignore: Entity | None
    triggers: bool | None
    """also hit trigger colliders"""
    terrain: bool | None
    """false leaves the ground out"""
    max_distance: float | None
    """pick only: how far to look (1000)"""
    models: bool | None
    """pick only: models without colliders can be picked too"""

class Shape(Table):
    """in world space"""
    type: Literal["sphere"] | Literal["capsule"] | Literal["box"]
    center: Vector3 | None
    """sphere and box"""
    radius: float | None
    """sphere and capsule"""
    a: Vector3 | None
    """capsule: its ends"""
    b: Vector3 | None
    half: Vector3 | None
    """box: half its size"""
    rotation: Quaternion | None
    """box"""

class RayHit(Table):
    entity: Entity | None
    """nothing when the terrain was hit"""
    point: Vector3
    normal: Vector3
    distance: float
    fraction: float
    """sweep: 0 to 1 along the motion"""
    terrain: bool

class _ModuleSave:
    def write(self, slot: str, data: dict[Any, Any]) -> tuple[bool, str | None]:
        """false and why; slots are letters, digits, _ and -"""
    def read(self, slot: str) -> Table | None: ...
    def exists(self, slot: str) -> bool: ...
    def delete(self, slot: str) -> bool: ...
    def list(self) -> list[str]:
        """the slots, sorted"""
    def folder(self) -> str:
        """where they live"""
    def game(self, slot: str, meta: dict[Any, Any] | None = ..., options: SaveOptions | dict[str, Any] | None = ...) -> tuple[bool, str | None]:
        """everything: level, content entities, Random, Clock and registered sections. While a level is parked: every level whole, with its scripts' variables"""
    def load_game(self, slot: str, options: LevelOptions | dict[str, Any] | None = ...) -> bool:
        """takes effect next frame, then "game.loaded\""""
    def info(self, slot: str) -> SaveInfo | None: ...
    def register(self, name: str, section: SaveSection | dict[str, Any]) -> None:
        """your own part of a saved game"""
Save: _ModuleSave

class SaveOptions(Table):
    whole: bool | None
    """the running level whole too (all entities, timers, variables of scripts), when no level is parked"""

class SaveInfo(Table):
    meta: Table | None
    saved_at: int | None
    level: str | None

class SaveSection(Table):
    save: Callable[..., Any]
    load: Callable[..., Any]

class _ModuleSelection:
    def get(self) -> list[Entity]:
        """the selected units (a copy)"""
    def count(self) -> int: ...
    def contains(self, unit: Entity) -> bool: ...
    def set(self, units: Entity | Sequence[Entity]) -> None: ...
    def clear(self) -> None: ...
    def add(self, units: Entity | Sequence[Entity]) -> None: ...
    def remove(self, units: Entity | Sequence[Entity]) -> None: ...
    def toggle(self, unit: Entity) -> None: ...
    def type_of(self, unit: Entity) -> str:
        """what a double click compares: Selectable.type, else the content id, else the model"""
    def unit_at(self, x: float | None = ..., y: float | None = ...) -> Entity | None:
        """the Selectable under a pixel of the view; the mouse by default"""
    def units_in_rect(self, x0: float, y0: float, x1: float, y1: float) -> list[Entity]:
        """this team's units in a box of pixels"""
    def select_at(self, x: float | None = ..., y: float | None = ..., additive: bool | None = ...) -> Entity | None:
        """a click; nothing under it clears"""
    def select_rect(self, x0: float, y0: float, x1: float, y1: float, additive: bool | None = ...) -> list[Entity]: ...
    def select_same_type(self, unit: Entity, on_screen: bool | None = ..., additive: bool | None = ...) -> list[Entity]:
        """on screen unless on_screen is false"""
    def assign_group(self, n: int) -> None:
        """control group n becomes the selection (Ctrl + number key)"""
    def add_to_group(self, n: int) -> None: ...
    def group(self, n: int) -> list[Entity]: ...
    def recall_group(self, n: int, focus_camera: bool | None = ...) -> bool: ...
    def center(self, units: Sequence[Entity] | None = ...) -> tuple[float | None, float | None]:
        """x, z of the middle of the selection"""
    def configure(self, options: dict[Any, Any]) -> None:
        """team, click_pixels, drag_pixels, double_click, rings, ring_color, groups"""
    def enable(self, options: dict[Any, Any] | None = ...) -> None:
        """clicks, box dragging, double clicks, number keys and the rings under the selected"""
    def disable(self) -> None: ...
Selection: _ModuleSelection

class _ModuleOrders:
    def configure(self, options: dict[Any, Any]) -> None:
        """arrive, retarget, attack_interval, spacing"""
    def formation(self, n: int, spacing: float | None = ...) -> list[Table]:
        """n offsets { x, z } in a block, the middle one first"""
    def give(self, units: Entity | Sequence[Entity], order: dict[Any, Any], queued: bool | None = ...) -> None:
        """order = { kind = "move" | "attack" | "patrol" | "hold" | "stop", ... }; queued adds it to the end"""
    def move(self, units: Entity | Sequence[Entity], point: _Vector3, queued: bool | None = ..., options: dict[Any, Any] | None = ...) -> None:
        """many units spread around the point (options.spread = false: not)"""
    def attack(self, units: Entity | Sequence[Entity], target: Entity, queued: bool | None = ..., options: dict[Any, Any] | None = ...) -> None:
        """options.range, options.interval; the event orders.attack fires in range"""
    def patrol(self, units: Entity | Sequence[Entity], points: Sequence[_Vector3], queued: bool | None = ...) -> None: ...
    def hold(self, units: Entity | Sequence[Entity], queued: bool | None = ...) -> None: ...
    def stop(self, units: Entity | Sequence[Entity]) -> None:
        """forgets every order"""
    def current(self, unit: Entity) -> Table | None: ...
    def queued(self, unit: Entity) -> list[Table]: ...
    def count(self, unit: Entity) -> int:
        """the current order and the queued ones"""
    def waypoints(self, unit: Entity) -> list[Table]:
        """the points its orders go to, as { x, y, z }"""
    def enable(self, options: dict[Any, Any] | None = ...) -> None:
        """right click orders the selection (shift queues); options.team, options.can_attack"""
    def disable(self) -> None: ...
    def show_markers(self, on: bool | None = ...) -> None:
        """a mark on the ground where the selected are going"""
Orders: _ModuleOrders

class _ModulePlacement:
    def setup(self, options: dict[Any, Any]) -> Table:
        """cell (metres), origin, max_slope (degrees), max_height_diff, team, good, bad (colours)"""
    def snap(self, point: _Vector3) -> tuple[int, int]:
        """the grid cell under a world point"""
    def cell_for(self, def_: dict[Any, Any], point: _Vector3, rotation: int | None = ...) -> tuple[int, int]:
        """the corner cell that centres the footprint on the point"""
    def center(self, def_: dict[Any, Any], x: int, y: int, rotation: int | None = ...) -> Vector3: ...
    def cells(self, def_: dict[Any, Any], x: int, y: int, rotation: int | None = ...) -> list[Table]: ...
    def occupant(self, x: int, y: int) -> Entity | None: ...
    def occupy(self, building: Entity, x: int, y: int, w: int | None = ..., h: int | None = ...) -> None:
        """for buildings the scene already has"""
    def release(self, building: Entity) -> None: ...
    def clear(self) -> None: ...
    def can_place(self, def_: dict[Any, Any], x: int, y: int, rotation: int | None = ...) -> tuple[bool, str | None]:
        """false and "outside", "blocked", "steep", "uneven", "unexplored" or the check's reason"""
    def place(self, def_: dict[Any, Any], x: int, y: int, rotation: int | None = ...) -> Entity | None:
        """no preview and no checking"""
    def start(self, def_: dict[Any, Any]) -> None:
        """a preview follows the mouse; click places, R turns, right click or Escape cancels"""
    def cancel(self) -> None: ...
    def active(self) -> Table | None: ...
    def rotate(self, quarter_turns: int | None = ...) -> None: ...
    def rotation(self) -> int: ...
    def preview(self, x: int, y: int) -> tuple[bool, str | None]:
        """moves the preview to a cell without the mouse"""
    def confirm(self) -> Entity | None:
        """places the preview where it is, if it fits"""
Placement: _ModulePlacement

class _ModuleUI:
    def find(self, path: str) -> Entity | None:
        """an element by name, or a path from a root: "HUD/Score\""""
    def text(self, element: Entity) -> str: ...
    def set_text(self, element: Entity, text: str) -> None: ...
    def show(self, element: Entity, on: bool | None = ...) -> None: ...
    def hide(self, element: Entity) -> None: ...
    def visible(self, element: Entity) -> bool: ...
    def rect(self, element: Entity) -> UIRect:
        """in canvas units"""
    def focus(self, element: Entity | None = ...) -> None:
        """gives a TextBox the keyboard; nothing: takes it back"""
    def focused(self) -> Entity | None: ...
    def wants_mouse(self) -> bool:
        """the UI took the mouse"""
    def wants_keyboard(self) -> bool:
        """something is being typed in"""
    def pressed(self, element: Entity | None) -> bool:
        """the Button was pressed this frame"""
    def create(self, kind: str, name: str | None = ..., parent: Entity | None = ...) -> Entity:
        """"Canvas", "Label", "Button", "TextBox", "Image", "Panel", "CheckBox", "Slider", "ProgressBar", "Column", "Row", "Grid" ..."""
    def connect(self, element: Entity, event: str, handler: Callable[..., Any]) -> None:
        """"pressed", "toggled", "text_changed", "value_changed" ..."""
    def mouse(self, element: Entity) -> tuple[float | None, float | None]:
        """the mouse in the element's own space"""
    def pick(self) -> Entity | None:
        """the element under the mouse"""
    def mouse_down(self, button: int | None = ...) -> bool:
        """even over the UI"""
    def wheel(self) -> float:
        """wheel turns this frame, when over the UI"""
    def tween(self, element: Entity, property: str, to: float, seconds: float | None = ..., ease: str | None = ..., delay: float | None = ...) -> Entity | None:
        """tween(e, "Control.modulate.a", 0, 0.3)"""
    def stop_tweens(self, element: Entity) -> None: ...
    def translate(self, key: str) -> str: ...
    def set_language(self, name: str) -> bool: ...
    def language(self) -> str: ...
    def languages(self) -> list[str]: ...
    def load_strings(self, path: str) -> bool: ...
    def navigation_focus(self, element: Entity | None = ...) -> Entity | None:
        """the element keys and gamepads are on; sets it when given"""
    def open(self, dropdown: Entity, on: bool | None = ...) -> None: ...
    def selected(self, element: Entity) -> int:
        """a ListBox's, Dropdown's or Tabs' picked line, from 0; -1: none"""
    def select(self, element: Entity, index: int) -> None: ...
    def items(self, element: Entity) -> list[str]: ...
    def set_items(self, element: Entity, items: Sequence[str]) -> None: ...
    def mouse_position(self) -> tuple[float | None, float | None]:
        """the mouse in the game's pixels (what Physics.pick uses); nil when it is outside the view"""
    def entities_in_rect(self, x: float, y: float, w: float, h: float, component: str | None = ...) -> list[Entity]:
        """entities (with a Model, or that component) whose position is in a screen rectangle: a box dragged over units"""
    def set_row_count(self, table: Entity, rows: int) -> None:
        """a DataTable: how many rows the game has"""
    def set_cells(self, table: Entity, first: int, rows: Sequence[Sequence[Any]]) -> None:
        """the rows from 'first' (0-based, up to 512), each a list of values"""
    def view(self, table: Entity) -> tuple[int, int]:
        """the first row showing and how many"""
    def sort(self, table: Entity) -> tuple[int, bool]:
        """the column its title click picked (-1 none) and whether it is descending"""
    def set_nodes(self, view: Entity, nodes: Sequence[Any], links: Sequence[Any] | None = ...) -> None:
        """a NodeView: {id, x, y, w, h, text, color={r,g,b}} and {from, to, color}"""
    def frame_nodes(self, view: Entity) -> None:
        """pans and zooms to show every node"""
    def set_series(self, chart: Entity, index: int, values: Sequence[float], name: str | None = ..., color: Sequence[int] | None = ...) -> None:
        """a LineChart's series 1 to 8; up to a million values"""
UI: _ModuleUI

class UIRect(Table):
    x: float
    y: float
    w: float
    h: float

class _ModuleWidgets:
    def tooltip(self, canvas: Entity) -> Tooltip: ...
    def window(self, parent: Entity, title: str, x: float, y: float, w: float, h: float) -> WidgetWindow: ...
    def item_grid(self, parent: Entity, inventory: InventoryObject, options: dict[Any, Any] | None = ...) -> Any:
        """shows an Inventory's slots; stacks can be dragged"""
    def scroll_list(self, parent: Entity, x: float, y: float, w: float, h: float, row_height: float | None = ...) -> ScrollList: ...
    def dialogue_box(self, parent: Entity, options: dict[Any, Any] | None = ...) -> DialogueBox: ...
    def shop_screen(self, parent: Entity, shop: ShopObject, inventory: InventoryObject, tooltip: Tooltip | None = ...) -> Any: ...
Widgets: _ModuleWidgets

class Tooltip:
    def show(self, text: str, rect: UIRect | dict[str, Any] | None = ...) -> None:
        """follows the mouse unless given a rect"""
    def hide(self) -> None: ...

class WidgetWindow(Table):
    root: Entity
    body: Entity
    """put your own elements under it"""
    close: Entity
    title: Entity

class ScrollList:
    def add(self, text: str, on_press: Callable[..., Any] | None = ...) -> Entity: ...
    def clear(self) -> None: ...
    def scroll_to(self, row: int) -> None: ...

class DialogueBox:
    def show(self, runner: DialogueRunner) -> None: ...

world: World
"""the game's world (also self.world in entity scripts)"""
def print(*values: Any) -> None:
    """writes to the log, with tabs between the values"""

class World:
    def create(self) -> Entity:
        """a bare entity"""
    def spawn(self, name: str | None = ..., parent: Entity | None = ...) -> Entity:
        """a scene entity, with Name, Transform and Hierarchy"""
    def destroy(self, entity: Entity | None) -> None:
        """a scene entity goes with everything under it"""
    def alive(self, entity: Entity | None) -> bool: ...
    def has(self, entity: Entity | None, type: str) -> bool: ...
    def remove(self, entity: Entity | None, type: str) -> None: ...
    def count(self, type: str) -> int:
        """how many entities have it"""
    def name(self, entity: Entity | None) -> str: ...
    def set_name(self, entity: Entity, name: str) -> None: ...
    def parent(self, entity: Entity | None) -> Entity | None: ...
    def children(self, entity: Entity | None = ...) -> list[Entity]:
        """no entity: the roots"""
    def set_parent(self, entity: Entity, parent: Entity | None = ..., keep_world_position: bool | None = ...) -> bool: ...
    def position(self, entity: Entity) -> Vector3:
        """in the world"""
    def set_position(self, entity: Entity, position: _Vector3) -> None:
        """moves it there, wherever its parent is"""
    # components
    def get(self, entity: Entity | None, type: str) -> Any: ...
    def add(self, entity: Entity, type: str, fields: dict[str, Any] | Component | None = ..., **values: Any) -> Any: ...
    def each(self, *types: str) -> Iterator[Any]: ...
    # end of components

NavigationState = Literal["NAV_IDLE", "NAV_MOVING", "NAV_ARRIVED", "NAV_FAILED"]
class _ConstantsMouse:
    """button codes for Input"""
    LEFT: int
    RIGHT: int
    MIDDLE: int
Mouse: _ConstantsMouse
class _ConstantsKey:
    """key codes for Input"""
    SPACE: int
    ESCAPE: int
    ENTER: int
    TAB: int
    BACKSPACE: int
    LEFT_SHIFT: int
    RIGHT_SHIFT: int
    LEFT_CONTROL: int
    RIGHT_CONTROL: int
    LEFT_ALT: int
    RIGHT_ALT: int
    UP: int
    DOWN: int
    LEFT: int
    RIGHT: int
    F1: int
    F2: int
    F3: int
    F4: int
    F5: int
    F6: int
    F7: int
    F8: int
    F9: int
    F10: int
    F11: int
    F12: int
    A: int
    B: int
    C: int
    D: int
    E: int
    F: int
    G: int
    H: int
    I: int
    J: int
    K: int
    L: int
    M: int
    N: int
    O: int
    P: int
    Q: int
    R: int
    S: int
    T: int
    U: int
    V: int
    W: int
    X: int
    Y: int
    Z: int
Key: _ConstantsKey
class _ConstantsBind:
    """codes for Input.AddAction and Input.Rebind; keys are Key.W as they are"""
    MOUSE_LEFT: int
    MOUSE_RIGHT: int
    MOUSE_MIDDLE: int
    PAD_UP: int
    PAD_RIGHT: int
    PAD_DOWN: int
    PAD_LEFT: int
    PAD_Y: int
    PAD_B: int
    PAD_A: int
    PAD_X: int
    PAD_LB: int
    PAD_LT: int
    PAD_RB: int
    PAD_RT: int
    PAD_BACK: int
    PAD_GUIDE: int
    PAD_START: int
    PAD_LSTICK: int
    PAD_RSTICK: int
    LEFT_STICK_LEFT: int
    LEFT_STICK_RIGHT: int
    LEFT_STICK_UP: int
    LEFT_STICK_DOWN: int
    RIGHT_STICK_LEFT: int
    RIGHT_STICK_RIGHT: int
    RIGHT_STICK_UP: int
    RIGHT_STICK_DOWN: int
Bind: _ConstantsBind
