// What scripts can call, for editors: completion, and what every function takes and gives.
// Generated from the engine's script API: do not edit.

/** An entity's number. No entity is undefined. */
type Entity = number;
interface Vector2 { x: number; y: number }
interface Vector3 { x: number; y: number; z: number }
interface Vector4 { x: number; y: number; z: number; w: number }
interface Quaternion { x: number; y: number; z: number; w: number }
/** Each part is 0 to 255. */
interface Color { r: number; g: number; b: number; a: number }
interface Ray { position: Vector3; direction: Vector3 }

/** The components by name. The editor adds the project's to it. */
interface Components {}
/** A component, in place: reading and writing its fields reads and writes the entity's. */
type ComponentOf<K> = K extends keyof Components ? Components[K] : any;
type ComponentName = keyof Components | (string & {});
type PartsOf<T> = { [K in keyof T]?: T[K] extends object ? PartsOf<T[K]> | number[] : T[K] };

/** Everything Lua scripts and the game's own C code define: Lua.name */
declare const Lua: any;

declare const Accessibility: {
    /** UI text size, 0.75 .. 1.75 times what the game designed */
    TextScale(): number;
    SetTextScale(scale: number): void;
    /** Every UI in black, white and yellow, whatever its theme and colours (pictures are left alone) */
    HighContrast(): boolean;
    SetHighContrast(on: boolean): void;
    /** Tweens go straight to where they end (looping ones rest where they started). A game should also leave out screen shake and flashes of its own when this is on. */
    ReduceMotion(): boolean;
    SetReduceMotion(on: boolean): void;
    /** Every option here, and the look settings, back to normal (bindings: Input_ResetBindings) */
    Reset(): void;
};

declare const AnimationGraph: {
    SetFloat(entity: Entity, name: string, value: number): boolean;
    SetBool(entity: Entity, name: string, value: boolean): boolean;
    Trigger(entity: Entity, name: string): boolean;
    GetFloat(entity: Entity, name: string): number;
    /** the state's name ("" if none yet) */
    State(entity: Entity): string;
};

declare const Audio: {
    /** 0..1; 1 for an unknown name */
    BusVolume(bus: string): number;
    /** "master", "music", "sfx", "voice", "ambient", "ui" */
    SetBusVolume(bus: string, volume: number): void;
    SetBusMuted(bus: string, muted: boolean): void;
    BusMuted(bus: string): boolean;
    /** false: no file, or none set; the buses are left as they were */
    LoadSettings(): boolean;
    /** now, instead of waiting; false: none set, or it could not be written */
    SaveSettings(): boolean;
    /** every bus back to full volume, unmuted (and saved, with a file) */
    ResetBuses(): void;
    /** not positioned (UI, a stinger) */
    Play(sound: string, bus: string, volume: number): number;
    /** positioned; 0 distances: 2 and 40 m */
    PlayAt(sound: string, position: Vector3, bus: string, volume: number, min_distance: number, max_distance: number): number;
    /** positioned, until stopped */
    PlayLoop(sound: string, position: Vector3, bus: string, volume: number, min_distance: number, max_distance: number): number;
    Stop(handle: number): void;
    IsPlaying(handle: number): boolean;
    SetPosition(handle: number, position: Vector3): void;
    SetVolume(handle: number, volume: number): void;
    /** sounds playing now */
    VoiceCount(): number;
    /** Music: one track on the music bus; a new track fades in while the old one fades out. */
    PlayMusic(sound: string, fade_seconds: number): void;
    StopMusic(fade_seconds: number): void;
    MusicPlaying(): boolean;
    /** A source component by hand */
    PlaySource(entity: Entity): void;
    StopSource(entity: Entity): void;
};

declare const Decal: {
    /** A new entity with a Decal lying on a surface: at a point, on a surface facing 'normal' (a raycast gives both), 'size' metres across, turned 'turn' degrees, gone after 'seconds' (0: stays). */
    Place(material: string, at: Vector3, normal: Vector3, size: number, turn: number, seconds: number): Entity | undefined;
};

declare const Input: {
    /** up to 2 keys per action */
    Bind(action: number, key: number): void;
    /** held this frame */
    Down(action: number): boolean;
    /** went down this frame */
    Pressed(action: number): boolean;
    /** with the player's look settings */
    MouseDelta(): [number, number];
    /** Lock and hide the mouse cursor (the camera then follows mouse movement); false gives it back. The editor and a game's exit always release it. */
    SetMouseLocked(locked: boolean): void;
    MouseLocked(): boolean;
    /** Keys and mouse buttons directly (raylib codes; in Lua, Key.W, Mouse.LEFT ...) */
    KeyDown(key: number): boolean;
    KeyPressed(key: number): boolean;
    KeyReleased(key: number): boolean;
    MouseDown(button: number): boolean;
    MousePressed(button: number): boolean;
    /** Declares an action and its default bindings (again is harmless). A binding the player already changed is kept. */
    AddAction(action: string, key: number, other_key: number, pad: number): void;
    ActionDown(action: string): boolean;
    ActionPressed(action: string): boolean;
    /** 0..1: how far a stick is pushed, 1 for a held key */
    ActionValue(action: string): number;
    ActionCount(): number;
    /** 0 .. count-1, in the order they were added */
    ActionName(index: number): string;
    /** 0 .. INPUT_SLOTS-1 */
    Binding(action: string, slot: number): number;
    /** the player's choice; code 0 empties the slot */
    Rebind(action: string, slot: number, code: number): void;
    /** every action back to its defaults, held again */
    ResetBindings(): void;
    /** "W", "Left mouse", "Pad A" ... "-" for 0 */
    CodeName(code: number): string;
    /** Another action already using code, or "" (for a warning on a rebinding screen) */
    Conflict(action: string, code: number): string;
    /** For a "press a key" screen: the next key, button or stick push goes into the slot. Escape or pad Start cancels. While it waits (and on the frame it takes one) the game and UI get no input. */
    StartRebind(action: string, slot: number): void;
    Rebinding(): boolean;
    CancelRebind(): void;
    /** Hold or toggle: a toggle action is down from one press to the next */
    SetToggle(action: string, toggle: boolean): void;
    Toggle(action: string): boolean;
    /** Looking around: a multiplier (0.1 .. 5) and inverted up/down, applied to Input_MouseDelta, the right stick and the FollowCamera */
    LookSensitivity(): number;
    SetLookSensitivity(multiplier: number): void;
    LookInvertY(): boolean;
    SetLookInvertY(invert: boolean): void;
};

declare const Log: {
    /** Log_Info("%s", text) */
    Print(text: string): void;
    /** Log_Warning("%s", text) */
    PrintWarning(text: string): void;
    /** Log_Error("%s", text) */
    PrintError(text: string): void;
};

declare const Material: {
    /** still being compressed: for a loading screen */
    PicturesLeft(): number;
    /** until none are left */
    WaitForPictures(): void;
};

declare const Navigation: {
    /** Sends the agent to a point. False if the entity has no NavAgent. */
    SetTarget(entity: Entity, target: Vector3): boolean;
    Stop(entity: Entity): void;
    State(entity: Entity): NavigationState;
    /** Sends every agent whose NavAgent.group is 'group' to a target, together: one flow field is made for the squad (not a path each) and each agent walks to target + its formation slot, turned to face the way the squad goes. Returns how many agents were sent. Agents with a radius keep from overlapping, whether they are in a squad or not. */
    SetGroupTarget(group: number, target: Vector3): number;
    /** Switches an entity's NavObstacle on or off. False if it has none. */
    SetObstacle(entity: Entity, enabled: boolean): boolean;
    /** Path searching an Update may do, in floor spans looked at (default 3000: about 2 ms on a desktop processor). Agents over it stand until a later frame, so that many new targets at once do not stall one frame. At least one path is found each frame. 0 = no limit. */
    SetPathBudget(spans: number): void;
    /** the way as points; partial: as near as it gets */
    find(from: Vector3, to: Vector3, partial?: boolean): Vector3[] | undefined;
    /** the closest walkable point */
    nearest(point: Vector3, max_distance?: number): Vector3 | undefined;
    /** whether the straight line between them can be walked */
    walkable(from: Vector3, to: Vector3): boolean;
    /** whether a NavObstacle blocks the mesh there */
    blocked(point: Vector3): boolean;
    /** a mesh is loaded */
    ready(): boolean;
    /** bakes the colliders now; also the number of spans */
    bake(): [boolean, number | undefined];
    /** bakes each loaded world cell to its own .navmesh (worldcells.h); agents then walk across cells */
    bake_cells(overwrite?: boolean): number | undefined;
    /** a .navmesh file in the project */
    load(path: string): boolean;
    save(path: string): boolean;
};

declare const Network: {
    /** opens this game to others (port 0: any free one); it goes on as it was. max_players counts the host. False if the port cannot be used */
    Host(port: number, max_players: number): boolean;
    /** returns at once; the event "network.connected" or "network.disconnected" (with the reason) follows */
    Join(address: string, port: number): boolean;
    /** or stop hosting; back to playing alone */
    Leave(): void;
    /** this machine decides: hosting, or playing alone */
    IsHost(): boolean;
    /** hosting, or joined to a host */
    IsOnline(): boolean;
    /** "offline", "hosting", "connecting" or "connected" */
    Status(): string;
    /** this program runs with no window (a server): there is no local player, so do not place a character for player 0 */
    IsDedicated(): boolean;
    /** the port this machine hosts on; 0 if it does not */
    Port(): number;
    /** what the others see; up to 31 bytes */
    SetPlayerName(name: string): void;
    /** a host's joiners must have set the same one; "" = none */
    SetPassword(password: string): void;
    /** what a search shows for this host; "" = hide from searches */
    SetGameTitle(title: string): void;
    /** which player this machine is; the host is 0 */
    LocalPlayer(): number;
    /** with the host; 1 when playing alone */
    PlayerCount(): number;
    HasPlayer(player: number): boolean;
    /** "" if there is no such player */
    PlayerName(player: number): string;
    /** milliseconds there and back; the host knows everyone's, others only the host's */
    Ping(player: number): number;
    /** host */
    Kick(player: number, reason: string): void;
    /** looks for hosts on the local network; the event "network.found" follows for each */
    Search(port: number): void;
    /** its number, the same on every machine, to put in a message; 0 if it is not shared */
    EntityId(entity: Entity): number;
    /** nothing if there is no such entity (any more) */
    EntityFromId(id: number): Entity | undefined;
    /** the player it belongs to; 0 (the host) unless given away */
    Owner(entity: Entity): number;
    /** it belongs to the player at this machine */
    IsMine(entity: Entity): boolean;
    /** host */
    SetOwner(entity: Entity, player: number): void;
    /** puts it there with no gliding; the host for any entity, an owner for theirs */
    Teleport(entity: Entity, position: Vector3): void;
    /** seconds, the same moment on every machine (to within a few hundredths) */
    Time(): number;
    /** host: updates sent a second; 30 to begin with, 5 to 120 */
    SetTickRate(per_second: number): void;
    /** a bad connection on purpose, each way; 0, 0, 0 ends it */
    Simulate(latency_ms: number, jitter_ms: number, loss_percent: number): void;
    /** sent and received lately */
    BytesPerSecond(): number;
    /** host */
    RemoveData(name: string): boolean;
    /** goes up with every change; 0 if there is no such block */
    DataVersion(name: string): number;
    /** everything the host shared is here (always true on the host) */
    DataReady(): boolean;
    /** client: tell the host what is held; it sends whatever differs */
    VerifyData(): void;
    /** host: what each player is sent a second */
    SetDataRate(bytes_per_second: number): void;
    /** host: places a prefab for every player, those who join later too */
    Spawn(prefab: string, position?: Vector3, options?: NetworkSpawnOptions): Entity;
    /** everyone in the game, the host (0) first; when playing alone, just you */
    Players(): NetworkPlayer[];
    /** host: a named value every player can Get, on a shared entity or (no entity) on the game; plain data up to 4 KB; nothing removes it */
    Set(entity: Entity | undefined, name: string, value: any): void;
    /** host: a block of bytes every player holds a copy of (a simulation's state; up to 512 MB). Only what changed is sent, a little each tick; a late joiner is brought up to date */
    SetData(name: string, bytes: string): boolean;
    /** host: change bytes inside a block (offset from 0); only the chunks it touches are sent */
    PatchData(name: string, offset: number, bytes: string): boolean;
    /** the block's bytes (a copy), nil if there is none. Check Network.DataReady() on a client first */
    GetData(name: string): string | undefined;
    /** the value the host set */
    Get(entity: Entity | undefined, name: string, default_?: any): any;
    /** what to do with a message of that name; one handler each, a new one replaces it */
    On(name: string, handler: ((sender: number, ...values: any[]) => any) | undefined): void;
    /** a message to the host; the host's own come straight back. Plain data, up to 64 KB, always arrives and in order */
    SendHost(name: string, ...values: any[]): boolean;
    /** host: to every player, this one too */
    SendAll(name: string, ...values: any[]): boolean;
    /** host: to one player */
    SendTo(player: number, name: string, ...values: any[]): boolean;
    /** runs net_<name>(self, sender, ...) of the entity's script on the host */
    CallHost(entity: Entity, name: string, ...values: any[]): boolean;
    /** host: runs it on every machine, this one too */
    CallAll(entity: Entity, name: string, ...values: any[]): boolean;
    /** host: runs it on the machine of the entity's owner */
    CallOwner(entity: Entity, name: string, ...values: any[]): boolean;
};

declare const Noise: {
    /** a different seed gives a different world */
    SetSeed(seed: number): void;
    Seed(): number;
    /** range -1..1 */
    Value3(x: number, y: number, z: number): number;
    /** layered, range -1..1 */
    Fractal3(x: number, y: number, z: number, octaves: number): number;
};

declare const Physics2D: {
    /** world units / s / s; default 0, -20 */
    SetGravity(gravity: Vector2): void;
    /** Moves an entity with a Collider2D by velocity * dt, sliding along what stops it, and returns the velocity that is left (0 on an axis that was blocked). Sets the Body2D's on_floor... */
    MoveAndSlide(entity: Entity, velocity: Vector2, dt: number): Vector2;
    OnFloor(entity: Entity): boolean;
    OnWall(entity: Entity): boolean;
    OnCeiling(entity: Entity): boolean;
    /** The first solid thing from 'from' to 'to' (nil: nothing, or a tile: see RaycastPoint). */
    Raycast(from: Vector2, to: Vector2): Entity | undefined;
    /** where the ray stops: 'to' if nothing */
    RaycastPoint(from: Vector2, to: Vector2): Vector2;
    /** a solid thing in the box */
    OverlapBox(centre: Vector2, size: Vector2): Entity | undefined;
    OverlapCircle(centre: Vector2, radius: number): Entity | undefined;
};

declare const Quality: {
    /** For the game's options menu. "Low", "Medium", "High", "Ultra", or "Custom" when a setting was changed by itself */
    Level(): string;
    /** false: no such level */
    SetLevel(name: string): boolean;
    /** One setting by its name: "render_scale", "shadow_size", "shadow_cascades", "shadow_distance", "lamp_shadows", "draw_distance", and 0 or 1 for "relief", "bloom", "occlusion", "screen_reflections", "sun_rays", "focus", "motion_blur", "mist", "flares". "antialiasing" is 0, 1 or 2, "texture_size" pixels (0: no limit), "texture_filter" 1 to 16, "grass" 0 to 1. Get gives 0 for an unknown name */
    Get(name: string): number;
    /** false: no such setting. Values out of range are brought into it */
    Set(name: string, value: number): boolean;
    /** back to the level this computer starts with */
    Reset(): void;
};

declare const ReflectionProbe: {
    /** Takes a probe's picture again, over the next frames. ENTITY_NULL: every probe's. */
    Capture(entity: Entity): void;
};

declare const Scatter: {
    /** For Lua: the Scatter component of entity e */
    Count(entity: Entity): number;
    Add(entity: Entity, position: Vector3, yaw: number, scale: number): void;
    Clear(entity: Entity): void;
    Erase(entity: Entity, centre: Vector3, radius: number): number;
    Save(entity: Entity): boolean;
    /** Fills a rectangle (x1, z1)..(x2, z2) of the terrain: density per 100 m2, scale between min and max, ground no steeper than max_slope degrees, between min_h and max_h metres, no two closer than spacing. */
    Fill(entity: Entity, x1: number, z1: number, x2: number, z2: number, density: number, min_scale: number, max_scale: number, max_slope: number, min_h: number, max_h: number, spacing: number, seed: number): number;
    FillCircle2(entity: Entity, centre: Vector3, radius: number, density: number, min_scale: number, max_scale: number, max_slope: number, min_h: number, max_h: number, spacing: number, seed: number): number;
};

declare const Scene: {
    /** Where a world point is on a screen of width x height pixels, seen through the main camera (call Scene_UpdateTransforms first). False (and *out untouched) when there is no camera or the point is behind it. */
    WorldToScreen(point: Vector3, width: number, height: number): [boolean, Vector2];
    /** it and everything under it */
    DestroyTree(root: Entity): void;
    Parent(entity: Entity): Entity | undefined;
    FirstChild(entity: Entity): Entity | undefined;
    NextSibling(entity: Entity): Entity | undefined;
    IsAncestor(ancestor: Entity, entity: Entity): boolean;
    /** Root entities in order: Scene_FirstRoot, then Scene_NextSibling. */
    FirstRoot(): Entity | undefined;
    /** "" if it has none */
    Name(entity: Entity): string;
    SetName(entity: Entity, name: string): void;
    /** every WorldTransform, parents first */
    UpdateTransforms(): void;
    /** moves every playing Animator on by dt seconds */
    Animate(dt: number): void;
    WorldPosition(entity: Entity): Vector3;
    SetWorldPosition(entity: Entity, p: Vector3): void;
    /** So are models, Scatter chunks and grass behind something large: still, solid models and the ground hide what is behind them. On by default. */
    SetHiding(on: boolean): void;
    Hiding(): boolean;
    /** 0 = no limit */
    SetDrawDistance(metres: number): void;
    DrawDistance(): number;
};

declare const Animator: {
    /** Starts clip ("" = the first one) on e's Animator, fading from what it plays now over fade seconds (0 = cut). Playing it again while it is already the current clip changes nothing. Adds no Animator: false if e has none. Starts it playing from time 0. */
    Play(entity: Entity, clip: string, fade: number): boolean;
    /** the clip it plays ("" if none) */
    Clip(entity: Entity): string;
    /** a crossfade is still running */
    Fading(entity: Entity): boolean;
};

declare const Spline: {
    /** 0 if it has no Spline */
    PointCount(entity: Entity): number;
    IsClosed(entity: Entity): boolean;
    /** metres, in the world */
    Length(entity: Entity): number;
    /** Where the entity's curve is a distance along it, and the unit direction it runs there. False if it has no curve. */
    PointAt(entity: Entity, distance: number): [boolean, Vector3, Vector3];
    /** The point on the entity's curve nearest to a world point: how far along it is, and where. False if it has no curve. */
    Closest(entity: Entity, point: Vector3): [boolean, number, Vector3];
    /** Control point number (from 1) in the world; zero when there is none */
    Point(entity: Entity, number: number): Vector3;
    /** moves a control point (world position) */
    SetPoint(entity: Entity, number: number, position: Vector3): boolean;
    /** at the end */
    AddPoint(entity: Entity, position: Vector3): boolean;
    RemovePoint(entity: Entity, number: number): boolean;
};

declare const Camera2D: {
    /** strength: world units */
    Shake(camera: Entity, strength: number, seconds: number): void;
};

declare const SpriteAnimator: {
    /** Plays a clip from its start ("" = the sheet's first). Asking for the clip already playing changes nothing. False if the entity has no SpriteAnimator. */
    Play(entity: Entity, clip: string): boolean;
    /** a clip that does not loop is at its end */
    Finished(entity: Entity): boolean;
};

declare const OverheadCamera: {
    /** Pixels of the game view (x, y: from its top left; width and height of the view) to the ground */
    GroundAt(x: number, y: number, view_w: number, view_h: number): [boolean, Vector3];
    /** The same for the mouse, in the game view */
    CursorGround(): [boolean, Vector3];
    /** Moves the camera rig's focus to x, z (a click on the minimap). False without a rig. */
    LookAt(x: number, z: number): boolean;
};

declare const Fog: {
    /** Makes the fog: a grid of width x height cells over the rectangle (x, z, size_x, size_z), unexplored for every team (teams 1 .. FOG_MAX_TEAMS). Heights come from the terrain, so run Fog.RefreshHeights after it changes. */
    Setup(width: number, height: number, x: number, z: number, size_x: number, size_z: number, teams: number): boolean;
    /** no fog at all: hidden models are seen again, and its overlay leaves the ground at the next Fog_Step */
    Clear(): void;
    Active(): boolean;
    RefreshHeights(): void;
    /** Every Vision's sight is worked out this often (seconds, default 0.2); 0: only when Fog.Update is called */
    SetInterval(seconds: number): void;
    /** the teams' sight now: what was seen stays explored */
    Update(): void;
    /** Uncovers a circle by hand for this frame's sight (Fog.Update starts again from what Vision components see) */
    Reveal(team: number, x: number, z: number, radius: number, eye_height: number): void;
    /** 0 unexplored, 1 explored, 2 in sight; -1: no fog there */
    StateAt(team: number, x: number, z: number): number;
    Visible(team: number, x: number, z: number): boolean;
    /** seen once, now or before */
    Explored(team: number, x: number, z: number): boolean;
    /** the whole map (a cheat, a scouting reward), or back to dark */
    ExploreAll(team: number, explored: boolean): void;
    /** whose eyes the screen shows: Vision.hide_in_fog models of other teams hide; -1: nobody's */
    SetViewer(team: number): void;
    Viewer(): number;
    /** Shows the viewer's fog on the terrain as overlay 'slot' (0 or 1); -1 takes it off. The overlay is the fog's own grid. */
    Show(slot: number): boolean;
    /** A team's explored cells for a save file, and back. The text is run-length coded; valid until the next call. */
    Dump(team: number): string;
    /** A Fog.Setup later in the same frame, or the first one when there is no fog yet, starts with it (a saved game is read before its level's scripts start). */
    Restore(team: number, text: string): boolean;
};

declare const Minimap: {
    /** The ground seen from above, baked into a picture for the Minimap widget (gui.h) to draw. Colours follow the height, shaded by the slope; 'size' pixels a side (up to 1024). */
    Bake(size: number, x: number, z: number, size_x: number, size_z: number): boolean;
    Clear(): void;
    /** a right click on the map sends the selection there */
    orders(element: Entity, options?: Record<string, any>): void;
};

declare const Strategy: {
    /** The game view's size in pixels (what UI.entities_in_rect and the mouse use); the window's when it is all of it */
    ViewSize(): [number, number];
    /** a part of the ground markers: fn calls add(x, z, half_x, half_z, angle, shape, color, thickness) for each */
    add_markers(name: string, fn: ((add: ((...values: any[]) => any)) => any)): void;
    remove_markers(name: string): void;
};

declare const GameSpeed: {
    /** How fast the game runs: the scripts, physics, navigation, timers and the Clock all get the time times this. The UI, the camera rig and the sound settings keep real time, so a paused game can still be looked around and given orders in. Not saved. 0 pauses; up to 16. */
    Set(speed: number): void;
    Get(): number;
    /** pauses, keeping the speed to come back to */
    Pause(paused: boolean): void;
    Paused(): boolean;
    /** what the frame's time is multiplied by: 0 paused, else the speed */
    Scale(): number;
    /** seconds of real time since the game started: keeps counting while paused (double clicks, key repeats) */
    RealTime(): number;
    /** while paused: the next frame runs once at the normal 1/60 s step */
    Step(): void;
};

declare const Terrain: {
    Cells(): number;
    Spacing(): number;
    /** metres per side */
    Size(): number;
    /** middle of the grid, on the ground */
    Center(): Vector3;
    /** outside: the nearest edge */
    HeightAt(x: number, z: number): number;
    /** the ground's up direction */
    NormalAt(x: number, z: number): Vector3;
    Contains(x: number, z: number): boolean;
    /** First point where the ray meets the ground within max_dist metres; false if none. */
    Raycast(ray: Ray, max_dist: number): [boolean, Vector3];
    /** 0 outside the grid */
    GetSample(ix: number, iz: number): number;
    SetSample(ix: number, iz: number, h: number): void;
    GetWeight(ix: number, iz: number, layer: number): number;
    /** The same for layers 0..3 alone, in r, g, b, a. SetSplat takes the others away. */
    GetSplat(ix: number, iz: number): Color;
    SurfaceAt(x: number, z: number): string;
    /** 0..7, -1 over a hole or outside */
    LayerAt(x: number, z: number): number;
    LayerSurface(layer: number): string;
    /** the cell under the point */
    IsHole(x: number, z: number): boolean;
    SetHole(ix: number, iz: number, hole: boolean): void;
    HoleCount(): number;
    /** a smooth hill, or a crater when metres is below 0 */
    Raise(x: number, z: number, radius: number, metres: number): void;
    /** level ground at that height, easing out over its outer third */
    Flatten(x: number, z: number, radius: number, height: number): void;
    /** amount 0..1: how much of the layer (0..7) is added */
    Paint(x: number, z: number, radius: number, layer: number, amount: number): void;
    /** false closes the holes there */
    CutHole(x: number, z: number, radius: number, open: boolean): void;
    /** layer 0..7 */
    LayerTint(layer: number): Color;
    /** at once and without cost: grass that turns yellow in autumn */
    SetLayerTint(layer: number, tint: Color): void;
    /** width 0 removes it */
    SetOverlay(slot: number, width: number, height: number, x: number, z: number, size_x: number, size_z: number): boolean;
    /** NaN outside */
    OverlayAt(slot: number, x: number, z: number): number;
    /** a three-colour ramp */
    SetOverlayColors(slot: number, low: Color, mid: Color, high: Color, lo: number, hi: number): void;
    /** every cell */
    FillOverlay(slot: number, value: number): void;
    /** the cells whose centre is within radius */
    PaintOverlay(slot: number, x: number, z: number, radius: number, value: number): void;
    /** Decal number 'index' (0 up; at most one past the last set); Terrain.ClearDecals() removes them all. shape: 0 disc, 1 ring, 2 square, 3 frame, 4 image */
    SetDecal(index: number, center: Vector2, size: Vector2, angle: number, shape: number, color: Color, thickness: number): void;
    ClearDecals(): void;
    /** true if the ground under the point is in memory (a map: always) */
    IsLoadedAt(x: number, z: number): boolean;
    /** per side; 1 for a map */
    Regions(): number;
    /** cells per region side; a map: its cells */
    RegionCells(): number;
};

declare const TileMap: {
    /** -1: empty */
    Get(entity: Entity, x: number, y: number): number;
    /** -1 clears */
    Set(entity: Entity, x: number, y: number, tile: number): boolean;
    Fill(entity: Entity, x: number, y: number, width: number, height: number, tile: number): void;
    /** the cell a world point is in */
    Cell(entity: Entity, point: Vector3): Vector2;
    /** a solid tile is there */
    Solid(entity: Entity, x: number, y: number): boolean;
};

declare const Timeline: {
    /** Starts the entity's timeline from its beginning (restart) or from where it is paused. False if it has none. */
    Play(entity: Entity, restart: boolean): boolean;
    Pause(entity: Entity): boolean;
    /** Stops it and goes back to the start (what it changed goes back too, if its Timeline says restore) */
    Stop(entity: Entity): boolean;
    /** Jumps to a time: the world is set to it next update, with no events or sounds on the way */
    Seek(entity: Entity, seconds: number): boolean;
    IsPlaying(entity: Entity): boolean;
    /** played to its end (not looping) */
    Finished(entity: Entity): boolean;
    Time(entity: Entity): number;
};

declare const VoxelWorld: {
    /** Density at a point (positive solid, negative air; about 1 per metre below a surface) and its material. */
    GetDensity(entity: Entity, x: number, y: number, z: number): number;
    GetMaterial(entity: Entity, x: number, y: number, z: number): number;
    /** true when the point is inside solid ground */
    IsSolid(entity: Entity, x: number, y: number, z: number): boolean;
    /** Sets one voxel (whole metres) to a density and material. false only if the world's edit list is full. */
    SetVoxel(entity: Entity, x: number, y: number, z: number, density: number, material: number): boolean;
    /** A round brush: dig removes ground within radius metres of the point; build adds the material there. Both return how many voxels changed. */
    Dig(entity: Entity, x: number, y: number, z: number, radius: number): number;
    Build(entity: Entity, x: number, y: number, z: number, radius: number, material: number): number;
    /** The first ground along a ray: true with the point where it enters in 'hit'. */
    Raycast(entity: Entity, origin: Vector3, direction: Vector3, max_distance: number): [boolean, Vector3];
    SaveEdits(entity: Entity): boolean;
};

declare const Water: {
    /** The surface height of the highest water over (x, z), or WATER_NONE. Needs Scene_UpdateTransforms (it reads WorldTransform). */
    LevelAt(x: number, z: number): number;
    /** Whether the point is below the surface of some water (inside its sheet). */
    Contains(p: Vector3): boolean;
    /** The height of the surface with its waves at this moment (LevelAt is without them), or WATER_NONE: for things that float. */
    WaveAt(x: number, z: number): number;
    /** How far below the surface the point is (0 when it is not in water). */
    Depth(p: Vector3): number;
};

declare const Wind: {
    /** direction times strength now, gusts included: for smoke, flags and sails of the game's own */
    At(position: Vector3): Vector3;
};

declare const WorldCells: {
    /** Loads every cell around the focus now, without waiting for the worker threads: for a start, or after a jump across the map. The game does it by itself at the start of a level. */
    LoadNow(): void;
    /** Are all the cells that cover this point loaded? (a and b are x and z, or x and y in an XY world). True when the scene has no WorldCells. */
    IsLoaded(a: number, b: number): boolean;
    /** How many cells are loaded, and how many are still being read or made. */
    Loaded(): number;
    Pending(): number;
    /** The root entity of the cell at a point (ENTITY_NULL if it is not loaded): put things there to keep them with the cell. */
    RootAt(a: number, b: number): Entity | undefined;
    /** Everything that changed in every cell, as text (empty when nothing did). Loaded cells are compared now. The text is valid until the next call. */
    State(): string;
    /** Puts the changes back (as WorldCells_State gave them): cells that are loaded are made again with them. */
    Restore(state: string): boolean;
    /** Forgets what changed in the cells, for a new game. */
    Forget(): void;
    /** Cuts a scene file into cells: each top-level entity (with everything under it) goes into the cell its position is in (entities for the whole scene, such as the camera and lights, are left out; see WorldCells_CutScene). Writes <folder>/c<x>_<z>.scene for every cell that gets something, and returns how many (-1 on an error). Paths are in the project. axis: 0 for x and z, 1 for x and y. */
    Split(scene: string, folder: string, cell_size: number, axis: number): number;
};

declare const Path: {
    /** the cells to walk and what they cost */
    find(from_x: number, from_y: number, to_x: number, to_y: number, options?: PathOptions): [any[] | undefined, number | undefined];
    /** cheapest first */
    reachable(x: number, y: number, budget: number, options?: PathOptions): any[];
    distance(from_x: number, from_y: number, to_x: number, to_y: number, options?: PathOptions): number | undefined;
};

interface PathOptions {
    floor?: number;
    diagonals?: boolean;
    walkable?: ((x: number, y: number) => boolean);
    cost?: ((x: number, y: number) => number);
    blocked?: ((x: number, y: number) => boolean);
    /** stop next to the goal */
    adjacent?: boolean;
    max_cost?: number;
    max_nodes?: number;
}

declare const AI: {
    /** { start, states = { name = { enter, think, exit } } }; states are given the brain */
    define(name: string, behaviour: Record<string, any>): void;
    /** "hunter", "patrol", "flee" and "ranged" are built in */
    attach(entity: Entity, behaviour: string | Record<string, any>, settings?: Record<string, any>): Brain;
    detach(entity: Entity): void;
    brain(entity: Entity): Brain | undefined;
    /** a brain's entity stands on that cell */
    occupied(x: number, y: number): any;
    /** turn mode: every brain thinks once */
    take_turns(): void;
};

interface Brain {
    entity: Entity;
    state: string;
    /** the settings given to AI.attach */
    cfg: any;
    /** yours to keep things in */
    mem: any;
    cell(): [number, number, number];
    set_state(name: string): void;
    sees(other: Entity, range?: number): boolean;
    /** in cells */
    distance_to(other: Entity): number;
    path_to(x: number, y: number, options?: PathOptions): [any[] | undefined, number | undefined];
    move(path: any): boolean;
    walking(): boolean;
    wander(radius?: number): boolean;
}

declare const Content: {
    kind(kind: string, spec: ContentKind): void;
    define(kind: string, id: string, definition: Record<string, any>): boolean;
    /** a .json or .lua file of definitions; returns how many */
    load(path: string): number | undefined;
    /** every file again */
    reload(): void;
    has(kind: string, id: string): boolean;
    /** shared: do not change it (Content.copy) */
    get(kind: string, id: string): any;
    copy(kind: string, id: string): any;
    ids(kind: string): string[];
    kinds(): string[];
    spawn(kind: string, id: string, position?: Vector3, parent?: Entity): Entity | undefined;
    /** the kind, id and definition an entity was made from */
    of(entity: Entity): [string | undefined, string | undefined, any];
    entities(kind?: string, id?: string): Entity[];
    find(kind?: string, id?: string): Entity | undefined;
    /** a table that belongs to the entity and is saved with it */
    data(entity: Entity): any;
    /** gives new ContentRef entities their definitions now; the engine does it every frame */
    apply_pending(): void;
    /** what a level remembers of its content; no level: all of them */
    forget(level?: string): void;
};

interface ContentKind {
    defaults?: Record<string, any>;
    required?: string[];
}

/** repeatable random numbers: the same seed gives the same ones everywhere */
declare const Random: {
    /** no seed: from the time; returns the one used */
    seed(seed?: number): number;
    /** low to high; with one number, 1 to it */
    int(low: number, high?: number): number;
    /** 0 to 1; with one number, 0 to it */
    float(low?: number, high?: number): number;
    /** true that often (0 to 1) */
    chance(probability: number): boolean;
    /** dice: roll(2, 6, 1) is 2d6+1 */
    roll(count: number, sides: number, bonus?: number): number;
    pick(list: any[]): any;
    /** the array, shuffled; Lua's own table is changed in place */
    shuffle(list: any[]): any[];
    state(): number[];
    set_state(state: number[]): void;
    /** another stream, apart from the main one */
    new(seed?: number): RandomStream;
};

interface RandomStream {
    seed(seed?: number): number;
    int(low: number, high?: number): number;
    float(low?: number, high?: number): number;
    chance(probability: number): boolean;
    roll(count: number, sides: number, bonus?: number): number;
    pick(list: any[]): any;
    shuffle(list: any[]): any[];
    state(): number[];
    set_state(state: number[]): void;
}

/** a bus for game events; "door.*" and "*" match many names */
declare const Events: {
    /** returns a handle for Events.off; with an owner it goes when that entity dies */
    on(name: string, handler: ((...values: any[]) => any), owner?: Entity): number;
    once(name: string, handler: ((...values: any[]) => any), owner?: Entity): number;
    off(handle: number): boolean;
    /** calls the handlers now; returns how many ran */
    emit(name: string, ...values: any[]): number;
    /** the same at the start of the next frame */
    post(name: string, ...values: any[]): void;
    count(name?: string): number;
    clear(name?: string): void;
};

/** named numbers with modifiers on an entity (stats.h) */
declare const Stats: {
    define(entity: Entity, name: string, base?: number | StatDefinition): number;
    get(entity: Entity, name: string, default_?: number): number | undefined;
    base(entity: Entity, name: string): number;
    has(entity: Entity, name: string): boolean;
    list(entity: Entity): string[];
    /** returns the new value */
    set_base(entity: Entity, name: string, value: number): number;
    /** adds to the base; returns the new value */
    change(entity: Entity, name: string, delta: number): number;
    add_modifier(entity: Entity, name: string, kind: "flat" | "percent" | "mult" | "set", value: number, options?: ModifierOptions): number;
    remove_modifier(entity: Entity, id: number): boolean;
    /** returns how many went */
    remove_source(entity: Entity, source: string): number;
    modifiers(entity: Entity, name?: string): StatModifier[];
    /** for save files */
    dump(entity: Entity): Record<string, any> | undefined;
    restore(entity: Entity, data: Record<string, any>): void;
};

interface StatDefinition {
    base?: number;
    min?: number;
    max?: number;
    /** another stat whose value is the most this one can be */
    max_stat?: string;
}

interface ModifierOptions {
    /** a name to remove it by: "ring" */
    source?: string;
    /** clock ticks */
    duration?: number;
}

interface StatModifier {
    id: number;
    stat: string;
    kind: string;
    value: number;
    source: string;
    /** the clock tick it ends at */
    expires?: number;
}

/** game time in ticks, and jobs that run at a tick */
declare const Clock: {
    now(): number;
    /** seconds */
    time(): number;
    ticks(seconds: number): number;
    mode(): "realtime" | "turn";
    /** turn: time moves only by Clock.advance */
    set_mode(mode: "realtime" | "turn"): void;
    /** runs every job due in that span, in order */
    advance(ticks: number): number;
    /** ticks a second */
    rate(): number;
    set_rate(rate: number): void;
    scale(): number;
    set_scale(scale: number): void;
    pause(on?: boolean): void;
    paused(): boolean;
    /** jobs waiting */
    pending(): number;
    /** a function may return a delay to run again; a string emits that event with (data, tick) */
    schedule(delay: number, job: string | ((tick: number) => any), data?: any): number;
    /** repeats; returning false stops it, a number changes the period */
    every(period: number, job: string | ((tick: number) => any), data?: any): number;
    cancel(id: number): boolean;
    /** for save files; jobs that run a function cannot be saved */
    state(): Record<string, any>;
    restore(state: Record<string, any>): void;
};

declare const Grid: {
    setup(options: GridOptions): void;
    config(): GridOptions;
    /** the cell's centre */
    to_world(x: number, y: number, floor?: number): Vector3;
    /** x, y, floor */
    to_cell(position: Vector3): [number, number, number];
    set(x: number, y: number, tile: string, options?: TileOptions): Entity | undefined;
    /** the tile's id */
    get(x: number, y: number, floor?: number): string | undefined;
    entity(x: number, y: number, floor?: number): Entity | undefined;
    definition(x: number, y: number, floor?: number): any;
    clear(x: number, y: number, floor?: number): boolean;
    clear_all(): void;
    cells(): GridCell[];
    /** x1, y1, x2, y2 */
    bounds(): [number | undefined, number | undefined, number | undefined, number | undefined];
    fill(x1: number, y1: number, x2: number, y2: number, tile: string, options?: TileOptions): void;
    /** just the outline */
    box(x1: number, y1: number, x2: number, y2: number, tile: string, options?: TileOptions): void;
    walkable(x: number, y: number, floor?: number): boolean;
    /** blocks sight */
    opaque(x: number, y: number, floor?: number): boolean;
    /** nothing: not walkable */
    cost(x: number, y: number, floor?: number): number | undefined;
    neighbors(x: number, y: number, diagonals?: boolean, only_walkable?: boolean, floor?: number): any[];
    line_of_sight(x0: number, y0: number, x1: number, y1: number, floor?: number): boolean;
    /** a map drawn in text, or a file of it */
    load_map(source: string, legend: Record<string, any>, options?: TileOptions): any;
    /** rooms and corridors, or pieces joined door to door; the same seed gives the same layout */
    generate(options: Record<string, any>): any;
    /** makes the tile entities of a layout */
    build(layout: any, tiles: Record<string, any>, options?: TileOptions): number;
    stamp(piece: string | Record<string, any>, x: number, y: number, rotation?: number, options?: TileOptions): any;
};

interface GridOptions {
    /** metres */
    cell?: number;
    floor_height?: number;
    origin?: Vector3;
    /** the kind of content tiles are */
    kind?: string;
}

interface TileOptions {
    floor?: number;
    /** quarter turns */
    rot?: number;
}

interface GridCell {
    x: number;
    y: number;
    floor: number;
    tile?: string;
    entity: Entity;
}

/** hand-made rooms and corridors in .piece files */
declare const Pieces: {
    load(path: string, id?: string): string | undefined;
    define(id: string, definition: Record<string, any>): [boolean, string | undefined];
    get(id: string): any;
    has(id: string): boolean;
    ids(tag?: string): string[];
    clear(): void;
    /** a piece as it is after quarter turns */
    turned(piece: any, rotation: number): any;
    generate(options: Record<string, any>): any;
};

declare const Inventory: {
    new(size: number, options?: InventoryOptions): InventoryObject;
    transfer(from: InventoryObject, from_slot: number, to: InventoryObject, to_slot: number, count?: number): boolean;
};

interface InventoryOptions {
    accept?: ((inventory: InventoryObject, slot: number, item: string) => boolean);
    name?: string;
}

/** slots count from 1 */
interface InventoryObject {
    size: number;
    money: number;
    name: string;
    get(slot: number): ItemStack | undefined;
    /** no item: empties it */
    set(slot: number, item?: string, count?: number): void;
    /** returns how many did not fit */
    add(item: string, count?: number): number;
    /** returns how many went */
    remove(item: string, count?: number): number;
    count(item: string): number;
    has(item: string, count?: number): boolean;
    /** empty slots */
    free(): number;
    room_for(item: string, count?: number): boolean;
    can_hold(slot: number, item: string): boolean;
    /** for save files */
    to_table(): Record<string, any>;
    load_table(data: Record<string, any>): void;
}

interface ItemStack {
    item: string;
    n: number;
}

declare const Dialogue: {
    define(id: string, tree: Record<string, any>): void;
    condition(name: string, test: ((context: any) => any)): void;
    action(name: string, run: ((context: any) => any)): void;
    start(dialogue: string | Record<string, any>, context?: Record<string, any>): DialogueRunner;
    set_flag(name: string, value: any): void;
    flag(name: string): any;
};

interface DialogueRunner {
    speaker?: string;
    text?: string;
    choices: DialogueChoice[];
    done: boolean;
    choose(index: number): any;
    /** on to the next line when there are no choices */
    advance(): any;
    enter(node: string): void;
    finish(): void;
}

interface DialogueChoice {
    text: string;
    index: number;
}

declare const Shop: {
    new(options: ShopOptions): ShopObject;
};

interface ShopOptions {
    /** { item, price, qty } each */
    stock?: Record<string, any>[];
    buy_rate?: number;
    sell_rate?: number;
}

interface ShopObject {
    /** what the player pays for one */
    price(item: string): number | undefined;
    /** what the shop pays for one; nothing: it does not buy it */
    sell_price(item: string): number | undefined;
    /** false and why */
    buy(inventory: InventoryObject, item: string, count?: number): [boolean, string | undefined];
    sell(inventory: InventoryObject, slot: number, count?: number): [boolean, string | undefined];
    entry(item: string): any;
    to_table(): Record<string, any>;
    load_table(data: Record<string, any>): void;
}

declare const Prefab: {
    /** places a prefab and returns its root */
    spawn(path: string, position?: Vector3, parent?: Entity): Entity;
};

declare const Level: {
    /** next frame: the scene replaces everything but the kept entities */
    load(path: string, options?: LevelOptions): void;
    /** adds a scene now and returns its roots */
    add(path: string): Entity[];
    /** next frame: a parked level goes on as it was left: the same entities, script variables, ground and timers */
    resume(key: string, options?: LevelOptions): void;
    /** the keys of the parked levels */
    parked(): string[];
    /** forgets a parked level; its scripts are stopped */
    discard(key: string): boolean;
    /** the path given to the last Level.load */
    current(): string;
};

interface LevelOptions {
    /** stays, with what is under it (the player, a HUD) */
    keep?: Entity[];
    /** keep the level being left under this name, to Level.resume it later */
    park?: string;
    /** makes the level in code instead of from a scene file */
    build?: ((name: string) => any);
}

declare const Mesh: {
    /** empty */
    New(): EditableMesh;
    /** parameters by position or by name: { Radius = 2 } */
    Shape(name: string, parameters?: Record<string, any>): EditableMesh;
    Shapes(): string[];
    /** a solid raised from an outline on the ground */
    FromOutline(points: Vector2[], height?: number): EditableMesh;
    /** a .emesh file; nothing and why if it cannot be read */
    Load(path: string): [EditableMesh | undefined, string | undefined];
};

interface EditableMesh {
    VertexCount(): number;
    FaceCount(): number;
    AddVertex(position: Vector3): number;
    Vertex(index: number): Vector3;
    SetVertex(index: number, position: Vector3): void;
    /** counter-clockwise seen from the front */
    AddFace(vertices: number[]): number | undefined;
    Face(face: number): number[];
    FaceNormal(face: number): Vector3;
    FaceCenter(face: number): Vector3;
    Bounds(): [Vector3, Vector3];
    Copy(): EditableMesh;
    /** faces: one, several, or nothing for all */
    SetColor(faces: number | number[] | undefined, color: Color): void;
    SetMaterial(faces: number | number[] | undefined, slot: number): void;
    SetSmooth(faces: number | number[] | undefined, group?: number): void;
    SetVertexColor(index: number, color: Color): void;
    VertexColor(index: number): Color;
    Unwrap(faces: number | number[] | undefined, mode?: "planar" | "box"): void;
    UV(face: number, corner: number): Vector2;
    SetUV(face: number, corner: number, uv: Vector2): void;
    Extrude(faces: number | number[] | undefined, distance?: number): boolean;
    Inset(faces: number | number[] | undefined, distance?: number): boolean;
    Subdivide(faces?: number | number[]): boolean;
    Flip(faces?: number | number[]): boolean;
    DeleteFaces(faces?: number | number[]): boolean;
    Detach(faces?: number | number[]): boolean;
    /** edges as pairs of vertices */
    Bevel(edges: number[][], distance?: number): boolean;
    Weld(distance?: number): number;
    Move(offset: Vector3): EditableMesh;
    Scale(scale: number | Vector3): EditableMesh;
    Rotate(axis: Vector3, degrees: number): EditableMesh;
    /** a new mesh; other is moved by offset first */
    Union(other: EditableMesh, offset?: Vector3): EditableMesh;
    Subtract(other: EditableMesh, offset?: Vector3): EditableMesh;
    Intersect(other: EditableMesh, offset?: Vector3): EditableMesh;
    /** adds its faces to this one */
    Append(other: EditableMesh, offset?: Vector3): EditableMesh;
    /** one dab; returns the vertices it changed */
    Brush(brush: MeshBrush): number;
    /** the first face hit, the distance and the point */
    Raycast(ray: Ray): [number | undefined, number | undefined, Vector3 | undefined];
    /** a .emesh inside the project */
    Save(path: string): boolean;
    /** the entity draws the mesh as it is now */
    Show(entity: Entity): void;
}

interface MeshBrush {
    mode?: "raise" | "lower" | "smooth" | "flatten" | "pinch" | "paint";
    center: Vector3;
    normal?: Vector3;
    radius?: number;
    strength?: number;
    hardness?: number;
    color?: Color;
}

interface NetworkSpawnOptions {
    /** the player it belongs to; the host when left out */
    owner?: number;
    rotation?: Quaternion;
    /** a shared entity */
    parent?: Entity;
    /** named values it starts with, as Set gives */
    values?: Record<string, any>;
}

interface NetworkPlayer {
    /** 0 is the host */
    id: number;
    name: string;
    /** milliseconds; 0 where it is not known */
    ping: number;
}

interface NetworkFound {
    address: string;
    port: number;
    title: string;
    players: number;
    max_players: number;
    /** it asks for one */
    password: boolean;
}

/** What an entity's script may extend. The engine calls the functions it has. */
declare class EntityScript {
    /** The entity the script is on */
    entity: Entity;
    world: World;
}
interface EntityScript {
    /** the host set or changed a named value of this entity */
    on_network_changed?(name: string, value: any, old: any): void;
    /** once, before the first update */
    start?(): void;
    /** every frame; dt is in seconds */
    update?(dt: number): void;
    /** the entity went, or its script was removed or turned off */
    stop?(): void;
    /** the file was edited while the game runs */
    reload?(): void;
    /** its body starts touching something; nothing: the terrain */
    on_collision?(other: Entity | undefined): void;
    /** on the trigger's script and on the script of what entered it */
    on_trigger_enter?(other: Entity): void;
    on_trigger_exit?(other: Entity): void;
    /** its SpriteAnimator's clip reached an event */
    on_animation_event?(name: string): void;
    /** a clip that does not loop finished */
    on_animation_end?(clip: string): void;
    /** its Timeline passed an event key */
    on_timeline_event?(name: string): void;
    /** its Timeline reached its end (one that loops never does) */
    on_timeline_end?(): void;
    /** its level is about to be parked (Level.load's park option); nothing is called until it is resumed */
    on_parked?(): void;
    /** it comes from a saved game (Save.game) with its variables; called instead of start. Add its functions to Events and the Clock again */
    on_loaded?(): void;
    /** its level is back: every variable and entity is as it was */
    on_resumed?(): void;
    /** its NavAgent arrived */
    on_nav_arrived?(): void;
    /** its NavAgent found no way */
    on_nav_failed?(): void;
    /** UI: a button was pressed */
    on_pressed?(): void;
    on_toggled?(on: boolean): void;
    on_text_changed?(text: string): void;
    on_text_submitted?(text: string): void;
    on_value_changed?(value: number): void;
    on_mouse_entered?(): void;
    on_mouse_exited?(): void;
    /** a ListBox, Dropdown or Tabs; from 0. A DataTable: the row; a NodeView: the node's id */
    on_selected?(index: number): void;
    /** a DataTable's title was clicked: sort your data, then give the rows again */
    on_sort?(column: number): void;
    /** a DataTable shows rows you have not given (UI.view for the count): UI.set_cells them */
    on_view?(first: number): void;
    /** a Minimap was clicked (0 left, 1 right): world:get(self, "Minimap").click_x and click_z are the place */
    on_map_clicked?(button: number): void;
    on_tween_finished?(value: number): void;
    on_focus_entered?(): void;
    on_focus_exited?(): void;
}

declare const Physics: {
    /** the first thing hit; max_distance is 1000 when left out */
    raycast(origin: Vector3, direction: Vector3, max_distance?: number, options?: QueryOptions): RayHit | undefined;
    /** the ray through a point of the game view (the mouse when left out): origin, direction; nil outside the view */
    screen_ray(x?: number, y?: number): [Vector3 | undefined, Vector3 | undefined];
    /** what is under that point (the mouse): the first collider or the ground; options also take max_distance and models = true (models without colliders count) */
    pick(x?: number, y?: number, options?: QueryOptions): RayHit | undefined;
    /** a sphere or capsule moved by motion: the first thing it hits */
    sweep(shape: Shape, motion: Vector3, options?: QueryOptions): RayHit | undefined;
    /** what the shape touches; with options.terrain, also whether it touches the ground */
    overlap(shape: Shape, options?: QueryOptions): [Entity[], boolean | undefined];
    /** what is in a trigger collider now */
    inside(trigger: Entity): Entity[];
    /** adds impulse / mass to the RigidBody's velocity and wakes it */
    impulse(entity: Entity, impulse: Vector3): void;
    /** after setting a sleeping body's velocity yourself */
    wake(entity: Entity): void;
    gravity(): Vector3;
    set_gravity(gravity: Vector3): void;
};

interface QueryOptions {
    /** the layers to look at */
    mask?: number;
    ignore?: Entity;
    /** also hit trigger colliders */
    triggers?: boolean;
    /** false leaves the ground out */
    terrain?: boolean;
    /** pick only: how far to look (1000) */
    max_distance?: number;
    /** pick only: models without colliders can be picked too */
    models?: boolean;
}

/** in world space */
interface Shape {
    type: "sphere" | "capsule" | "box";
    /** sphere and box */
    center?: Vector3;
    /** sphere and capsule */
    radius?: number;
    /** capsule: its ends */
    a?: Vector3;
    b?: Vector3;
    /** box: half its size */
    half?: Vector3;
    /** box */
    rotation?: Quaternion;
}

interface RayHit {
    /** nothing when the terrain was hit */
    entity?: Entity;
    point: Vector3;
    normal: Vector3;
    distance: number;
    /** sweep: 0 to 1 along the motion */
    fraction: number;
    terrain: boolean;
}

declare const Save: {
    /** false and why; slots are letters, digits, _ and - */
    write(slot: string, data: Record<string, any>): [boolean, string | undefined];
    read(slot: string): Record<string, any> | undefined;
    exists(slot: string): boolean;
    delete(slot: string): boolean;
    /** the slots, sorted */
    list(): string[];
    /** where they live */
    folder(): string;
    /** everything: level, content entities, Random, Clock and registered sections. While a level is parked: every level whole, with its scripts' variables */
    game(slot: string, meta?: Record<string, any>, options?: SaveOptions): [boolean, string | undefined];
    /** takes effect next frame, then "game.loaded" */
    load_game(slot: string, options?: LevelOptions): boolean;
    info(slot: string): SaveInfo | undefined;
    /** your own part of a saved game */
    register(name: string, section: SaveSection): void;
};

interface SaveOptions {
    /** the running level whole too (all entities, timers, variables of scripts), when no level is parked */
    whole?: boolean;
}

interface SaveInfo {
    meta?: Record<string, any>;
    saved_at?: number;
    level?: string;
}

interface SaveSection {
    save: (() => Record<string, any>);
    load: ((data: Record<string, any>) => any);
}

declare const Selection: {
    /** the selected units (a copy) */
    get(): Entity[];
    count(): number;
    contains(unit: Entity): boolean;
    set(units: Entity | Entity[]): void;
    clear(): void;
    add(units: Entity | Entity[]): void;
    remove(units: Entity | Entity[]): void;
    toggle(unit: Entity): void;
    /** what a double click compares: Selectable.type, else the content id, else the model */
    type_of(unit: Entity): string;
    /** the Selectable under a pixel of the view; the mouse by default */
    unit_at(x?: number, y?: number): Entity | undefined;
    /** this team's units in a box of pixels */
    units_in_rect(x0: number, y0: number, x1: number, y1: number): Entity[];
    /** a click; nothing under it clears */
    select_at(x?: number, y?: number, additive?: boolean): Entity | undefined;
    select_rect(x0: number, y0: number, x1: number, y1: number, additive?: boolean): Entity[];
    /** on screen unless on_screen is false */
    select_same_type(unit: Entity, on_screen?: boolean, additive?: boolean): Entity[];
    /** control group n becomes the selection (Ctrl + number key) */
    assign_group(n: number): void;
    add_to_group(n: number): void;
    group(n: number): Entity[];
    recall_group(n: number, focus_camera?: boolean): boolean;
    /** x, z of the middle of the selection */
    center(units?: Entity[]): [number | undefined, number | undefined];
    /** team, click_pixels, drag_pixels, double_click, rings, ring_color, groups */
    configure(options: Record<string, any>): void;
    /** clicks, box dragging, double clicks, number keys and the rings under the selected */
    enable(options?: Record<string, any>): void;
    disable(): void;
};

declare const Orders: {
    /** arrive, retarget, attack_interval, spacing */
    configure(options: Record<string, any>): void;
    /** n offsets { x, z } in a block, the middle one first */
    formation(n: number, spacing?: number): Record<string, any>[];
    /** order = { kind = "move" | "attack" | "patrol" | "hold" | "stop", ... }; queued adds it to the end */
    give(units: Entity | Entity[], order: Record<string, any>, queued?: boolean): void;
    /** many units spread around the point (options.spread = false: not) */
    move(units: Entity | Entity[], point: Vector3, queued?: boolean, options?: Record<string, any>): void;
    /** options.range, options.interval; the event orders.attack fires in range */
    attack(units: Entity | Entity[], target: Entity, queued?: boolean, options?: Record<string, any>): void;
    patrol(units: Entity | Entity[], points: Vector3[], queued?: boolean): void;
    hold(units: Entity | Entity[], queued?: boolean): void;
    /** forgets every order */
    stop(units: Entity | Entity[]): void;
    current(unit: Entity): Record<string, any> | undefined;
    queued(unit: Entity): Record<string, any>[];
    /** the current order and the queued ones */
    count(unit: Entity): number;
    /** the points its orders go to, as { x, y, z } */
    waypoints(unit: Entity): Record<string, any>[];
    /** right click orders the selection (shift queues); options.team, options.can_attack */
    enable(options?: Record<string, any>): void;
    disable(): void;
    /** a mark on the ground where the selected are going */
    show_markers(on?: boolean): void;
};

declare const Placement: {
    /** cell (metres), origin, max_slope (degrees), max_height_diff, team, good, bad (colours) */
    setup(options: Record<string, any>): Record<string, any>;
    /** the grid cell under a world point */
    snap(point: Vector3): [number, number];
    /** the corner cell that centres the footprint on the point */
    cell_for(def: Record<string, any>, point: Vector3, rotation?: number): [number, number];
    center(def: Record<string, any>, x: number, y: number, rotation?: number): Vector3;
    cells(def: Record<string, any>, x: number, y: number, rotation?: number): Record<string, any>[];
    occupant(x: number, y: number): Entity | undefined;
    /** for buildings the scene already has */
    occupy(building: Entity, x: number, y: number, w?: number, h?: number): void;
    release(building: Entity): void;
    clear(): void;
    /** false and "outside", "blocked", "steep", "uneven", "unexplored" or the check's reason */
    can_place(def: Record<string, any>, x: number, y: number, rotation?: number): [boolean, string | undefined];
    /** no preview and no checking */
    place(def: Record<string, any>, x: number, y: number, rotation?: number): Entity | undefined;
    /** a preview follows the mouse; click places, R turns, right click or Escape cancels */
    start(def: Record<string, any>): void;
    cancel(): void;
    active(): Record<string, any> | undefined;
    rotate(quarter_turns?: number): void;
    rotation(): number;
    /** moves the preview to a cell without the mouse */
    preview(x: number, y: number): [boolean, string | undefined];
    /** places the preview where it is, if it fits */
    confirm(): Entity | undefined;
};

declare const UI: {
    /** an element by name, or a path from a root: "HUD/Score" */
    find(path: string): Entity | undefined;
    text(element: Entity): string;
    set_text(element: Entity, text: string): void;
    show(element: Entity, on?: boolean): void;
    hide(element: Entity): void;
    visible(element: Entity): boolean;
    /** in canvas units */
    rect(element: Entity): UIRect;
    /** gives a TextBox the keyboard; nothing: takes it back */
    focus(element?: Entity): void;
    focused(): Entity | undefined;
    /** the UI took the mouse */
    wants_mouse(): boolean;
    /** something is being typed in */
    wants_keyboard(): boolean;
    /** the Button was pressed this frame */
    pressed(element: Entity | undefined): boolean;
    /** "Canvas", "Label", "Button", "TextBox", "Image", "Panel", "CheckBox", "Slider", "ProgressBar", "Column", "Row", "Grid" ... */
    create(kind: string, name?: string, parent?: Entity): Entity;
    /** "pressed", "toggled", "text_changed", "value_changed" ... */
    connect(element: Entity, event: string, handler: ((element: Entity, value: any) => any)): void;
    /** the mouse in the element's own space */
    mouse(element: Entity): [number | undefined, number | undefined];
    /** the element under the mouse */
    pick(): Entity | undefined;
    /** even over the UI */
    mouse_down(button?: number): boolean;
    /** wheel turns this frame, when over the UI */
    wheel(): number;
    /** tween(e, "Control.modulate.a", 0, 0.3) */
    tween(element: Entity, property: string, to: number, seconds?: number, ease?: string, delay?: number): Entity | undefined;
    stop_tweens(element: Entity): void;
    translate(key: string): string;
    set_language(name: string): boolean;
    language(): string;
    languages(): string[];
    load_strings(path: string): boolean;
    /** the element keys and gamepads are on; sets it when given */
    navigation_focus(element?: Entity): Entity | undefined;
    open(dropdown: Entity, on?: boolean): void;
    /** a ListBox's, Dropdown's or Tabs' picked line, from 0; -1: none */
    selected(element: Entity): number;
    select(element: Entity, index: number): void;
    items(element: Entity): string[];
    set_items(element: Entity, items: string[]): void;
    /** the mouse in the game's pixels (what Physics.pick uses); nil when it is outside the view */
    mouse_position(): [number | undefined, number | undefined];
    /** entities (with a Model, or that component) whose position is in a screen rectangle: a box dragged over units */
    entities_in_rect(x: number, y: number, w: number, h: number, component?: string): Entity[];
    /** a DataTable: how many rows the game has */
    set_row_count(table: Entity, rows: number): void;
    /** the rows from 'first' (0-based, up to 512), each a list of values */
    set_cells(table: Entity, first: number, rows: any[][]): void;
    /** the first row showing and how many */
    view(table: Entity): [number, number];
    /** the column its title click picked (-1 none) and whether it is descending */
    sort(table: Entity): [number, boolean];
    /** a NodeView: {id, x, y, w, h, text, color={r,g,b}} and {from, to, color} */
    set_nodes(view: Entity, nodes: any[], links?: any[]): void;
    /** pans and zooms to show every node */
    frame_nodes(view: Entity): void;
    /** a LineChart's series 1 to 8; up to a million values */
    set_series(chart: Entity, index: number, values: number[], name?: string, color?: number[]): void;
};

interface UIRect {
    x: number;
    y: number;
    w: number;
    h: number;
}

declare const Widgets: {
    tooltip(canvas: Entity): Tooltip;
    window(parent: Entity, title: string, x: number, y: number, w: number, h: number): WidgetWindow;
    /** shows an Inventory's slots; stacks can be dragged */
    item_grid(parent: Entity, inventory: InventoryObject, options?: Record<string, any>): any;
    scroll_list(parent: Entity, x: number, y: number, w: number, h: number, row_height?: number): ScrollList;
    dialogue_box(parent: Entity, options?: Record<string, any>): DialogueBox;
    shop_screen(parent: Entity, shop: ShopObject, inventory: InventoryObject, tooltip?: Tooltip): any;
};

interface Tooltip {
    /** follows the mouse unless given a rect */
    show(text: string, rect?: UIRect): void;
    hide(): void;
}

interface WidgetWindow {
    root: Entity;
    /** put your own elements under it */
    body: Entity;
    close: Entity;
    title: Entity;
}

interface ScrollList {
    add(text: string, on_press?: (() => any)): Entity;
    clear(): void;
    scroll_to(row: number): void;
}

interface DialogueBox {
    show(runner: DialogueRunner): void;
}

/** the game's world (also self.world in entity scripts) */
declare const world: World;
/** also copies: vector2(v) */
declare function vector2(x?: number | Vector2, y?: number): Vector2;
/** also copies: vector3(transform.position) */
declare function vector3(x?: number | Vector3, y?: number, z?: number): Vector3;
/** also copies */
declare function vector4(x?: number | Vector4, y?: number, z?: number, w?: number): Vector4;
/** also copies; no arguments: no rotation */
declare function quaternion(x?: number | Quaternion, y?: number, z?: number, w?: number): Quaternion;
/** each 0 to 255; a is 255 when left out; also copies */
declare function color(r?: number | Color, g?: number, b?: number, a?: number): Color;
/** writes to the log, with tabs between the values */
declare function print(...values: any[]): void;

interface World {
    /** a bare entity */
    create(): Entity;
    /** a scene entity, with Name, Transform and Hierarchy */
    spawn(name?: string, parent?: Entity): Entity;
    /** a scene entity goes with everything under it */
    destroy(entity: Entity | undefined): void;
    alive(entity: Entity | undefined): boolean;
    /** adds the component (or keeps the one it has), sets the given fields, returns its view */
    add<K extends ComponentName>(entity: Entity, type: K, fields?: PartsOf<ComponentOf<K>>): ComponentOf<K>;
    /** a live view of the component, or nothing if the entity has none */
    get<K extends ComponentName>(entity: Entity | undefined, type: K): ComponentOf<K> | undefined;
    has(entity: Entity | undefined, type: string): boolean;
    remove(entity: Entity | undefined, type: string): void;
    /** how many entities have it */
    count(type: string): number;
    /** loops over the entities that have every type named, giving the entity and its views */
    each<K extends ComponentName[]>(...types: K): IterableIterator<[Entity, ...{ [I in keyof K]: ComponentOf<K[I]> }]>;
    name(entity: Entity | undefined): string;
    set_name(entity: Entity, name: string): void;
    parent(entity: Entity | undefined): Entity | undefined;
    /** no entity: the roots */
    children(entity?: Entity): Entity[];
    set_parent(entity: Entity, parent?: Entity, keep_world_position?: boolean): boolean;
    /** in the world */
    position(entity: Entity): Vector3;
    /** moves it there, wherever its parent is */
    set_position(entity: Entity, position: Vector3): void;
}

type NavigationState = "NAV_IDLE" | "NAV_MOVING" | "NAV_ARRIVED" | "NAV_FAILED";
/** button codes for Input */
declare const Mouse: { readonly "LEFT": number; readonly "RIGHT": number; readonly "MIDDLE": number; };
/** key codes for Input */
declare const Key: { readonly "SPACE": number; readonly "ESCAPE": number; readonly "ENTER": number; readonly "TAB": number; readonly "BACKSPACE": number; readonly "LEFT_SHIFT": number; readonly "RIGHT_SHIFT": number; readonly "LEFT_CONTROL": number; readonly "RIGHT_CONTROL": number; readonly "LEFT_ALT": number; readonly "RIGHT_ALT": number; readonly "UP": number; readonly "DOWN": number; readonly "LEFT": number; readonly "RIGHT": number; readonly "F1": number; readonly "F2": number; readonly "F3": number; readonly "F4": number; readonly "F5": number; readonly "F6": number; readonly "F7": number; readonly "F8": number; readonly "F9": number; readonly "F10": number; readonly "F11": number; readonly "F12": number; readonly "A": number; readonly "B": number; readonly "C": number; readonly "D": number; readonly "E": number; readonly "F": number; readonly "G": number; readonly "H": number; readonly "I": number; readonly "J": number; readonly "K": number; readonly "L": number; readonly "M": number; readonly "N": number; readonly "O": number; readonly "P": number; readonly "Q": number; readonly "R": number; readonly "S": number; readonly "T": number; readonly "U": number; readonly "V": number; readonly "W": number; readonly "X": number; readonly "Y": number; readonly "Z": number; readonly "0": number; readonly "1": number; readonly "2": number; readonly "3": number; readonly "4": number; readonly "5": number; readonly "6": number; readonly "7": number; readonly "8": number; readonly "9": number; };
/** codes for Input.AddAction and Input.Rebind; keys are Key.W as they are */
declare const Bind: { readonly "MOUSE_LEFT": number; readonly "MOUSE_RIGHT": number; readonly "MOUSE_MIDDLE": number; readonly "PAD_UP": number; readonly "PAD_RIGHT": number; readonly "PAD_DOWN": number; readonly "PAD_LEFT": number; readonly "PAD_Y": number; readonly "PAD_B": number; readonly "PAD_A": number; readonly "PAD_X": number; readonly "PAD_LB": number; readonly "PAD_LT": number; readonly "PAD_RB": number; readonly "PAD_RT": number; readonly "PAD_BACK": number; readonly "PAD_GUIDE": number; readonly "PAD_START": number; readonly "PAD_LSTICK": number; readonly "PAD_RSTICK": number; readonly "LEFT_STICK_LEFT": number; readonly "LEFT_STICK_RIGHT": number; readonly "LEFT_STICK_UP": number; readonly "LEFT_STICK_DOWN": number; readonly "RIGHT_STICK_LEFT": number; readonly "RIGHT_STICK_RIGHT": number; readonly "RIGHT_STICK_UP": number; readonly "RIGHT_STICK_DOWN": number; };
declare const console: { log(...values: any[]): void; info(...values: any[]): void; debug(...values: any[]): void; warn(...values: any[]): void; error(...values: any[]): void };
