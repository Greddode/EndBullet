// Everything the engine offers to scripts. Generated from the engine's script API: do not edit.
use crate::ffi::RawValue;
use std::collections::BTreeMap;

pub struct Accessibility;
impl Accessibility {
    /// UI text size, 0.75 .. 1.75 times what the game designed
    #[track_caller]
    pub fn TextScale() -> f64 {
        static ENGINE: EngineFunction = EngineFunction::new("Accessibility", "TextScale", false);
        ENGINE.call::<One<_>>(&[]).0
    }
    #[track_caller]
    pub fn SetTextScale(scale: impl Number) {
        static ENGINE: EngineFunction = EngineFunction::new("Accessibility", "SetTextScale", false);
        ENGINE.call::<One<()>>(&[&scale]).0
    }
    /// Every UI in black, white and yellow, whatever its theme and colours (pictures are left alone)
    #[track_caller]
    pub fn HighContrast() -> bool {
        static ENGINE: EngineFunction = EngineFunction::new("Accessibility", "HighContrast", false);
        ENGINE.call::<One<_>>(&[]).0
    }
    #[track_caller]
    pub fn SetHighContrast(on: bool) {
        static ENGINE: EngineFunction = EngineFunction::new("Accessibility", "SetHighContrast", false);
        ENGINE.call::<One<()>>(&[&on]).0
    }
    /// Tweens go straight to where they end (looping ones rest where they started). A game should also leave out screen shake and flashes of its own when this is on.
    #[track_caller]
    pub fn ReduceMotion() -> bool {
        static ENGINE: EngineFunction = EngineFunction::new("Accessibility", "ReduceMotion", false);
        ENGINE.call::<One<_>>(&[]).0
    }
    #[track_caller]
    pub fn SetReduceMotion(on: bool) {
        static ENGINE: EngineFunction = EngineFunction::new("Accessibility", "SetReduceMotion", false);
        ENGINE.call::<One<()>>(&[&on]).0
    }
    /// Every option here, and the look settings, back to normal (bindings: Input_ResetBindings)
    #[track_caller]
    pub fn Reset() {
        static ENGINE: EngineFunction = EngineFunction::new("Accessibility", "Reset", false);
        ENGINE.call::<One<()>>(&[]).0
    }
}

pub struct AnimationGraph;
impl AnimationGraph {
    #[track_caller]
    pub fn SetFloat(entity: Entity, name: impl Str, value: impl Number) -> bool {
        static ENGINE: EngineFunction = EngineFunction::new("AnimationGraph", "SetFloat", false);
        ENGINE.call::<One<_>>(&[&entity, &name, &value]).0
    }
    #[track_caller]
    pub fn SetBool(entity: Entity, name: impl Str, value: bool) -> bool {
        static ENGINE: EngineFunction = EngineFunction::new("AnimationGraph", "SetBool", false);
        ENGINE.call::<One<_>>(&[&entity, &name, &value]).0
    }
    #[track_caller]
    pub fn Trigger(entity: Entity, name: impl Str) -> bool {
        static ENGINE: EngineFunction = EngineFunction::new("AnimationGraph", "Trigger", false);
        ENGINE.call::<One<_>>(&[&entity, &name]).0
    }
    #[track_caller]
    pub fn GetFloat(entity: Entity, name: impl Str) -> f64 {
        static ENGINE: EngineFunction = EngineFunction::new("AnimationGraph", "GetFloat", false);
        ENGINE.call::<One<_>>(&[&entity, &name]).0
    }
    /// the state's name ("" if none yet)
    #[track_caller]
    pub fn State(entity: Entity) -> String {
        static ENGINE: EngineFunction = EngineFunction::new("AnimationGraph", "State", false);
        ENGINE.call::<One<_>>(&[&entity]).0
    }
}

pub struct Audio;
impl Audio {
    /// 0..1; 1 for an unknown name
    #[track_caller]
    pub fn BusVolume(bus: impl Str) -> f64 {
        static ENGINE: EngineFunction = EngineFunction::new("Audio", "BusVolume", false);
        ENGINE.call::<One<_>>(&[&bus]).0
    }
    /// "master", "music", "sfx", "voice", "ambient", "ui"
    #[track_caller]
    pub fn SetBusVolume(bus: impl Str, volume: impl Number) {
        static ENGINE: EngineFunction = EngineFunction::new("Audio", "SetBusVolume", false);
        ENGINE.call::<One<()>>(&[&bus, &volume]).0
    }
    #[track_caller]
    pub fn SetBusMuted(bus: impl Str, muted: bool) {
        static ENGINE: EngineFunction = EngineFunction::new("Audio", "SetBusMuted", false);
        ENGINE.call::<One<()>>(&[&bus, &muted]).0
    }
    #[track_caller]
    pub fn BusMuted(bus: impl Str) -> bool {
        static ENGINE: EngineFunction = EngineFunction::new("Audio", "BusMuted", false);
        ENGINE.call::<One<_>>(&[&bus]).0
    }
    /// false: no file, or none set; the buses are left as they were
    #[track_caller]
    pub fn LoadSettings() -> bool {
        static ENGINE: EngineFunction = EngineFunction::new("Audio", "LoadSettings", false);
        ENGINE.call::<One<_>>(&[]).0
    }
    /// now, instead of waiting; false: none set, or it could not be written
    #[track_caller]
    pub fn SaveSettings() -> bool {
        static ENGINE: EngineFunction = EngineFunction::new("Audio", "SaveSettings", false);
        ENGINE.call::<One<_>>(&[]).0
    }
    /// every bus back to full volume, unmuted (and saved, with a file)
    #[track_caller]
    pub fn ResetBuses() {
        static ENGINE: EngineFunction = EngineFunction::new("Audio", "ResetBuses", false);
        ENGINE.call::<One<()>>(&[]).0
    }
    /// not positioned (UI, a stinger)
    #[track_caller]
    pub fn Play(sound: impl Str, bus: impl Str, volume: impl Number) -> i64 {
        static ENGINE: EngineFunction = EngineFunction::new("Audio", "Play", false);
        ENGINE.call::<One<_>>(&[&sound, &bus, &volume]).0
    }
    /// positioned; 0 distances: 2 and 40 m
    #[track_caller]
    pub fn PlayAt(sound: impl Str, position: Vector3, bus: impl Str, volume: impl Number, min_distance: impl Number, max_distance: impl Number) -> i64 {
        static ENGINE: EngineFunction = EngineFunction::new("Audio", "PlayAt", false);
        ENGINE.call::<One<_>>(&[&sound, &position, &bus, &volume, &min_distance, &max_distance]).0
    }
    /// positioned, until stopped
    #[track_caller]
    pub fn PlayLoop(sound: impl Str, position: Vector3, bus: impl Str, volume: impl Number, min_distance: impl Number, max_distance: impl Number) -> i64 {
        static ENGINE: EngineFunction = EngineFunction::new("Audio", "PlayLoop", false);
        ENGINE.call::<One<_>>(&[&sound, &position, &bus, &volume, &min_distance, &max_distance]).0
    }
    #[track_caller]
    pub fn Stop(handle: impl Integer) {
        static ENGINE: EngineFunction = EngineFunction::new("Audio", "Stop", false);
        ENGINE.call::<One<()>>(&[&handle]).0
    }
    #[track_caller]
    pub fn IsPlaying(handle: impl Integer) -> bool {
        static ENGINE: EngineFunction = EngineFunction::new("Audio", "IsPlaying", false);
        ENGINE.call::<One<_>>(&[&handle]).0
    }
    #[track_caller]
    pub fn SetPosition(handle: impl Integer, position: Vector3) {
        static ENGINE: EngineFunction = EngineFunction::new("Audio", "SetPosition", false);
        ENGINE.call::<One<()>>(&[&handle, &position]).0
    }
    #[track_caller]
    pub fn SetVolume(handle: impl Integer, volume: impl Number) {
        static ENGINE: EngineFunction = EngineFunction::new("Audio", "SetVolume", false);
        ENGINE.call::<One<()>>(&[&handle, &volume]).0
    }
    /// sounds playing now
    #[track_caller]
    pub fn VoiceCount() -> i64 {
        static ENGINE: EngineFunction = EngineFunction::new("Audio", "VoiceCount", false);
        ENGINE.call::<One<_>>(&[]).0
    }
    /// Music: one track on the music bus; a new track fades in while the old one fades out.
    #[track_caller]
    pub fn PlayMusic(sound: impl Str, fade_seconds: impl Number) {
        static ENGINE: EngineFunction = EngineFunction::new("Audio", "PlayMusic", false);
        ENGINE.call::<One<()>>(&[&sound, &fade_seconds]).0
    }
    #[track_caller]
    pub fn StopMusic(fade_seconds: impl Number) {
        static ENGINE: EngineFunction = EngineFunction::new("Audio", "StopMusic", false);
        ENGINE.call::<One<()>>(&[&fade_seconds]).0
    }
    #[track_caller]
    pub fn MusicPlaying() -> bool {
        static ENGINE: EngineFunction = EngineFunction::new("Audio", "MusicPlaying", false);
        ENGINE.call::<One<_>>(&[]).0
    }
    /// A source component by hand
    #[track_caller]
    pub fn PlaySource(entity: Entity) {
        static ENGINE: EngineFunction = EngineFunction::new("Audio", "PlaySource", false);
        ENGINE.call::<One<()>>(&[&entity]).0
    }
    #[track_caller]
    pub fn StopSource(entity: Entity) {
        static ENGINE: EngineFunction = EngineFunction::new("Audio", "StopSource", false);
        ENGINE.call::<One<()>>(&[&entity]).0
    }
}

pub struct Decal;
impl Decal {
    /// A new entity with a Decal lying on a surface: at a point, on a surface facing 'normal' (a raycast gives both), 'size' metres across, turned 'turn' degrees, gone after 'seconds' (0: stays).
    #[track_caller]
    pub fn Place(material: impl Str, at: Vector3, normal: Vector3, size: impl Number, turn: impl Number, seconds: impl Number) -> Option<Entity> {
        static ENGINE: EngineFunction = EngineFunction::new("Decal", "Place", false);
        ENGINE.call::<One<_>>(&[&material, &at, &normal, &size, &turn, &seconds]).0
    }
}

pub struct Input;
impl Input {
    /// up to 2 keys per action
    #[track_caller]
    pub fn Bind(action: impl Integer, key: impl Integer) {
        static ENGINE: EngineFunction = EngineFunction::new("Input", "Bind", false);
        ENGINE.call::<One<()>>(&[&action, &key]).0
    }
    /// held this frame
    #[track_caller]
    pub fn Down(action: impl Integer) -> bool {
        static ENGINE: EngineFunction = EngineFunction::new("Input", "Down", false);
        ENGINE.call::<One<_>>(&[&action]).0
    }
    /// went down this frame
    #[track_caller]
    pub fn Pressed(action: impl Integer) -> bool {
        static ENGINE: EngineFunction = EngineFunction::new("Input", "Pressed", false);
        ENGINE.call::<One<_>>(&[&action]).0
    }
    /// with the player's look settings
    #[track_caller]
    pub fn MouseDelta() -> (f64, f64) {
        static ENGINE: EngineFunction = EngineFunction::new("Input", "MouseDelta", false);
        ENGINE.call(&[])
    }
    /// Lock and hide the mouse cursor (the camera then follows mouse movement); false gives it back. The editor and a game's exit always release it.
    #[track_caller]
    pub fn SetMouseLocked(locked: bool) {
        static ENGINE: EngineFunction = EngineFunction::new("Input", "SetMouseLocked", false);
        ENGINE.call::<One<()>>(&[&locked]).0
    }
    #[track_caller]
    pub fn MouseLocked() -> bool {
        static ENGINE: EngineFunction = EngineFunction::new("Input", "MouseLocked", false);
        ENGINE.call::<One<_>>(&[]).0
    }
    /// Keys and mouse buttons directly (raylib codes; in Lua, Key.W, Mouse.LEFT ...)
    #[track_caller]
    pub fn KeyDown(key: impl Integer) -> bool {
        static ENGINE: EngineFunction = EngineFunction::new("Input", "KeyDown", false);
        ENGINE.call::<One<_>>(&[&key]).0
    }
    #[track_caller]
    pub fn KeyPressed(key: impl Integer) -> bool {
        static ENGINE: EngineFunction = EngineFunction::new("Input", "KeyPressed", false);
        ENGINE.call::<One<_>>(&[&key]).0
    }
    #[track_caller]
    pub fn KeyReleased(key: impl Integer) -> bool {
        static ENGINE: EngineFunction = EngineFunction::new("Input", "KeyReleased", false);
        ENGINE.call::<One<_>>(&[&key]).0
    }
    #[track_caller]
    pub fn MouseDown(button: impl Integer) -> bool {
        static ENGINE: EngineFunction = EngineFunction::new("Input", "MouseDown", false);
        ENGINE.call::<One<_>>(&[&button]).0
    }
    #[track_caller]
    pub fn MousePressed(button: impl Integer) -> bool {
        static ENGINE: EngineFunction = EngineFunction::new("Input", "MousePressed", false);
        ENGINE.call::<One<_>>(&[&button]).0
    }
    /// Declares an action and its default bindings (again is harmless). A binding the player already changed is kept.
    #[track_caller]
    pub fn AddAction(action: impl Str, key: impl Integer, other_key: impl Integer, pad: impl Integer) {
        static ENGINE: EngineFunction = EngineFunction::new("Input", "AddAction", false);
        ENGINE.call::<One<()>>(&[&action, &key, &other_key, &pad]).0
    }
    #[track_caller]
    pub fn ActionDown(action: impl Str) -> bool {
        static ENGINE: EngineFunction = EngineFunction::new("Input", "ActionDown", false);
        ENGINE.call::<One<_>>(&[&action]).0
    }
    #[track_caller]
    pub fn ActionPressed(action: impl Str) -> bool {
        static ENGINE: EngineFunction = EngineFunction::new("Input", "ActionPressed", false);
        ENGINE.call::<One<_>>(&[&action]).0
    }
    /// 0..1: how far a stick is pushed, 1 for a held key
    #[track_caller]
    pub fn ActionValue(action: impl Str) -> f64 {
        static ENGINE: EngineFunction = EngineFunction::new("Input", "ActionValue", false);
        ENGINE.call::<One<_>>(&[&action]).0
    }
    #[track_caller]
    pub fn ActionCount() -> i64 {
        static ENGINE: EngineFunction = EngineFunction::new("Input", "ActionCount", false);
        ENGINE.call::<One<_>>(&[]).0
    }
    /// 0 .. count-1, in the order they were added
    #[track_caller]
    pub fn ActionName(index: impl Integer) -> String {
        static ENGINE: EngineFunction = EngineFunction::new("Input", "ActionName", false);
        ENGINE.call::<One<_>>(&[&index]).0
    }
    /// 0 .. INPUT_SLOTS-1
    #[track_caller]
    pub fn Binding(action: impl Str, slot: impl Integer) -> i64 {
        static ENGINE: EngineFunction = EngineFunction::new("Input", "Binding", false);
        ENGINE.call::<One<_>>(&[&action, &slot]).0
    }
    /// the player's choice; code 0 empties the slot
    #[track_caller]
    pub fn Rebind(action: impl Str, slot: impl Integer, code: impl Integer) {
        static ENGINE: EngineFunction = EngineFunction::new("Input", "Rebind", false);
        ENGINE.call::<One<()>>(&[&action, &slot, &code]).0
    }
    /// every action back to its defaults, held again
    #[track_caller]
    pub fn ResetBindings() {
        static ENGINE: EngineFunction = EngineFunction::new("Input", "ResetBindings", false);
        ENGINE.call::<One<()>>(&[]).0
    }
    /// "W", "Left mouse", "Pad A" ... "-" for 0
    #[track_caller]
    pub fn CodeName(code: impl Integer) -> String {
        static ENGINE: EngineFunction = EngineFunction::new("Input", "CodeName", false);
        ENGINE.call::<One<_>>(&[&code]).0
    }
    /// Another action already using code, or "" (for a warning on a rebinding screen)
    #[track_caller]
    pub fn Conflict(action: impl Str, code: impl Integer) -> String {
        static ENGINE: EngineFunction = EngineFunction::new("Input", "Conflict", false);
        ENGINE.call::<One<_>>(&[&action, &code]).0
    }
    /// For a "press a key" screen: the next key, button or stick push goes into the slot. Escape or pad Start cancels. While it waits (and on the frame it takes one) the game and UI get no input.
    #[track_caller]
    pub fn StartRebind(action: impl Str, slot: impl Integer) {
        static ENGINE: EngineFunction = EngineFunction::new("Input", "StartRebind", false);
        ENGINE.call::<One<()>>(&[&action, &slot]).0
    }
    #[track_caller]
    pub fn Rebinding() -> bool {
        static ENGINE: EngineFunction = EngineFunction::new("Input", "Rebinding", false);
        ENGINE.call::<One<_>>(&[]).0
    }
    #[track_caller]
    pub fn CancelRebind() {
        static ENGINE: EngineFunction = EngineFunction::new("Input", "CancelRebind", false);
        ENGINE.call::<One<()>>(&[]).0
    }
    /// Hold or toggle: a toggle action is down from one press to the next
    #[track_caller]
    pub fn SetToggle(action: impl Str, toggle: bool) {
        static ENGINE: EngineFunction = EngineFunction::new("Input", "SetToggle", false);
        ENGINE.call::<One<()>>(&[&action, &toggle]).0
    }
    #[track_caller]
    pub fn Toggle(action: impl Str) -> bool {
        static ENGINE: EngineFunction = EngineFunction::new("Input", "Toggle", false);
        ENGINE.call::<One<_>>(&[&action]).0
    }
    /// Looking around: a multiplier (0.1 .. 5) and inverted up/down, applied to Input_MouseDelta, the right stick and the FollowCamera
    #[track_caller]
    pub fn LookSensitivity() -> f64 {
        static ENGINE: EngineFunction = EngineFunction::new("Input", "LookSensitivity", false);
        ENGINE.call::<One<_>>(&[]).0
    }
    #[track_caller]
    pub fn SetLookSensitivity(multiplier: impl Number) {
        static ENGINE: EngineFunction = EngineFunction::new("Input", "SetLookSensitivity", false);
        ENGINE.call::<One<()>>(&[&multiplier]).0
    }
    #[track_caller]
    pub fn LookInvertY() -> bool {
        static ENGINE: EngineFunction = EngineFunction::new("Input", "LookInvertY", false);
        ENGINE.call::<One<_>>(&[]).0
    }
    #[track_caller]
    pub fn SetLookInvertY(invert: bool) {
        static ENGINE: EngineFunction = EngineFunction::new("Input", "SetLookInvertY", false);
        ENGINE.call::<One<()>>(&[&invert]).0
    }
}

pub struct Log;
impl Log {
    /// Log_Info("%s", text)
    #[track_caller]
    pub fn Print(text: impl Str) {
        static ENGINE: EngineFunction = EngineFunction::new("Log", "Print", false);
        ENGINE.call::<One<()>>(&[&text]).0
    }
    /// Log_Warning("%s", text)
    #[track_caller]
    pub fn PrintWarning(text: impl Str) {
        static ENGINE: EngineFunction = EngineFunction::new("Log", "PrintWarning", false);
        ENGINE.call::<One<()>>(&[&text]).0
    }
    /// Log_Error("%s", text)
    #[track_caller]
    pub fn PrintError(text: impl Str) {
        static ENGINE: EngineFunction = EngineFunction::new("Log", "PrintError", false);
        ENGINE.call::<One<()>>(&[&text]).0
    }
}

pub struct Material;
impl Material {
    /// still being compressed: for a loading screen
    #[track_caller]
    pub fn PicturesLeft() -> i64 {
        static ENGINE: EngineFunction = EngineFunction::new("Material", "PicturesLeft", false);
        ENGINE.call::<One<_>>(&[]).0
    }
    /// until none are left
    #[track_caller]
    pub fn WaitForPictures() {
        static ENGINE: EngineFunction = EngineFunction::new("Material", "WaitForPictures", false);
        ENGINE.call::<One<()>>(&[]).0
    }
}

pub struct Navigation;
impl Navigation {
    /// Sends the agent to a point. False if the entity has no NavAgent.
    #[track_caller]
    pub fn SetTarget(entity: Entity, target: Vector3) -> bool {
        static ENGINE: EngineFunction = EngineFunction::new("Navigation", "SetTarget", false);
        ENGINE.call::<One<_>>(&[&entity, &target]).0
    }
    #[track_caller]
    pub fn Stop(entity: Entity) {
        static ENGINE: EngineFunction = EngineFunction::new("Navigation", "Stop", false);
        ENGINE.call::<One<()>>(&[&entity]).0
    }
    #[track_caller]
    pub fn State(entity: Entity) -> String {
        static ENGINE: EngineFunction = EngineFunction::new("Navigation", "State", false);
        ENGINE.call::<One<_>>(&[&entity]).0
    }
    /// Sends every agent whose NavAgent.group is 'group' to a target, together: one flow field is made for the squad (not a path each) and each agent walks to target + its formation slot, turned to face the way the squad goes. Returns how many agents were sent. Agents with a radius keep from overlapping, whether they are in a squad or not.
    #[track_caller]
    pub fn SetGroupTarget(group: impl Integer, target: Vector3) -> i64 {
        static ENGINE: EngineFunction = EngineFunction::new("Navigation", "SetGroupTarget", false);
        ENGINE.call::<One<_>>(&[&group, &target]).0
    }
    /// Switches an entity's NavObstacle on or off. False if it has none.
    #[track_caller]
    pub fn SetObstacle(entity: Entity, enabled: bool) -> bool {
        static ENGINE: EngineFunction = EngineFunction::new("Navigation", "SetObstacle", false);
        ENGINE.call::<One<_>>(&[&entity, &enabled]).0
    }
    /// Path searching an Update may do, in floor spans looked at (default 3000: about 2 ms on a desktop processor). Agents over it stand until a later frame, so that many new targets at once do not stall one frame. At least one path is found each frame. 0 = no limit.
    #[track_caller]
    pub fn SetPathBudget(spans: impl Integer) {
        static ENGINE: EngineFunction = EngineFunction::new("Navigation", "SetPathBudget", false);
        ENGINE.call::<One<()>>(&[&spans]).0
    }
    /// the way as points; partial: as near as it gets
    #[track_caller]
    pub fn find(from: Vector3, to: Vector3, partial: impl Into<Option<bool>>) -> Option<Vec<Vector3>> {
        static ENGINE: EngineFunction = EngineFunction::new("Navigation", "find", false);
        ENGINE.call::<One<_>>(&[&from, &to, &Into::<Option<bool>>::into(partial)]).0
    }
    /// the closest walkable point
    #[track_caller]
    pub fn nearest(point: Vector3, max_distance: impl MaybeNumber) -> Option<Vector3> {
        static ENGINE: EngineFunction = EngineFunction::new("Navigation", "nearest", false);
        ENGINE.call::<One<_>>(&[&point, &max_distance]).0
    }
    /// whether the straight line between them can be walked
    #[track_caller]
    pub fn walkable(from: Vector3, to: Vector3) -> bool {
        static ENGINE: EngineFunction = EngineFunction::new("Navigation", "walkable", false);
        ENGINE.call::<One<_>>(&[&from, &to]).0
    }
    /// whether a NavObstacle blocks the mesh there
    #[track_caller]
    pub fn blocked(point: Vector3) -> bool {
        static ENGINE: EngineFunction = EngineFunction::new("Navigation", "blocked", false);
        ENGINE.call::<One<_>>(&[&point]).0
    }
    /// a mesh is loaded
    #[track_caller]
    pub fn ready() -> bool {
        static ENGINE: EngineFunction = EngineFunction::new("Navigation", "ready", false);
        ENGINE.call::<One<_>>(&[]).0
    }
    /// bakes the colliders now; also the number of spans
    #[track_caller]
    pub fn bake() -> (bool, Option<i64>) {
        static ENGINE: EngineFunction = EngineFunction::new("Navigation", "bake", false);
        ENGINE.call(&[])
    }
    /// bakes each loaded world cell to its own .navmesh (worldcells.h); agents then walk across cells
    #[track_caller]
    pub fn bake_cells(overwrite: impl Into<Option<bool>>) -> Option<i64> {
        static ENGINE: EngineFunction = EngineFunction::new("Navigation", "bake_cells", false);
        ENGINE.call::<One<_>>(&[&Into::<Option<bool>>::into(overwrite)]).0
    }
    /// a .navmesh file in the project
    #[track_caller]
    pub fn load(path: impl Str) -> bool {
        static ENGINE: EngineFunction = EngineFunction::new("Navigation", "load", false);
        ENGINE.call::<One<_>>(&[&path]).0
    }
    #[track_caller]
    pub fn save(path: impl Str) -> bool {
        static ENGINE: EngineFunction = EngineFunction::new("Navigation", "save", false);
        ENGINE.call::<One<_>>(&[&path]).0
    }
}

pub struct Network;
impl Network {
    /// opens this game to others (port 0: any free one); it goes on as it was. max_players counts the host. False if the port cannot be used
    #[track_caller]
    pub fn Host(port: impl Integer, max_players: impl Integer) -> bool {
        static ENGINE: EngineFunction = EngineFunction::new("Network", "Host", false);
        ENGINE.call::<One<_>>(&[&port, &max_players]).0
    }
    /// returns at once; the event "network.connected" or "network.disconnected" (with the reason) follows
    #[track_caller]
    pub fn Join(address: impl Str, port: impl Integer) -> bool {
        static ENGINE: EngineFunction = EngineFunction::new("Network", "Join", false);
        ENGINE.call::<One<_>>(&[&address, &port]).0
    }
    /// or stop hosting; back to playing alone
    #[track_caller]
    pub fn Leave() {
        static ENGINE: EngineFunction = EngineFunction::new("Network", "Leave", false);
        ENGINE.call::<One<()>>(&[]).0
    }
    /// this machine decides: hosting, or playing alone
    #[track_caller]
    pub fn IsHost() -> bool {
        static ENGINE: EngineFunction = EngineFunction::new("Network", "IsHost", false);
        ENGINE.call::<One<_>>(&[]).0
    }
    /// hosting, or joined to a host
    #[track_caller]
    pub fn IsOnline() -> bool {
        static ENGINE: EngineFunction = EngineFunction::new("Network", "IsOnline", false);
        ENGINE.call::<One<_>>(&[]).0
    }
    /// "offline", "hosting", "connecting" or "connected"
    #[track_caller]
    pub fn Status() -> String {
        static ENGINE: EngineFunction = EngineFunction::new("Network", "Status", false);
        ENGINE.call::<One<_>>(&[]).0
    }
    /// this program runs with no window (a server): there is no local player, so do not place a character for player 0
    #[track_caller]
    pub fn IsDedicated() -> bool {
        static ENGINE: EngineFunction = EngineFunction::new("Network", "IsDedicated", false);
        ENGINE.call::<One<_>>(&[]).0
    }
    /// the port this machine hosts on; 0 if it does not
    #[track_caller]
    pub fn Port() -> i64 {
        static ENGINE: EngineFunction = EngineFunction::new("Network", "Port", false);
        ENGINE.call::<One<_>>(&[]).0
    }
    /// what the others see; up to 31 bytes
    #[track_caller]
    pub fn SetPlayerName(name: impl Str) {
        static ENGINE: EngineFunction = EngineFunction::new("Network", "SetPlayerName", false);
        ENGINE.call::<One<()>>(&[&name]).0
    }
    /// a host's joiners must have set the same one; "" = none
    #[track_caller]
    pub fn SetPassword(password: impl Str) {
        static ENGINE: EngineFunction = EngineFunction::new("Network", "SetPassword", false);
        ENGINE.call::<One<()>>(&[&password]).0
    }
    /// what a search shows for this host; "" = hide from searches
    #[track_caller]
    pub fn SetGameTitle(title: impl Str) {
        static ENGINE: EngineFunction = EngineFunction::new("Network", "SetGameTitle", false);
        ENGINE.call::<One<()>>(&[&title]).0
    }
    /// which player this machine is; the host is 0
    #[track_caller]
    pub fn LocalPlayer() -> i64 {
        static ENGINE: EngineFunction = EngineFunction::new("Network", "LocalPlayer", false);
        ENGINE.call::<One<_>>(&[]).0
    }
    /// with the host; 1 when playing alone
    #[track_caller]
    pub fn PlayerCount() -> i64 {
        static ENGINE: EngineFunction = EngineFunction::new("Network", "PlayerCount", false);
        ENGINE.call::<One<_>>(&[]).0
    }
    #[track_caller]
    pub fn HasPlayer(player: impl Integer) -> bool {
        static ENGINE: EngineFunction = EngineFunction::new("Network", "HasPlayer", false);
        ENGINE.call::<One<_>>(&[&player]).0
    }
    /// "" if there is no such player
    #[track_caller]
    pub fn PlayerName(player: impl Integer) -> String {
        static ENGINE: EngineFunction = EngineFunction::new("Network", "PlayerName", false);
        ENGINE.call::<One<_>>(&[&player]).0
    }
    /// milliseconds there and back; the host knows everyone's, others only the host's
    #[track_caller]
    pub fn Ping(player: impl Integer) -> f64 {
        static ENGINE: EngineFunction = EngineFunction::new("Network", "Ping", false);
        ENGINE.call::<One<_>>(&[&player]).0
    }
    /// host
    #[track_caller]
    pub fn Kick(player: impl Integer, reason: impl Str) {
        static ENGINE: EngineFunction = EngineFunction::new("Network", "Kick", false);
        ENGINE.call::<One<()>>(&[&player, &reason]).0
    }
    /// looks for hosts on the local network; the event "network.found" follows for each
    #[track_caller]
    pub fn Search(port: impl Integer) {
        static ENGINE: EngineFunction = EngineFunction::new("Network", "Search", false);
        ENGINE.call::<One<()>>(&[&port]).0
    }
    /// its number, the same on every machine, to put in a message; 0 if it is not shared
    #[track_caller]
    pub fn EntityId(entity: Entity) -> i64 {
        static ENGINE: EngineFunction = EngineFunction::new("Network", "EntityId", false);
        ENGINE.call::<One<_>>(&[&entity]).0
    }
    /// nothing if there is no such entity (any more)
    #[track_caller]
    pub fn EntityFromId(id: impl Integer) -> Option<Entity> {
        static ENGINE: EngineFunction = EngineFunction::new("Network", "EntityFromId", false);
        ENGINE.call::<One<_>>(&[&id]).0
    }
    /// the player it belongs to; 0 (the host) unless given away
    #[track_caller]
    pub fn Owner(entity: Entity) -> i64 {
        static ENGINE: EngineFunction = EngineFunction::new("Network", "Owner", false);
        ENGINE.call::<One<_>>(&[&entity]).0
    }
    /// it belongs to the player at this machine
    #[track_caller]
    pub fn IsMine(entity: Entity) -> bool {
        static ENGINE: EngineFunction = EngineFunction::new("Network", "IsMine", false);
        ENGINE.call::<One<_>>(&[&entity]).0
    }
    /// host
    #[track_caller]
    pub fn SetOwner(entity: Entity, player: impl Integer) {
        static ENGINE: EngineFunction = EngineFunction::new("Network", "SetOwner", false);
        ENGINE.call::<One<()>>(&[&entity, &player]).0
    }
    /// puts it there with no gliding; the host for any entity, an owner for theirs
    #[track_caller]
    pub fn Teleport(entity: Entity, position: Vector3) {
        static ENGINE: EngineFunction = EngineFunction::new("Network", "Teleport", false);
        ENGINE.call::<One<()>>(&[&entity, &position]).0
    }
    /// seconds, the same moment on every machine (to within a few hundredths)
    #[track_caller]
    pub fn Time() -> f64 {
        static ENGINE: EngineFunction = EngineFunction::new("Network", "Time", false);
        ENGINE.call::<One<_>>(&[]).0
    }
    /// host: updates sent a second; 30 to begin with, 5 to 120
    #[track_caller]
    pub fn SetTickRate(per_second: impl Integer) {
        static ENGINE: EngineFunction = EngineFunction::new("Network", "SetTickRate", false);
        ENGINE.call::<One<()>>(&[&per_second]).0
    }
    /// a bad connection on purpose, each way; 0, 0, 0 ends it
    #[track_caller]
    pub fn Simulate(latency_ms: impl Number, jitter_ms: impl Number, loss_percent: impl Number) {
        static ENGINE: EngineFunction = EngineFunction::new("Network", "Simulate", false);
        ENGINE.call::<One<()>>(&[&latency_ms, &jitter_ms, &loss_percent]).0
    }
    /// sent and received lately
    #[track_caller]
    pub fn BytesPerSecond() -> i64 {
        static ENGINE: EngineFunction = EngineFunction::new("Network", "BytesPerSecond", false);
        ENGINE.call::<One<_>>(&[]).0
    }
    /// host
    #[track_caller]
    pub fn RemoveData(name: impl Str) -> bool {
        static ENGINE: EngineFunction = EngineFunction::new("Network", "RemoveData", false);
        ENGINE.call::<One<_>>(&[&name]).0
    }
    /// goes up with every change; 0 if there is no such block
    #[track_caller]
    pub fn DataVersion(name: impl Str) -> i64 {
        static ENGINE: EngineFunction = EngineFunction::new("Network", "DataVersion", false);
        ENGINE.call::<One<_>>(&[&name]).0
    }
    /// everything the host shared is here (always true on the host)
    #[track_caller]
    pub fn DataReady() -> bool {
        static ENGINE: EngineFunction = EngineFunction::new("Network", "DataReady", false);
        ENGINE.call::<One<_>>(&[]).0
    }
    /// client: tell the host what is held; it sends whatever differs
    #[track_caller]
    pub fn VerifyData() {
        static ENGINE: EngineFunction = EngineFunction::new("Network", "VerifyData", false);
        ENGINE.call::<One<()>>(&[]).0
    }
    /// host: what each player is sent a second
    #[track_caller]
    pub fn SetDataRate(bytes_per_second: impl Integer) {
        static ENGINE: EngineFunction = EngineFunction::new("Network", "SetDataRate", false);
        ENGINE.call::<One<()>>(&[&bytes_per_second]).0
    }
    /// host: places a prefab for every player, those who join later too
    #[track_caller]
    pub fn Spawn(prefab: impl Str, position: impl Into<Option<Vector3>>, options: impl Into<Option<NetworkSpawnOptions>>) -> Entity {
        static ENGINE: EngineFunction = EngineFunction::new("Network", "Spawn", false);
        ENGINE.call::<One<_>>(&[&prefab, &Into::<Option<Vector3>>::into(position), &Into::<Option<NetworkSpawnOptions>>::into(options)]).0
    }
    /// everyone in the game, the host (0) first; when playing alone, just you
    #[track_caller]
    pub fn Players() -> Vec<NetworkPlayer> {
        static ENGINE: EngineFunction = EngineFunction::new("Network", "Players", false);
        ENGINE.call::<One<_>>(&[]).0
    }
    /// host: a named value every player can Get, on a shared entity or (no entity) on the game; plain data up to 4 KB; nothing removes it
    #[track_caller]
    pub fn Set(entity: impl Into<Option<Entity>>, name: impl Str, value: impl Into<Value>) {
        static ENGINE: EngineFunction = EngineFunction::new("Network", "Set", false);
        ENGINE.call::<One<()>>(&[&Into::<Option<Entity>>::into(entity), &name, &Into::<Value>::into(value)]).0
    }
    /// host: a block of bytes every player holds a copy of (a simulation's state; up to 512 MB). Only what changed is sent, a little each tick; a late joiner is brought up to date
    #[track_caller]
    pub fn SetData(name: impl Str, bytes: impl Str) -> bool {
        static ENGINE: EngineFunction = EngineFunction::new("Network", "SetData", false);
        ENGINE.call::<One<_>>(&[&name, &bytes]).0
    }
    /// host: change bytes inside a block (offset from 0); only the chunks it touches are sent
    #[track_caller]
    pub fn PatchData(name: impl Str, offset: impl Integer, bytes: impl Str) -> bool {
        static ENGINE: EngineFunction = EngineFunction::new("Network", "PatchData", false);
        ENGINE.call::<One<_>>(&[&name, &offset, &bytes]).0
    }
    /// the block's bytes (a copy), nil if there is none. Check Network.DataReady() on a client first
    #[track_caller]
    pub fn GetData(name: impl Str) -> Option<String> {
        static ENGINE: EngineFunction = EngineFunction::new("Network", "GetData", false);
        ENGINE.call::<One<_>>(&[&name]).0
    }
    /// the value the host set
    #[track_caller]
    pub fn Get(entity: impl Into<Option<Entity>>, name: impl Str, default: impl Into<Value>) -> Value {
        static ENGINE: EngineFunction = EngineFunction::new("Network", "Get", false);
        ENGINE.call::<One<_>>(&[&Into::<Option<Entity>>::into(entity), &name, &Into::<Value>::into(default)]).0
    }
    /// what to do with a message of that name; one handler each, a new one replaces it
    ///
    /// `handler`: `function(sender: integer, ...: any)?`
    #[track_caller]
    pub fn On(name: impl Str, handler: impl Into<Option<Function>>) {
        static ENGINE: EngineFunction = EngineFunction::new("Network", "On", false);
        ENGINE.call::<One<()>>(&[&name, &Into::<Option<Function>>::into(handler)]).0
    }
    /// a message to the host; the host's own come straight back. Plain data, up to 64 KB, always arrives and in order
    #[track_caller]
    pub fn SendHost(name: impl Str, values: impl IntoArguments) -> bool {
        static ENGINE: EngineFunction = EngineFunction::new("Network", "SendHost", false);
        ENGINE.call::<One<_>>(&[&name, &Spread(values.into_arguments())]).0
    }
    /// host: to every player, this one too
    #[track_caller]
    pub fn SendAll(name: impl Str, values: impl IntoArguments) -> bool {
        static ENGINE: EngineFunction = EngineFunction::new("Network", "SendAll", false);
        ENGINE.call::<One<_>>(&[&name, &Spread(values.into_arguments())]).0
    }
    /// host: to one player
    #[track_caller]
    pub fn SendTo(player: impl Integer, name: impl Str, values: impl IntoArguments) -> bool {
        static ENGINE: EngineFunction = EngineFunction::new("Network", "SendTo", false);
        ENGINE.call::<One<_>>(&[&player, &name, &Spread(values.into_arguments())]).0
    }
    /// runs net_<name>(self, sender, ...) of the entity's script on the host
    #[track_caller]
    pub fn CallHost(entity: Entity, name: impl Str, values: impl IntoArguments) -> bool {
        static ENGINE: EngineFunction = EngineFunction::new("Network", "CallHost", false);
        ENGINE.call::<One<_>>(&[&entity, &name, &Spread(values.into_arguments())]).0
    }
    /// host: runs it on every machine, this one too
    #[track_caller]
    pub fn CallAll(entity: Entity, name: impl Str, values: impl IntoArguments) -> bool {
        static ENGINE: EngineFunction = EngineFunction::new("Network", "CallAll", false);
        ENGINE.call::<One<_>>(&[&entity, &name, &Spread(values.into_arguments())]).0
    }
    /// host: runs it on the machine of the entity's owner
    #[track_caller]
    pub fn CallOwner(entity: Entity, name: impl Str, values: impl IntoArguments) -> bool {
        static ENGINE: EngineFunction = EngineFunction::new("Network", "CallOwner", false);
        ENGINE.call::<One<_>>(&[&entity, &name, &Spread(values.into_arguments())]).0
    }
}

pub struct Noise;
impl Noise {
    /// a different seed gives a different world
    #[track_caller]
    pub fn SetSeed(seed: impl Integer) {
        static ENGINE: EngineFunction = EngineFunction::new("Noise", "SetSeed", false);
        ENGINE.call::<One<()>>(&[&seed]).0
    }
    #[track_caller]
    pub fn Seed() -> i64 {
        static ENGINE: EngineFunction = EngineFunction::new("Noise", "Seed", false);
        ENGINE.call::<One<_>>(&[]).0
    }
    /// range -1..1
    #[track_caller]
    pub fn Value3(x: impl Number, y: impl Number, z: impl Number) -> f64 {
        static ENGINE: EngineFunction = EngineFunction::new("Noise", "Value3", false);
        ENGINE.call::<One<_>>(&[&x, &y, &z]).0
    }
    /// layered, range -1..1
    #[track_caller]
    pub fn Fractal3(x: impl Number, y: impl Number, z: impl Number, octaves: impl Integer) -> f64 {
        static ENGINE: EngineFunction = EngineFunction::new("Noise", "Fractal3", false);
        ENGINE.call::<One<_>>(&[&x, &y, &z, &octaves]).0
    }
}

pub struct Physics2D;
impl Physics2D {
    /// world units / s / s; default 0, -20
    #[track_caller]
    pub fn SetGravity(gravity: Vector2) {
        static ENGINE: EngineFunction = EngineFunction::new("Physics2D", "SetGravity", false);
        ENGINE.call::<One<()>>(&[&gravity]).0
    }
    /// Moves an entity with a Collider2D by velocity * dt, sliding along what stops it, and returns the velocity that is left (0 on an axis that was blocked). Sets the Body2D's on_floor...
    #[track_caller]
    pub fn MoveAndSlide(entity: Entity, velocity: Vector2, dt: impl Number) -> Vector2 {
        static ENGINE: EngineFunction = EngineFunction::new("Physics2D", "MoveAndSlide", false);
        ENGINE.call::<One<_>>(&[&entity, &velocity, &dt]).0
    }
    #[track_caller]
    pub fn OnFloor(entity: Entity) -> bool {
        static ENGINE: EngineFunction = EngineFunction::new("Physics2D", "OnFloor", false);
        ENGINE.call::<One<_>>(&[&entity]).0
    }
    #[track_caller]
    pub fn OnWall(entity: Entity) -> bool {
        static ENGINE: EngineFunction = EngineFunction::new("Physics2D", "OnWall", false);
        ENGINE.call::<One<_>>(&[&entity]).0
    }
    #[track_caller]
    pub fn OnCeiling(entity: Entity) -> bool {
        static ENGINE: EngineFunction = EngineFunction::new("Physics2D", "OnCeiling", false);
        ENGINE.call::<One<_>>(&[&entity]).0
    }
    /// The first solid thing from 'from' to 'to' (nil: nothing, or a tile: see RaycastPoint).
    #[track_caller]
    pub fn Raycast(from: Vector2, to: Vector2) -> Option<Entity> {
        static ENGINE: EngineFunction = EngineFunction::new("Physics2D", "Raycast", false);
        ENGINE.call::<One<_>>(&[&from, &to]).0
    }
    /// where the ray stops: 'to' if nothing
    #[track_caller]
    pub fn RaycastPoint(from: Vector2, to: Vector2) -> Vector2 {
        static ENGINE: EngineFunction = EngineFunction::new("Physics2D", "RaycastPoint", false);
        ENGINE.call::<One<_>>(&[&from, &to]).0
    }
    /// a solid thing in the box
    #[track_caller]
    pub fn OverlapBox(centre: Vector2, size: Vector2) -> Option<Entity> {
        static ENGINE: EngineFunction = EngineFunction::new("Physics2D", "OverlapBox", false);
        ENGINE.call::<One<_>>(&[&centre, &size]).0
    }
    #[track_caller]
    pub fn OverlapCircle(centre: Vector2, radius: impl Number) -> Option<Entity> {
        static ENGINE: EngineFunction = EngineFunction::new("Physics2D", "OverlapCircle", false);
        ENGINE.call::<One<_>>(&[&centre, &radius]).0
    }
}

pub struct Quality;
impl Quality {
    /// For the game's options menu. "Low", "Medium", "High", "Ultra", or "Custom" when a setting was changed by itself
    #[track_caller]
    pub fn Level() -> String {
        static ENGINE: EngineFunction = EngineFunction::new("Quality", "Level", false);
        ENGINE.call::<One<_>>(&[]).0
    }
    /// false: no such level
    #[track_caller]
    pub fn SetLevel(name: impl Str) -> bool {
        static ENGINE: EngineFunction = EngineFunction::new("Quality", "SetLevel", false);
        ENGINE.call::<One<_>>(&[&name]).0
    }
    /// One setting by its name: "render_scale", "shadow_size", "shadow_cascades", "shadow_distance", "lamp_shadows", "draw_distance", and 0 or 1 for "relief", "bloom", "occlusion", "screen_reflections", "sun_rays", "focus", "motion_blur", "mist", "flares". "antialiasing" is 0, 1 or 2, "texture_size" pixels (0: no limit), "texture_filter" 1 to 16, "grass" 0 to 1. Get gives 0 for an unknown name
    #[track_caller]
    pub fn Get(name: impl Str) -> f64 {
        static ENGINE: EngineFunction = EngineFunction::new("Quality", "Get", false);
        ENGINE.call::<One<_>>(&[&name]).0
    }
    /// false: no such setting. Values out of range are brought into it
    #[track_caller]
    pub fn Set(name: impl Str, value: impl Number) -> bool {
        static ENGINE: EngineFunction = EngineFunction::new("Quality", "Set", false);
        ENGINE.call::<One<_>>(&[&name, &value]).0
    }
    /// back to the level this computer starts with
    #[track_caller]
    pub fn Reset() {
        static ENGINE: EngineFunction = EngineFunction::new("Quality", "Reset", false);
        ENGINE.call::<One<()>>(&[]).0
    }
}

pub struct ReflectionProbe;
impl ReflectionProbe {
    /// Takes a probe's picture again, over the next frames. ENTITY_NULL: every probe's.
    #[track_caller]
    pub fn Capture(entity: Entity) {
        static ENGINE: EngineFunction = EngineFunction::new("ReflectionProbe", "Capture", false);
        ENGINE.call::<One<()>>(&[&entity]).0
    }
}

// with component: Scatter
impl Scatter {
    /// For Lua: the Scatter component of entity e
    #[track_caller]
    pub fn Count(entity: Entity) -> i64 {
        static ENGINE: EngineFunction = EngineFunction::new("Scatter", "Count", false);
        ENGINE.call::<One<_>>(&[&entity]).0
    }
    #[track_caller]
    pub fn Add(entity: Entity, position: Vector3, yaw: impl Number, scale: impl Number) {
        static ENGINE: EngineFunction = EngineFunction::new("Scatter", "Add", false);
        ENGINE.call::<One<()>>(&[&entity, &position, &yaw, &scale]).0
    }
    #[track_caller]
    pub fn Clear(entity: Entity) {
        static ENGINE: EngineFunction = EngineFunction::new("Scatter", "Clear", false);
        ENGINE.call::<One<()>>(&[&entity]).0
    }
    #[track_caller]
    pub fn Erase(entity: Entity, centre: Vector3, radius: impl Number) -> i64 {
        static ENGINE: EngineFunction = EngineFunction::new("Scatter", "Erase", false);
        ENGINE.call::<One<_>>(&[&entity, &centre, &radius]).0
    }
    #[track_caller]
    pub fn Save(entity: Entity) -> bool {
        static ENGINE: EngineFunction = EngineFunction::new("Scatter", "Save", false);
        ENGINE.call::<One<_>>(&[&entity]).0
    }
    /// Fills a rectangle (x1, z1)..(x2, z2) of the terrain: density per 100 m2, scale between min and max, ground no steeper than max_slope degrees, between min_h and max_h metres, no two closer than spacing.
    #[track_caller]
    pub fn Fill(entity: Entity, x1: impl Number, z1: impl Number, x2: impl Number, z2: impl Number, density: impl Number, min_scale: impl Number, max_scale: impl Number, max_slope: impl Number, min_h: impl Number, max_h: impl Number, spacing: impl Number, seed: impl Integer) -> i64 {
        static ENGINE: EngineFunction = EngineFunction::new("Scatter", "Fill", false);
        ENGINE.call::<One<_>>(&[&entity, &x1, &z1, &x2, &z2, &density, &min_scale, &max_scale, &max_slope, &min_h, &max_h, &spacing, &seed]).0
    }
    #[track_caller]
    pub fn FillCircle2(entity: Entity, centre: Vector3, radius: impl Number, density: impl Number, min_scale: impl Number, max_scale: impl Number, max_slope: impl Number, min_h: impl Number, max_h: impl Number, spacing: impl Number, seed: impl Integer) -> i64 {
        static ENGINE: EngineFunction = EngineFunction::new("Scatter", "FillCircle2", false);
        ENGINE.call::<One<_>>(&[&entity, &centre, &radius, &density, &min_scale, &max_scale, &max_slope, &min_h, &max_h, &spacing, &seed]).0
    }
}

pub struct Scene;
impl Scene {
    /// Where a world point is on a screen of width x height pixels, seen through the main camera (call Scene_UpdateTransforms first). False (and *out untouched) when there is no camera or the point is behind it.
    #[track_caller]
    pub fn WorldToScreen(point: Vector3, width: impl Integer, height: impl Integer) -> (bool, Vector2) {
        static ENGINE: EngineFunction = EngineFunction::new("Scene", "WorldToScreen", false);
        ENGINE.call(&[&point, &width, &height])
    }
    /// it and everything under it
    #[track_caller]
    pub fn DestroyTree(root: Entity) {
        static ENGINE: EngineFunction = EngineFunction::new("Scene", "DestroyTree", false);
        ENGINE.call::<One<()>>(&[&root]).0
    }
    #[track_caller]
    pub fn Parent(entity: Entity) -> Option<Entity> {
        static ENGINE: EngineFunction = EngineFunction::new("Scene", "Parent", false);
        ENGINE.call::<One<_>>(&[&entity]).0
    }
    #[track_caller]
    pub fn FirstChild(entity: Entity) -> Option<Entity> {
        static ENGINE: EngineFunction = EngineFunction::new("Scene", "FirstChild", false);
        ENGINE.call::<One<_>>(&[&entity]).0
    }
    #[track_caller]
    pub fn NextSibling(entity: Entity) -> Option<Entity> {
        static ENGINE: EngineFunction = EngineFunction::new("Scene", "NextSibling", false);
        ENGINE.call::<One<_>>(&[&entity]).0
    }
    #[track_caller]
    pub fn IsAncestor(ancestor: Entity, entity: Entity) -> bool {
        static ENGINE: EngineFunction = EngineFunction::new("Scene", "IsAncestor", false);
        ENGINE.call::<One<_>>(&[&ancestor, &entity]).0
    }
    /// Root entities in order: Scene_FirstRoot, then Scene_NextSibling.
    #[track_caller]
    pub fn FirstRoot() -> Option<Entity> {
        static ENGINE: EngineFunction = EngineFunction::new("Scene", "FirstRoot", false);
        ENGINE.call::<One<_>>(&[]).0
    }
    /// "" if it has none
    #[track_caller]
    pub fn Name(entity: Entity) -> String {
        static ENGINE: EngineFunction = EngineFunction::new("Scene", "Name", false);
        ENGINE.call::<One<_>>(&[&entity]).0
    }
    #[track_caller]
    pub fn SetName(entity: Entity, name: impl Str) {
        static ENGINE: EngineFunction = EngineFunction::new("Scene", "SetName", false);
        ENGINE.call::<One<()>>(&[&entity, &name]).0
    }
    /// every WorldTransform, parents first
    #[track_caller]
    pub fn UpdateTransforms() {
        static ENGINE: EngineFunction = EngineFunction::new("Scene", "UpdateTransforms", false);
        ENGINE.call::<One<()>>(&[]).0
    }
    /// moves every playing Animator on by dt seconds
    #[track_caller]
    pub fn Animate(dt: impl Number) {
        static ENGINE: EngineFunction = EngineFunction::new("Scene", "Animate", false);
        ENGINE.call::<One<()>>(&[&dt]).0
    }
    #[track_caller]
    pub fn WorldPosition(entity: Entity) -> Vector3 {
        static ENGINE: EngineFunction = EngineFunction::new("Scene", "WorldPosition", false);
        ENGINE.call::<One<_>>(&[&entity]).0
    }
    #[track_caller]
    pub fn SetWorldPosition(entity: Entity, p: Vector3) {
        static ENGINE: EngineFunction = EngineFunction::new("Scene", "SetWorldPosition", false);
        ENGINE.call::<One<()>>(&[&entity, &p]).0
    }
    /// So are models, Scatter chunks and grass behind something large: still, solid models and the ground hide what is behind them. On by default.
    #[track_caller]
    pub fn SetHiding(on: bool) {
        static ENGINE: EngineFunction = EngineFunction::new("Scene", "SetHiding", false);
        ENGINE.call::<One<()>>(&[&on]).0
    }
    #[track_caller]
    pub fn Hiding() -> bool {
        static ENGINE: EngineFunction = EngineFunction::new("Scene", "Hiding", false);
        ENGINE.call::<One<_>>(&[]).0
    }
    /// 0 = no limit
    #[track_caller]
    pub fn SetDrawDistance(metres: impl Number) {
        static ENGINE: EngineFunction = EngineFunction::new("Scene", "SetDrawDistance", false);
        ENGINE.call::<One<()>>(&[&metres]).0
    }
    #[track_caller]
    pub fn DrawDistance() -> f64 {
        static ENGINE: EngineFunction = EngineFunction::new("Scene", "DrawDistance", false);
        ENGINE.call::<One<_>>(&[]).0
    }
}

// with component: Animator
impl Animator {
    /// Starts clip ("" = the first one) on e's Animator, fading from what it plays now over fade seconds (0 = cut). Playing it again while it is already the current clip changes nothing. Adds no Animator: false if e has none. Starts it playing from time 0.
    #[track_caller]
    pub fn Play(entity: Entity, clip: impl Str, fade: impl Number) -> bool {
        static ENGINE: EngineFunction = EngineFunction::new("Animator", "Play", false);
        ENGINE.call::<One<_>>(&[&entity, &clip, &fade]).0
    }
    /// the clip it plays ("" if none)
    #[track_caller]
    pub fn Clip(entity: Entity) -> String {
        static ENGINE: EngineFunction = EngineFunction::new("Animator", "Clip", false);
        ENGINE.call::<One<_>>(&[&entity]).0
    }
    /// a crossfade is still running
    #[track_caller]
    pub fn Fading(entity: Entity) -> bool {
        static ENGINE: EngineFunction = EngineFunction::new("Animator", "Fading", false);
        ENGINE.call::<One<_>>(&[&entity]).0
    }
}

pub struct Spline;
impl Spline {
    /// 0 if it has no Spline
    #[track_caller]
    pub fn PointCount(entity: Entity) -> i64 {
        static ENGINE: EngineFunction = EngineFunction::new("Spline", "PointCount", false);
        ENGINE.call::<One<_>>(&[&entity]).0
    }
    #[track_caller]
    pub fn IsClosed(entity: Entity) -> bool {
        static ENGINE: EngineFunction = EngineFunction::new("Spline", "IsClosed", false);
        ENGINE.call::<One<_>>(&[&entity]).0
    }
    /// metres, in the world
    #[track_caller]
    pub fn Length(entity: Entity) -> f64 {
        static ENGINE: EngineFunction = EngineFunction::new("Spline", "Length", false);
        ENGINE.call::<One<_>>(&[&entity]).0
    }
    /// Where the entity's curve is a distance along it, and the unit direction it runs there. False if it has no curve.
    #[track_caller]
    pub fn PointAt(entity: Entity, distance: impl Number) -> (bool, Vector3, Vector3) {
        static ENGINE: EngineFunction = EngineFunction::new("Spline", "PointAt", false);
        ENGINE.call(&[&entity, &distance])
    }
    /// The point on the entity's curve nearest to a world point: how far along it is, and where. False if it has no curve.
    #[track_caller]
    pub fn Closest(entity: Entity, point: Vector3) -> (bool, f64, Vector3) {
        static ENGINE: EngineFunction = EngineFunction::new("Spline", "Closest", false);
        ENGINE.call(&[&entity, &point])
    }
    /// Control point number (from 1) in the world; zero when there is none
    #[track_caller]
    pub fn Point(entity: Entity, number: impl Integer) -> Vector3 {
        static ENGINE: EngineFunction = EngineFunction::new("Spline", "Point", false);
        ENGINE.call::<One<_>>(&[&entity, &number]).0
    }
    /// moves a control point (world position)
    #[track_caller]
    pub fn SetPoint(entity: Entity, number: impl Integer, position: Vector3) -> bool {
        static ENGINE: EngineFunction = EngineFunction::new("Spline", "SetPoint", false);
        ENGINE.call::<One<_>>(&[&entity, &number, &position]).0
    }
    /// at the end
    #[track_caller]
    pub fn AddPoint(entity: Entity, position: Vector3) -> bool {
        static ENGINE: EngineFunction = EngineFunction::new("Spline", "AddPoint", false);
        ENGINE.call::<One<_>>(&[&entity, &position]).0
    }
    #[track_caller]
    pub fn RemovePoint(entity: Entity, number: impl Integer) -> bool {
        static ENGINE: EngineFunction = EngineFunction::new("Spline", "RemovePoint", false);
        ENGINE.call::<One<_>>(&[&entity, &number]).0
    }
}

// with component: Camera2D
impl Camera2D {
    /// strength: world units
    #[track_caller]
    pub fn Shake(camera: Entity, strength: impl Number, seconds: impl Number) {
        static ENGINE: EngineFunction = EngineFunction::new("Camera2D", "Shake", false);
        ENGINE.call::<One<()>>(&[&camera, &strength, &seconds]).0
    }
}

// with component: SpriteAnimator
impl SpriteAnimator {
    /// Plays a clip from its start ("" = the sheet's first). Asking for the clip already playing changes nothing. False if the entity has no SpriteAnimator.
    #[track_caller]
    pub fn Play(entity: Entity, clip: impl Str) -> bool {
        static ENGINE: EngineFunction = EngineFunction::new("SpriteAnimator", "Play", false);
        ENGINE.call::<One<_>>(&[&entity, &clip]).0
    }
    /// a clip that does not loop is at its end
    #[track_caller]
    pub fn Finished(entity: Entity) -> bool {
        static ENGINE: EngineFunction = EngineFunction::new("SpriteAnimator", "Finished", false);
        ENGINE.call::<One<_>>(&[&entity]).0
    }
}

pub struct OverheadCamera;
impl OverheadCamera {
    /// Pixels of the game view (x, y: from its top left; width and height of the view) to the ground
    #[track_caller]
    pub fn GroundAt(x: impl Number, y: impl Number, view_w: impl Number, view_h: impl Number) -> (bool, Vector3) {
        static ENGINE: EngineFunction = EngineFunction::new("OverheadCamera", "GroundAt", false);
        ENGINE.call(&[&x, &y, &view_w, &view_h])
    }
    /// The same for the mouse, in the game view
    #[track_caller]
    pub fn CursorGround() -> (bool, Vector3) {
        static ENGINE: EngineFunction = EngineFunction::new("OverheadCamera", "CursorGround", false);
        ENGINE.call(&[])
    }
    /// Moves the camera rig's focus to x, z (a click on the minimap). False without a rig.
    #[track_caller]
    pub fn LookAt(x: impl Number, z: impl Number) -> bool {
        static ENGINE: EngineFunction = EngineFunction::new("OverheadCamera", "LookAt", false);
        ENGINE.call::<One<_>>(&[&x, &z]).0
    }
}

pub struct Fog;
impl Fog {
    /// Makes the fog: a grid of width x height cells over the rectangle (x, z, size_x, size_z), unexplored for every team (teams 1 .. FOG_MAX_TEAMS). Heights come from the terrain, so run Fog.RefreshHeights after it changes.
    #[track_caller]
    pub fn Setup(width: impl Integer, height: impl Integer, x: impl Number, z: impl Number, size_x: impl Number, size_z: impl Number, teams: impl Integer) -> bool {
        static ENGINE: EngineFunction = EngineFunction::new("Fog", "Setup", false);
        ENGINE.call::<One<_>>(&[&width, &height, &x, &z, &size_x, &size_z, &teams]).0
    }
    /// no fog at all: hidden models are seen again, and its overlay leaves the ground at the next Fog_Step
    #[track_caller]
    pub fn Clear() {
        static ENGINE: EngineFunction = EngineFunction::new("Fog", "Clear", false);
        ENGINE.call::<One<()>>(&[]).0
    }
    #[track_caller]
    pub fn Active() -> bool {
        static ENGINE: EngineFunction = EngineFunction::new("Fog", "Active", false);
        ENGINE.call::<One<_>>(&[]).0
    }
    #[track_caller]
    pub fn RefreshHeights() {
        static ENGINE: EngineFunction = EngineFunction::new("Fog", "RefreshHeights", false);
        ENGINE.call::<One<()>>(&[]).0
    }
    /// Every Vision's sight is worked out this often (seconds, default 0.2); 0: only when Fog.Update is called
    #[track_caller]
    pub fn SetInterval(seconds: impl Number) {
        static ENGINE: EngineFunction = EngineFunction::new("Fog", "SetInterval", false);
        ENGINE.call::<One<()>>(&[&seconds]).0
    }
    /// the teams' sight now: what was seen stays explored
    #[track_caller]
    pub fn Update() {
        static ENGINE: EngineFunction = EngineFunction::new("Fog", "Update", false);
        ENGINE.call::<One<()>>(&[]).0
    }
    /// Uncovers a circle by hand for this frame's sight (Fog.Update starts again from what Vision components see)
    #[track_caller]
    pub fn Reveal(team: impl Integer, x: impl Number, z: impl Number, radius: impl Number, eye_height: impl Number) {
        static ENGINE: EngineFunction = EngineFunction::new("Fog", "Reveal", false);
        ENGINE.call::<One<()>>(&[&team, &x, &z, &radius, &eye_height]).0
    }
    /// 0 unexplored, 1 explored, 2 in sight; -1: no fog there
    #[track_caller]
    pub fn StateAt(team: impl Integer, x: impl Number, z: impl Number) -> i64 {
        static ENGINE: EngineFunction = EngineFunction::new("Fog", "StateAt", false);
        ENGINE.call::<One<_>>(&[&team, &x, &z]).0
    }
    #[track_caller]
    pub fn Visible(team: impl Integer, x: impl Number, z: impl Number) -> bool {
        static ENGINE: EngineFunction = EngineFunction::new("Fog", "Visible", false);
        ENGINE.call::<One<_>>(&[&team, &x, &z]).0
    }
    /// seen once, now or before
    #[track_caller]
    pub fn Explored(team: impl Integer, x: impl Number, z: impl Number) -> bool {
        static ENGINE: EngineFunction = EngineFunction::new("Fog", "Explored", false);
        ENGINE.call::<One<_>>(&[&team, &x, &z]).0
    }
    /// the whole map (a cheat, a scouting reward), or back to dark
    #[track_caller]
    pub fn ExploreAll(team: impl Integer, explored: bool) {
        static ENGINE: EngineFunction = EngineFunction::new("Fog", "ExploreAll", false);
        ENGINE.call::<One<()>>(&[&team, &explored]).0
    }
    /// whose eyes the screen shows: Vision.hide_in_fog models of other teams hide; -1: nobody's
    #[track_caller]
    pub fn SetViewer(team: impl Integer) {
        static ENGINE: EngineFunction = EngineFunction::new("Fog", "SetViewer", false);
        ENGINE.call::<One<()>>(&[&team]).0
    }
    #[track_caller]
    pub fn Viewer() -> i64 {
        static ENGINE: EngineFunction = EngineFunction::new("Fog", "Viewer", false);
        ENGINE.call::<One<_>>(&[]).0
    }
    /// Shows the viewer's fog on the terrain as overlay 'slot' (0 or 1); -1 takes it off. The overlay is the fog's own grid.
    #[track_caller]
    pub fn Show(slot: impl Integer) -> bool {
        static ENGINE: EngineFunction = EngineFunction::new("Fog", "Show", false);
        ENGINE.call::<One<_>>(&[&slot]).0
    }
    /// A team's explored cells for a save file, and back. The text is run-length coded; valid until the next call.
    #[track_caller]
    pub fn Dump(team: impl Integer) -> String {
        static ENGINE: EngineFunction = EngineFunction::new("Fog", "Dump", false);
        ENGINE.call::<One<_>>(&[&team]).0
    }
    /// A Fog.Setup later in the same frame, or the first one when there is no fog yet, starts with it (a saved game is read before its level's scripts start).
    #[track_caller]
    pub fn Restore(team: impl Integer, text: impl Str) -> bool {
        static ENGINE: EngineFunction = EngineFunction::new("Fog", "Restore", false);
        ENGINE.call::<One<_>>(&[&team, &text]).0
    }
}

pub struct Minimap;
impl Minimap {
    /// The ground seen from above, baked into a picture for the Minimap widget (gui.h) to draw. Colours follow the height, shaded by the slope; 'size' pixels a side (up to 1024).
    #[track_caller]
    pub fn Bake(size: impl Integer, x: impl Number, z: impl Number, size_x: impl Number, size_z: impl Number) -> bool {
        static ENGINE: EngineFunction = EngineFunction::new("Minimap", "Bake", false);
        ENGINE.call::<One<_>>(&[&size, &x, &z, &size_x, &size_z]).0
    }
    #[track_caller]
    pub fn Clear() {
        static ENGINE: EngineFunction = EngineFunction::new("Minimap", "Clear", false);
        ENGINE.call::<One<()>>(&[]).0
    }
    /// a right click on the map sends the selection there
    #[track_caller]
    pub fn orders(element: Entity, options: impl Into<Value>) {
        static ENGINE: EngineFunction = EngineFunction::new("Minimap", "orders", false);
        ENGINE.call::<One<()>>(&[&element, &Into::<Value>::into(options)]).0
    }
}

pub struct Strategy;
impl Strategy {
    /// The game view's size in pixels (what UI.entities_in_rect and the mouse use); the window's when it is all of it
    #[track_caller]
    pub fn ViewSize() -> (f64, f64) {
        static ENGINE: EngineFunction = EngineFunction::new("Strategy", "ViewSize", false);
        ENGINE.call(&[])
    }
    /// a part of the ground markers: fn calls add(x, z, half_x, half_z, angle, shape, color, thickness) for each
    ///
    /// `fn`: `function(add: function)`
    #[track_caller]
    pub fn add_markers<A1>(name: impl Str, r#fn: impl IntoFunction<A1>) {
        static ENGINE: EngineFunction = EngineFunction::new("Strategy", "add_markers", false);
        ENGINE.call::<One<()>>(&[&name, &r#fn.into_function()]).0
    }
    #[track_caller]
    pub fn remove_markers(name: impl Str) {
        static ENGINE: EngineFunction = EngineFunction::new("Strategy", "remove_markers", false);
        ENGINE.call::<One<()>>(&[&name]).0
    }
}

pub struct GameSpeed;
impl GameSpeed {
    /// How fast the game runs: the scripts, physics, navigation, timers and the Clock all get the time times this. The UI, the camera rig and the sound settings keep real time, so a paused game can still be looked around and given orders in. Not saved. 0 pauses; up to 16.
    #[track_caller]
    pub fn Set(speed: impl Number) {
        static ENGINE: EngineFunction = EngineFunction::new("GameSpeed", "Set", false);
        ENGINE.call::<One<()>>(&[&speed]).0
    }
    #[track_caller]
    pub fn Get() -> f64 {
        static ENGINE: EngineFunction = EngineFunction::new("GameSpeed", "Get", false);
        ENGINE.call::<One<_>>(&[]).0
    }
    /// pauses, keeping the speed to come back to
    #[track_caller]
    pub fn Pause(paused: bool) {
        static ENGINE: EngineFunction = EngineFunction::new("GameSpeed", "Pause", false);
        ENGINE.call::<One<()>>(&[&paused]).0
    }
    #[track_caller]
    pub fn Paused() -> bool {
        static ENGINE: EngineFunction = EngineFunction::new("GameSpeed", "Paused", false);
        ENGINE.call::<One<_>>(&[]).0
    }
    /// what the frame's time is multiplied by: 0 paused, else the speed
    #[track_caller]
    pub fn Scale() -> f64 {
        static ENGINE: EngineFunction = EngineFunction::new("GameSpeed", "Scale", false);
        ENGINE.call::<One<_>>(&[]).0
    }
    /// seconds of real time since the game started: keeps counting while paused (double clicks, key repeats)
    #[track_caller]
    pub fn RealTime() -> f64 {
        static ENGINE: EngineFunction = EngineFunction::new("GameSpeed", "RealTime", false);
        ENGINE.call::<One<_>>(&[]).0
    }
    /// while paused: the next frame runs once at the normal 1/60 s step
    #[track_caller]
    pub fn Step() {
        static ENGINE: EngineFunction = EngineFunction::new("GameSpeed", "Step", false);
        ENGINE.call::<One<()>>(&[]).0
    }
}

// with component: Terrain
impl Terrain {
    #[track_caller]
    pub fn Cells() -> i64 {
        static ENGINE: EngineFunction = EngineFunction::new("Terrain", "Cells", false);
        ENGINE.call::<One<_>>(&[]).0
    }
    #[track_caller]
    pub fn Spacing() -> f64 {
        static ENGINE: EngineFunction = EngineFunction::new("Terrain", "Spacing", false);
        ENGINE.call::<One<_>>(&[]).0
    }
    /// metres per side
    #[track_caller]
    pub fn Size() -> f64 {
        static ENGINE: EngineFunction = EngineFunction::new("Terrain", "Size", false);
        ENGINE.call::<One<_>>(&[]).0
    }
    /// middle of the grid, on the ground
    #[track_caller]
    pub fn Center() -> Vector3 {
        static ENGINE: EngineFunction = EngineFunction::new("Terrain", "Center", false);
        ENGINE.call::<One<_>>(&[]).0
    }
    /// outside: the nearest edge
    #[track_caller]
    pub fn HeightAt(x: impl Number, z: impl Number) -> f64 {
        static ENGINE: EngineFunction = EngineFunction::new("Terrain", "HeightAt", false);
        ENGINE.call::<One<_>>(&[&x, &z]).0
    }
    /// the ground's up direction
    #[track_caller]
    pub fn NormalAt(x: impl Number, z: impl Number) -> Vector3 {
        static ENGINE: EngineFunction = EngineFunction::new("Terrain", "NormalAt", false);
        ENGINE.call::<One<_>>(&[&x, &z]).0
    }
    #[track_caller]
    pub fn Contains(x: impl Number, z: impl Number) -> bool {
        static ENGINE: EngineFunction = EngineFunction::new("Terrain", "Contains", false);
        ENGINE.call::<One<_>>(&[&x, &z]).0
    }
    /// First point where the ray meets the ground within max_dist metres; false if none.
    #[track_caller]
    pub fn Raycast(ray: Ray, max_dist: impl Number) -> (bool, Vector3) {
        static ENGINE: EngineFunction = EngineFunction::new("Terrain", "Raycast", false);
        ENGINE.call(&[&ray, &max_dist])
    }
    /// 0 outside the grid
    #[track_caller]
    pub fn GetSample(ix: impl Integer, iz: impl Integer) -> f64 {
        static ENGINE: EngineFunction = EngineFunction::new("Terrain", "GetSample", false);
        ENGINE.call::<One<_>>(&[&ix, &iz]).0
    }
    #[track_caller]
    pub fn SetSample(ix: impl Integer, iz: impl Integer, h: impl Number) {
        static ENGINE: EngineFunction = EngineFunction::new("Terrain", "SetSample", false);
        ENGINE.call::<One<()>>(&[&ix, &iz, &h]).0
    }
    #[track_caller]
    pub fn GetWeight(ix: impl Integer, iz: impl Integer, layer: impl Integer) -> i64 {
        static ENGINE: EngineFunction = EngineFunction::new("Terrain", "GetWeight", false);
        ENGINE.call::<One<_>>(&[&ix, &iz, &layer]).0
    }
    /// The same for layers 0..3 alone, in r, g, b, a. SetSplat takes the others away.
    #[track_caller]
    pub fn GetSplat(ix: impl Integer, iz: impl Integer) -> Color {
        static ENGINE: EngineFunction = EngineFunction::new("Terrain", "GetSplat", false);
        ENGINE.call::<One<_>>(&[&ix, &iz]).0
    }
    #[track_caller]
    pub fn SurfaceAt(x: impl Number, z: impl Number) -> String {
        static ENGINE: EngineFunction = EngineFunction::new("Terrain", "SurfaceAt", false);
        ENGINE.call::<One<_>>(&[&x, &z]).0
    }
    /// 0..7, -1 over a hole or outside
    #[track_caller]
    pub fn LayerAt(x: impl Number, z: impl Number) -> i64 {
        static ENGINE: EngineFunction = EngineFunction::new("Terrain", "LayerAt", false);
        ENGINE.call::<One<_>>(&[&x, &z]).0
    }
    #[track_caller]
    pub fn LayerSurface(layer: impl Integer) -> String {
        static ENGINE: EngineFunction = EngineFunction::new("Terrain", "LayerSurface", false);
        ENGINE.call::<One<_>>(&[&layer]).0
    }
    /// the cell under the point
    #[track_caller]
    pub fn IsHole(x: impl Number, z: impl Number) -> bool {
        static ENGINE: EngineFunction = EngineFunction::new("Terrain", "IsHole", false);
        ENGINE.call::<One<_>>(&[&x, &z]).0
    }
    #[track_caller]
    pub fn SetHole(ix: impl Integer, iz: impl Integer, hole: bool) {
        static ENGINE: EngineFunction = EngineFunction::new("Terrain", "SetHole", false);
        ENGINE.call::<One<()>>(&[&ix, &iz, &hole]).0
    }
    #[track_caller]
    pub fn HoleCount() -> i64 {
        static ENGINE: EngineFunction = EngineFunction::new("Terrain", "HoleCount", false);
        ENGINE.call::<One<_>>(&[]).0
    }
    /// a smooth hill, or a crater when metres is below 0
    #[track_caller]
    pub fn Raise(x: impl Number, z: impl Number, radius: impl Number, metres: impl Number) {
        static ENGINE: EngineFunction = EngineFunction::new("Terrain", "Raise", false);
        ENGINE.call::<One<()>>(&[&x, &z, &radius, &metres]).0
    }
    /// level ground at that height, easing out over its outer third
    #[track_caller]
    pub fn Flatten(x: impl Number, z: impl Number, radius: impl Number, height: impl Number) {
        static ENGINE: EngineFunction = EngineFunction::new("Terrain", "Flatten", false);
        ENGINE.call::<One<()>>(&[&x, &z, &radius, &height]).0
    }
    /// amount 0..1: how much of the layer (0..7) is added
    #[track_caller]
    pub fn Paint(x: impl Number, z: impl Number, radius: impl Number, layer: impl Integer, amount: impl Number) {
        static ENGINE: EngineFunction = EngineFunction::new("Terrain", "Paint", false);
        ENGINE.call::<One<()>>(&[&x, &z, &radius, &layer, &amount]).0
    }
    /// false closes the holes there
    #[track_caller]
    pub fn CutHole(x: impl Number, z: impl Number, radius: impl Number, open: bool) {
        static ENGINE: EngineFunction = EngineFunction::new("Terrain", "CutHole", false);
        ENGINE.call::<One<()>>(&[&x, &z, &radius, &open]).0
    }
    /// layer 0..7
    #[track_caller]
    pub fn LayerTint(layer: impl Integer) -> Color {
        static ENGINE: EngineFunction = EngineFunction::new("Terrain", "LayerTint", false);
        ENGINE.call::<One<_>>(&[&layer]).0
    }
    /// at once and without cost: grass that turns yellow in autumn
    #[track_caller]
    pub fn SetLayerTint(layer: impl Integer, tint: Color) {
        static ENGINE: EngineFunction = EngineFunction::new("Terrain", "SetLayerTint", false);
        ENGINE.call::<One<()>>(&[&layer, &tint]).0
    }
    /// width 0 removes it
    #[track_caller]
    pub fn SetOverlay(slot: impl Integer, width: impl Integer, height: impl Integer, x: impl Number, z: impl Number, size_x: impl Number, size_z: impl Number) -> bool {
        static ENGINE: EngineFunction = EngineFunction::new("Terrain", "SetOverlay", false);
        ENGINE.call::<One<_>>(&[&slot, &width, &height, &x, &z, &size_x, &size_z]).0
    }
    /// NaN outside
    #[track_caller]
    pub fn OverlayAt(slot: impl Integer, x: impl Number, z: impl Number) -> f64 {
        static ENGINE: EngineFunction = EngineFunction::new("Terrain", "OverlayAt", false);
        ENGINE.call::<One<_>>(&[&slot, &x, &z]).0
    }
    /// a three-colour ramp
    #[track_caller]
    pub fn SetOverlayColors(slot: impl Integer, low: Color, mid: Color, high: Color, lo: impl Number, hi: impl Number) {
        static ENGINE: EngineFunction = EngineFunction::new("Terrain", "SetOverlayColors", false);
        ENGINE.call::<One<()>>(&[&slot, &low, &mid, &high, &lo, &hi]).0
    }
    /// every cell
    #[track_caller]
    pub fn FillOverlay(slot: impl Integer, value: impl Number) {
        static ENGINE: EngineFunction = EngineFunction::new("Terrain", "FillOverlay", false);
        ENGINE.call::<One<()>>(&[&slot, &value]).0
    }
    /// the cells whose centre is within radius
    #[track_caller]
    pub fn PaintOverlay(slot: impl Integer, x: impl Number, z: impl Number, radius: impl Number, value: impl Number) {
        static ENGINE: EngineFunction = EngineFunction::new("Terrain", "PaintOverlay", false);
        ENGINE.call::<One<()>>(&[&slot, &x, &z, &radius, &value]).0
    }
    /// Decal number 'index' (0 up; at most one past the last set); Terrain.ClearDecals() removes them all. shape: 0 disc, 1 ring, 2 square, 3 frame, 4 image
    #[track_caller]
    pub fn SetDecal(index: impl Integer, center: Vector2, size: Vector2, angle: impl Number, shape: impl Integer, color: Color, thickness: impl Number) {
        static ENGINE: EngineFunction = EngineFunction::new("Terrain", "SetDecal", false);
        ENGINE.call::<One<()>>(&[&index, &center, &size, &angle, &shape, &color, &thickness]).0
    }
    #[track_caller]
    pub fn ClearDecals() {
        static ENGINE: EngineFunction = EngineFunction::new("Terrain", "ClearDecals", false);
        ENGINE.call::<One<()>>(&[]).0
    }
    /// true if the ground under the point is in memory (a map: always)
    #[track_caller]
    pub fn IsLoadedAt(x: impl Number, z: impl Number) -> bool {
        static ENGINE: EngineFunction = EngineFunction::new("Terrain", "IsLoadedAt", false);
        ENGINE.call::<One<_>>(&[&x, &z]).0
    }
    /// per side; 1 for a map
    #[track_caller]
    pub fn Regions() -> i64 {
        static ENGINE: EngineFunction = EngineFunction::new("Terrain", "Regions", false);
        ENGINE.call::<One<_>>(&[]).0
    }
    /// cells per region side; a map: its cells
    #[track_caller]
    pub fn RegionCells() -> i64 {
        static ENGINE: EngineFunction = EngineFunction::new("Terrain", "RegionCells", false);
        ENGINE.call::<One<_>>(&[]).0
    }
}

// with component: TileMap
impl TileMap {
    /// -1: empty
    #[track_caller]
    pub fn Get(entity: Entity, x: impl Integer, y: impl Integer) -> i64 {
        static ENGINE: EngineFunction = EngineFunction::new("TileMap", "Get", false);
        ENGINE.call::<One<_>>(&[&entity, &x, &y]).0
    }
    /// -1 clears
    #[track_caller]
    pub fn Set(entity: Entity, x: impl Integer, y: impl Integer, tile: impl Integer) -> bool {
        static ENGINE: EngineFunction = EngineFunction::new("TileMap", "Set", false);
        ENGINE.call::<One<_>>(&[&entity, &x, &y, &tile]).0
    }
    #[track_caller]
    pub fn Fill(entity: Entity, x: impl Integer, y: impl Integer, width: impl Integer, height: impl Integer, tile: impl Integer) {
        static ENGINE: EngineFunction = EngineFunction::new("TileMap", "Fill", false);
        ENGINE.call::<One<()>>(&[&entity, &x, &y, &width, &height, &tile]).0
    }
    /// the cell a world point is in
    #[track_caller]
    pub fn Cell(entity: Entity, point: Vector3) -> Vector2 {
        static ENGINE: EngineFunction = EngineFunction::new("TileMap", "Cell", false);
        ENGINE.call::<One<_>>(&[&entity, &point]).0
    }
    /// a solid tile is there
    #[track_caller]
    pub fn Solid(entity: Entity, x: impl Integer, y: impl Integer) -> bool {
        static ENGINE: EngineFunction = EngineFunction::new("TileMap", "Solid", false);
        ENGINE.call::<One<_>>(&[&entity, &x, &y]).0
    }
}

// with component: Timeline
impl Timeline {
    /// Starts the entity's timeline from its beginning (restart) or from where it is paused. False if it has none.
    #[track_caller]
    pub fn Play(entity: Entity, restart: bool) -> bool {
        static ENGINE: EngineFunction = EngineFunction::new("Timeline", "Play", false);
        ENGINE.call::<One<_>>(&[&entity, &restart]).0
    }
    #[track_caller]
    pub fn Pause(entity: Entity) -> bool {
        static ENGINE: EngineFunction = EngineFunction::new("Timeline", "Pause", false);
        ENGINE.call::<One<_>>(&[&entity]).0
    }
    /// Stops it and goes back to the start (what it changed goes back too, if its Timeline says restore)
    #[track_caller]
    pub fn Stop(entity: Entity) -> bool {
        static ENGINE: EngineFunction = EngineFunction::new("Timeline", "Stop", false);
        ENGINE.call::<One<_>>(&[&entity]).0
    }
    /// Jumps to a time: the world is set to it next update, with no events or sounds on the way
    #[track_caller]
    pub fn Seek(entity: Entity, seconds: impl Number) -> bool {
        static ENGINE: EngineFunction = EngineFunction::new("Timeline", "Seek", false);
        ENGINE.call::<One<_>>(&[&entity, &seconds]).0
    }
    #[track_caller]
    pub fn IsPlaying(entity: Entity) -> bool {
        static ENGINE: EngineFunction = EngineFunction::new("Timeline", "IsPlaying", false);
        ENGINE.call::<One<_>>(&[&entity]).0
    }
    /// played to its end (not looping)
    #[track_caller]
    pub fn Finished(entity: Entity) -> bool {
        static ENGINE: EngineFunction = EngineFunction::new("Timeline", "Finished", false);
        ENGINE.call::<One<_>>(&[&entity]).0
    }
    #[track_caller]
    pub fn Time(entity: Entity) -> f64 {
        static ENGINE: EngineFunction = EngineFunction::new("Timeline", "Time", false);
        ENGINE.call::<One<_>>(&[&entity]).0
    }
}

pub struct VoxelWorld;
impl VoxelWorld {
    /// Density at a point (positive solid, negative air; about 1 per metre below a surface) and its material.
    #[track_caller]
    pub fn GetDensity(entity: Entity, x: impl Number, y: impl Number, z: impl Number) -> f64 {
        static ENGINE: EngineFunction = EngineFunction::new("VoxelWorld", "GetDensity", false);
        ENGINE.call::<One<_>>(&[&entity, &x, &y, &z]).0
    }
    #[track_caller]
    pub fn GetMaterial(entity: Entity, x: impl Number, y: impl Number, z: impl Number) -> i64 {
        static ENGINE: EngineFunction = EngineFunction::new("VoxelWorld", "GetMaterial", false);
        ENGINE.call::<One<_>>(&[&entity, &x, &y, &z]).0
    }
    /// true when the point is inside solid ground
    #[track_caller]
    pub fn IsSolid(entity: Entity, x: impl Number, y: impl Number, z: impl Number) -> bool {
        static ENGINE: EngineFunction = EngineFunction::new("VoxelWorld", "IsSolid", false);
        ENGINE.call::<One<_>>(&[&entity, &x, &y, &z]).0
    }
    /// Sets one voxel (whole metres) to a density and material. false only if the world's edit list is full.
    #[track_caller]
    pub fn SetVoxel(entity: Entity, x: impl Integer, y: impl Integer, z: impl Integer, density: impl Number, material: impl Integer) -> bool {
        static ENGINE: EngineFunction = EngineFunction::new("VoxelWorld", "SetVoxel", false);
        ENGINE.call::<One<_>>(&[&entity, &x, &y, &z, &density, &material]).0
    }
    /// A round brush: dig removes ground within radius metres of the point; build adds the material there. Both return how many voxels changed.
    #[track_caller]
    pub fn Dig(entity: Entity, x: impl Number, y: impl Number, z: impl Number, radius: impl Number) -> i64 {
        static ENGINE: EngineFunction = EngineFunction::new("VoxelWorld", "Dig", false);
        ENGINE.call::<One<_>>(&[&entity, &x, &y, &z, &radius]).0
    }
    #[track_caller]
    pub fn Build(entity: Entity, x: impl Number, y: impl Number, z: impl Number, radius: impl Number, material: impl Integer) -> i64 {
        static ENGINE: EngineFunction = EngineFunction::new("VoxelWorld", "Build", false);
        ENGINE.call::<One<_>>(&[&entity, &x, &y, &z, &radius, &material]).0
    }
    /// The first ground along a ray: true with the point where it enters in 'hit'.
    #[track_caller]
    pub fn Raycast(entity: Entity, origin: Vector3, direction: Vector3, max_distance: impl Number) -> (bool, Vector3) {
        static ENGINE: EngineFunction = EngineFunction::new("VoxelWorld", "Raycast", false);
        ENGINE.call(&[&entity, &origin, &direction, &max_distance])
    }
    #[track_caller]
    pub fn SaveEdits(entity: Entity) -> bool {
        static ENGINE: EngineFunction = EngineFunction::new("VoxelWorld", "SaveEdits", false);
        ENGINE.call::<One<_>>(&[&entity]).0
    }
}

// with component: Water
impl Water {
    /// The surface height of the highest water over (x, z), or WATER_NONE. Needs Scene_UpdateTransforms (it reads WorldTransform).
    #[track_caller]
    pub fn LevelAt(x: impl Number, z: impl Number) -> f64 {
        static ENGINE: EngineFunction = EngineFunction::new("Water", "LevelAt", false);
        ENGINE.call::<One<_>>(&[&x, &z]).0
    }
    /// Whether the point is below the surface of some water (inside its sheet).
    #[track_caller]
    pub fn Contains(p: Vector3) -> bool {
        static ENGINE: EngineFunction = EngineFunction::new("Water", "Contains", false);
        ENGINE.call::<One<_>>(&[&p]).0
    }
    /// The height of the surface with its waves at this moment (LevelAt is without them), or WATER_NONE: for things that float.
    #[track_caller]
    pub fn WaveAt(x: impl Number, z: impl Number) -> f64 {
        static ENGINE: EngineFunction = EngineFunction::new("Water", "WaveAt", false);
        ENGINE.call::<One<_>>(&[&x, &z]).0
    }
    /// How far below the surface the point is (0 when it is not in water).
    #[track_caller]
    pub fn Depth(p: Vector3) -> f64 {
        static ENGINE: EngineFunction = EngineFunction::new("Water", "Depth", false);
        ENGINE.call::<One<_>>(&[&p]).0
    }
}

pub struct Wind;
impl Wind {
    /// direction times strength now, gusts included: for smoke, flags and sails of the game's own
    #[track_caller]
    pub fn At(position: Vector3) -> Vector3 {
        static ENGINE: EngineFunction = EngineFunction::new("Wind", "At", false);
        ENGINE.call::<One<_>>(&[&position]).0
    }
}

pub struct WorldCells;
impl WorldCells {
    /// Loads every cell around the focus now, without waiting for the worker threads: for a start, or after a jump across the map. The game does it by itself at the start of a level.
    #[track_caller]
    pub fn LoadNow() {
        static ENGINE: EngineFunction = EngineFunction::new("WorldCells", "LoadNow", false);
        ENGINE.call::<One<()>>(&[]).0
    }
    /// Are all the cells that cover this point loaded? (a and b are x and z, or x and y in an XY world). True when the scene has no WorldCells.
    #[track_caller]
    pub fn IsLoaded(a: impl Number, b: impl Number) -> bool {
        static ENGINE: EngineFunction = EngineFunction::new("WorldCells", "IsLoaded", false);
        ENGINE.call::<One<_>>(&[&a, &b]).0
    }
    /// How many cells are loaded, and how many are still being read or made.
    #[track_caller]
    pub fn Loaded() -> i64 {
        static ENGINE: EngineFunction = EngineFunction::new("WorldCells", "Loaded", false);
        ENGINE.call::<One<_>>(&[]).0
    }
    #[track_caller]
    pub fn Pending() -> i64 {
        static ENGINE: EngineFunction = EngineFunction::new("WorldCells", "Pending", false);
        ENGINE.call::<One<_>>(&[]).0
    }
    /// The root entity of the cell at a point (ENTITY_NULL if it is not loaded): put things there to keep them with the cell.
    #[track_caller]
    pub fn RootAt(a: impl Number, b: impl Number) -> Option<Entity> {
        static ENGINE: EngineFunction = EngineFunction::new("WorldCells", "RootAt", false);
        ENGINE.call::<One<_>>(&[&a, &b]).0
    }
    /// Everything that changed in every cell, as text (empty when nothing did). Loaded cells are compared now. The text is valid until the next call.
    #[track_caller]
    pub fn State() -> String {
        static ENGINE: EngineFunction = EngineFunction::new("WorldCells", "State", false);
        ENGINE.call::<One<_>>(&[]).0
    }
    /// Puts the changes back (as WorldCells_State gave them): cells that are loaded are made again with them.
    #[track_caller]
    pub fn Restore(state: impl Str) -> bool {
        static ENGINE: EngineFunction = EngineFunction::new("WorldCells", "Restore", false);
        ENGINE.call::<One<_>>(&[&state]).0
    }
    /// Forgets what changed in the cells, for a new game.
    #[track_caller]
    pub fn Forget() {
        static ENGINE: EngineFunction = EngineFunction::new("WorldCells", "Forget", false);
        ENGINE.call::<One<()>>(&[]).0
    }
    /// Cuts a scene file into cells: each top-level entity (with everything under it) goes into the cell its position is in (entities for the whole scene, such as the camera and lights, are left out; see WorldCells_CutScene). Writes <folder>/c<x>_<z>.scene for every cell that gets something, and returns how many (-1 on an error). Paths are in the project. axis: 0 for x and z, 1 for x and y.
    #[track_caller]
    pub fn Split(scene: impl Str, folder: impl Str, cell_size: impl Number, axis: impl Integer) -> i64 {
        static ENGINE: EngineFunction = EngineFunction::new("WorldCells", "Split", false);
        ENGINE.call::<One<_>>(&[&scene, &folder, &cell_size, &axis]).0
    }
}

pub struct Path;
impl Path {
    /// the cells to walk and what they cost
    #[track_caller]
    pub fn find(from_x: impl Integer, from_y: impl Integer, to_x: impl Integer, to_y: impl Integer, options: impl Into<Option<PathOptions>>) -> (Option<Vec<Value>>, Option<f64>) {
        static ENGINE: EngineFunction = EngineFunction::new("Path", "find", false);
        ENGINE.call(&[&from_x, &from_y, &to_x, &to_y, &Into::<Option<PathOptions>>::into(options)])
    }
    /// cheapest first
    #[track_caller]
    pub fn reachable(x: impl Integer, y: impl Integer, budget: impl Number, options: impl Into<Option<PathOptions>>) -> Vec<Value> {
        static ENGINE: EngineFunction = EngineFunction::new("Path", "reachable", false);
        ENGINE.call::<One<_>>(&[&x, &y, &budget, &Into::<Option<PathOptions>>::into(options)]).0
    }
    #[track_caller]
    pub fn distance(from_x: impl Integer, from_y: impl Integer, to_x: impl Integer, to_y: impl Integer, options: impl Into<Option<PathOptions>>) -> Option<f64> {
        static ENGINE: EngineFunction = EngineFunction::new("Path", "distance", false);
        ENGINE.call::<One<_>>(&[&from_x, &from_y, &to_x, &to_y, &Into::<Option<PathOptions>>::into(options)]).0
    }
}

#[derive(Clone, Debug, Default, PartialEq)]
pub struct PathOptions {
    pub floor: Option<i64>,
    pub diagonals: Option<bool>,
    /// `function(x: integer, y: integer): boolean`
    pub walkable: Option<Function>,
    /// `function(x: integer, y: integer): number`
    pub cost: Option<Function>,
    /// `function(x: integer, y: integer): boolean`
    pub blocked: Option<Function>,
    /// stop next to the goal
    pub adjacent: Option<bool>,
    pub max_cost: Option<f64>,
    pub max_nodes: Option<i64>,
}
impl Give for PathOptions {
    fn put(&self, r: &mut Row) {
        r.start();
        r.field("floor", &self.floor);
        r.field("diagonals", &self.diagonals);
        r.field("walkable", &self.walkable);
        r.field("cost", &self.cost);
        r.field("blocked", &self.blocked);
        r.field("adjacent", &self.adjacent);
        r.field("max_cost", &self.max_cost);
        r.field("max_nodes", &self.max_nodes);
        r.end();
    }
}
impl Take for PathOptions {
    fn take(v: &RawValue) -> Self {
        let mut to = Self::default();
        each_field(v, |name, item| match name {
            "floor" => to.floor = Take::take(item),
            "diagonals" => to.diagonals = Take::take(item),
            "walkable" => to.walkable = Take::take(item),
            "cost" => to.cost = Take::take(item),
            "blocked" => to.blocked = Take::take(item),
            "adjacent" => to.adjacent = Take::take(item),
            "max_cost" => to.max_cost = Take::take(item),
            "max_nodes" => to.max_nodes = Take::take(item),
            _ => {}
        });
        to
    }
}

pub struct AI;
impl AI {
    /// { start, states = { name = { enter, think, exit } } }; states are given the brain
    #[track_caller]
    pub fn define(name: impl Str, behaviour: impl Into<Value>) {
        static ENGINE: EngineFunction = EngineFunction::new("AI", "define", false);
        ENGINE.call::<One<()>>(&[&name, &Into::<Value>::into(behaviour)]).0
    }
    /// "hunter", "patrol", "flee" and "ranged" are built in
    ///
    /// `behaviour`: `string | table`
    #[track_caller]
    pub fn attach(entity: Entity, behaviour: impl Into<Value>, settings: impl Into<Value>) -> Brain {
        static ENGINE: EngineFunction = EngineFunction::new("AI", "attach", false);
        ENGINE.call::<One<_>>(&[&entity, &Into::<Value>::into(behaviour), &Into::<Value>::into(settings)]).0
    }
    #[track_caller]
    pub fn detach(entity: Entity) {
        static ENGINE: EngineFunction = EngineFunction::new("AI", "detach", false);
        ENGINE.call::<One<()>>(&[&entity]).0
    }
    #[track_caller]
    pub fn brain(entity: Entity) -> Option<Brain> {
        static ENGINE: EngineFunction = EngineFunction::new("AI", "brain", false);
        ENGINE.call::<One<_>>(&[&entity]).0
    }
    /// a brain's entity stands on that cell
    #[track_caller]
    pub fn occupied(x: impl Integer, y: impl Integer) -> Value {
        static ENGINE: EngineFunction = EngineFunction::new("AI", "occupied", false);
        ENGINE.call::<One<_>>(&[&x, &y]).0
    }
    /// turn mode: every brain thinks once
    #[track_caller]
    pub fn take_turns() {
        static ENGINE: EngineFunction = EngineFunction::new("AI", "take_turns", false);
        ENGINE.call::<One<()>>(&[]).0
    }
}

#[derive(Clone, Debug, Default, PartialEq)]
pub struct Brain(pub Object);
impl std::ops::Deref for Brain { type Target = Object; fn deref(&self) -> &Object { &self.0 } }
impl Give for Brain { fn put(&self, r: &mut Row) { self.0.put(r) } }
impl Take for Brain { fn take(v: &RawValue) -> Self { Brain(Take::take(v)) } }
impl From<Brain> for Value { fn from(v: Brain) -> Value { v.0.into() } }
impl Brain {
    #[track_caller]
    pub fn entity(&self) -> Entity { get_field(&self.0, &text_key("entity")) }
    #[track_caller]
    pub fn set_entity(&self, value: Entity) { set(&self.0, &text_key("entity"), &value) }
    #[track_caller]
    pub fn state(&self) -> String { get_field(&self.0, &text_key("state")) }
    /// the settings given to AI.attach
    #[track_caller]
    pub fn cfg(&self) -> Value { get_field(&self.0, &text_key("cfg")) }
    #[track_caller]
    pub fn set_cfg(&self, value: impl Into<Value>) { set(&self.0, &text_key("cfg"), &Into::<Value>::into(value)) }
    /// yours to keep things in
    #[track_caller]
    pub fn mem(&self) -> Value { get_field(&self.0, &text_key("mem")) }
    #[track_caller]
    pub fn set_mem(&self, value: impl Into<Value>) { set(&self.0, &text_key("mem"), &Into::<Value>::into(value)) }
    #[track_caller]
    pub fn cell(&self) -> (i64, i64, i64) {
        static ENGINE: EngineFunction = EngineFunction::new("Brain", "cell", false);
        ENGINE.call_on(&self.0, &[])
    }
    #[track_caller]
    pub fn set_state(&self, name: impl Str) {
        static ENGINE: EngineFunction = EngineFunction::new("Brain", "set_state", false);
        ENGINE.call_on::<One<()>>(&self.0, &[&name]).0
    }
    #[track_caller]
    pub fn sees(&self, other: Entity, range: impl MaybeNumber) -> bool {
        static ENGINE: EngineFunction = EngineFunction::new("Brain", "sees", false);
        ENGINE.call_on::<One<_>>(&self.0, &[&other, &range]).0
    }
    /// in cells
    #[track_caller]
    pub fn distance_to(&self, other: Entity) -> f64 {
        static ENGINE: EngineFunction = EngineFunction::new("Brain", "distance_to", false);
        ENGINE.call_on::<One<_>>(&self.0, &[&other]).0
    }
    #[track_caller]
    pub fn path_to(&self, x: impl Integer, y: impl Integer, options: impl Into<Option<PathOptions>>) -> (Option<Vec<Value>>, Option<f64>) {
        static ENGINE: EngineFunction = EngineFunction::new("Brain", "path_to", false);
        ENGINE.call_on(&self.0, &[&x, &y, &Into::<Option<PathOptions>>::into(options)])
    }
    #[track_caller]
    pub fn r#move(&self, path: impl Into<Value>) -> bool {
        static ENGINE: EngineFunction = EngineFunction::new("Brain", "move", false);
        ENGINE.call_on::<One<_>>(&self.0, &[&Into::<Value>::into(path)]).0
    }
    #[track_caller]
    pub fn walking(&self) -> bool {
        static ENGINE: EngineFunction = EngineFunction::new("Brain", "walking", false);
        ENGINE.call_on::<One<_>>(&self.0, &[]).0
    }
    #[track_caller]
    pub fn wander(&self, radius: impl MaybeInteger) -> bool {
        static ENGINE: EngineFunction = EngineFunction::new("Brain", "wander", false);
        ENGINE.call_on::<One<_>>(&self.0, &[&radius]).0
    }
}

pub struct Content;
impl Content {
    #[track_caller]
    pub fn kind(kind: impl Str, spec: &ContentKind) {
        static ENGINE: EngineFunction = EngineFunction::new("Content", "kind", false);
        ENGINE.call::<One<()>>(&[&kind, &spec]).0
    }
    #[track_caller]
    pub fn define(kind: impl Str, id: impl Str, definition: impl Into<Value>) -> bool {
        static ENGINE: EngineFunction = EngineFunction::new("Content", "define", false);
        ENGINE.call::<One<_>>(&[&kind, &id, &Into::<Value>::into(definition)]).0
    }
    /// a .json or .lua file of definitions; returns how many
    #[track_caller]
    pub fn load(path: impl Str) -> Option<i64> {
        static ENGINE: EngineFunction = EngineFunction::new("Content", "load", false);
        ENGINE.call::<One<_>>(&[&path]).0
    }
    /// every file again
    #[track_caller]
    pub fn reload() {
        static ENGINE: EngineFunction = EngineFunction::new("Content", "reload", false);
        ENGINE.call::<One<()>>(&[]).0
    }
    #[track_caller]
    pub fn has(kind: impl Str, id: impl Str) -> bool {
        static ENGINE: EngineFunction = EngineFunction::new("Content", "has", false);
        ENGINE.call::<One<_>>(&[&kind, &id]).0
    }
    /// shared: do not change it (Content.copy)
    #[track_caller]
    pub fn get(kind: impl Str, id: impl Str) -> Value {
        static ENGINE: EngineFunction = EngineFunction::new("Content", "get", false);
        ENGINE.call::<One<_>>(&[&kind, &id]).0
    }
    #[track_caller]
    pub fn copy(kind: impl Str, id: impl Str) -> Value {
        static ENGINE: EngineFunction = EngineFunction::new("Content", "copy", false);
        ENGINE.call::<One<_>>(&[&kind, &id]).0
    }
    #[track_caller]
    pub fn ids(kind: impl Str) -> Vec<String> {
        static ENGINE: EngineFunction = EngineFunction::new("Content", "ids", false);
        ENGINE.call::<One<_>>(&[&kind]).0
    }
    #[track_caller]
    pub fn kinds() -> Vec<String> {
        static ENGINE: EngineFunction = EngineFunction::new("Content", "kinds", false);
        ENGINE.call::<One<_>>(&[]).0
    }
    #[track_caller]
    pub fn spawn(kind: impl Str, id: impl Str, position: impl Into<Option<Vector3>>, parent: impl Into<Option<Entity>>) -> Option<Entity> {
        static ENGINE: EngineFunction = EngineFunction::new("Content", "spawn", false);
        ENGINE.call::<One<_>>(&[&kind, &id, &Into::<Option<Vector3>>::into(position), &Into::<Option<Entity>>::into(parent)]).0
    }
    /// the kind, id and definition an entity was made from
    #[track_caller]
    pub fn of(entity: Entity) -> (Option<String>, Option<String>, Value) {
        static ENGINE: EngineFunction = EngineFunction::new("Content", "of", false);
        ENGINE.call(&[&entity])
    }
    #[track_caller]
    pub fn entities(kind: impl MaybeStr, id: impl MaybeStr) -> Vec<Entity> {
        static ENGINE: EngineFunction = EngineFunction::new("Content", "entities", false);
        ENGINE.call::<One<_>>(&[&kind, &id]).0
    }
    #[track_caller]
    pub fn find(kind: impl MaybeStr, id: impl MaybeStr) -> Option<Entity> {
        static ENGINE: EngineFunction = EngineFunction::new("Content", "find", false);
        ENGINE.call::<One<_>>(&[&kind, &id]).0
    }
    /// a table that belongs to the entity and is saved with it
    #[track_caller]
    pub fn data(entity: Entity) -> Object {
        static ENGINE: EngineFunction = EngineFunction::new("Content", "data", true);
        ENGINE.call::<One<_>>(&[&entity]).0
    }
    /// gives new ContentRef entities their definitions now; the engine does it every frame
    #[track_caller]
    pub fn apply_pending() {
        static ENGINE: EngineFunction = EngineFunction::new("Content", "apply_pending", false);
        ENGINE.call::<One<()>>(&[]).0
    }
    /// what a level remembers of its content; no level: all of them
    #[track_caller]
    pub fn forget(level: impl MaybeStr) {
        static ENGINE: EngineFunction = EngineFunction::new("Content", "forget", false);
        ENGINE.call::<One<()>>(&[&level]).0
    }
}

#[derive(Clone, Debug, Default, PartialEq)]
pub struct ContentKind {
    pub defaults: Value,
    pub required: Option<Vec<String>>,
}
impl Give for ContentKind {
    fn put(&self, r: &mut Row) {
        r.start();
        r.field("defaults", &self.defaults);
        r.field("required", &self.required);
        r.end();
    }
}
impl Take for ContentKind {
    fn take(v: &RawValue) -> Self {
        let mut to = Self::default();
        each_field(v, |name, item| match name {
            "defaults" => to.defaults = Take::take(item),
            "required" => to.required = Take::take(item),
            _ => {}
        });
        to
    }
}

/// repeatable random numbers: the same seed gives the same ones everywhere
pub struct Random;
impl Random {
    /// no seed: from the time; returns the one used
    #[track_caller]
    pub fn seed(seed: impl MaybeInteger) -> i64 {
        static ENGINE: EngineFunction = EngineFunction::new("Random", "seed", false);
        ENGINE.call::<One<_>>(&[&seed]).0
    }
    /// low to high; with one number, 1 to it
    #[track_caller]
    pub fn int(low: impl Integer, high: impl MaybeInteger) -> i64 {
        static ENGINE: EngineFunction = EngineFunction::new("Random", "int", false);
        ENGINE.call::<One<_>>(&[&low, &high]).0
    }
    /// 0 to 1; with one number, 0 to it
    #[track_caller]
    pub fn float(low: impl MaybeNumber, high: impl MaybeNumber) -> f64 {
        static ENGINE: EngineFunction = EngineFunction::new("Random", "float", false);
        ENGINE.call::<One<_>>(&[&low, &high]).0
    }
    /// true that often (0 to 1)
    #[track_caller]
    pub fn chance(probability: impl Number) -> bool {
        static ENGINE: EngineFunction = EngineFunction::new("Random", "chance", false);
        ENGINE.call::<One<_>>(&[&probability]).0
    }
    /// dice: roll(2, 6, 1) is 2d6+1
    #[track_caller]
    pub fn roll(count: impl Integer, sides: impl Integer, bonus: impl MaybeInteger) -> i64 {
        static ENGINE: EngineFunction = EngineFunction::new("Random", "roll", false);
        ENGINE.call::<One<_>>(&[&count, &sides, &bonus]).0
    }
    #[track_caller]
    pub fn pick(list: &[Value]) -> Value {
        static ENGINE: EngineFunction = EngineFunction::new("Random", "pick", false);
        ENGINE.call::<One<_>>(&[&list]).0
    }
    /// the array, shuffled; Lua's own table is changed in place
    #[track_caller]
    pub fn shuffle(list: &[Value]) -> Vec<Value> {
        static ENGINE: EngineFunction = EngineFunction::new("Random", "shuffle", false);
        ENGINE.call::<One<_>>(&[&list]).0
    }
    #[track_caller]
    pub fn state() -> Vec<i64> {
        static ENGINE: EngineFunction = EngineFunction::new("Random", "state", false);
        ENGINE.call::<One<_>>(&[]).0
    }
    #[track_caller]
    pub fn set_state(state: &[i64]) {
        static ENGINE: EngineFunction = EngineFunction::new("Random", "set_state", false);
        ENGINE.call::<One<()>>(&[&state]).0
    }
    /// another stream, apart from the main one
    #[track_caller]
    pub fn new(seed: impl MaybeInteger) -> RandomStream {
        static ENGINE: EngineFunction = EngineFunction::new("Random", "new", false);
        ENGINE.call::<One<_>>(&[&seed]).0
    }
}

#[derive(Clone, Debug, Default, PartialEq)]
pub struct RandomStream(pub Object);
impl std::ops::Deref for RandomStream { type Target = Object; fn deref(&self) -> &Object { &self.0 } }
impl Give for RandomStream { fn put(&self, r: &mut Row) { self.0.put(r) } }
impl Take for RandomStream { fn take(v: &RawValue) -> Self { RandomStream(Take::take(v)) } }
impl From<RandomStream> for Value { fn from(v: RandomStream) -> Value { v.0.into() } }
impl RandomStream {
    #[track_caller]
    pub fn seed(&self, seed: impl MaybeInteger) -> i64 {
        static ENGINE: EngineFunction = EngineFunction::new("RandomStream", "seed", false);
        ENGINE.call_on::<One<_>>(&self.0, &[&seed]).0
    }
    #[track_caller]
    pub fn int(&self, low: impl Integer, high: impl MaybeInteger) -> i64 {
        static ENGINE: EngineFunction = EngineFunction::new("RandomStream", "int", false);
        ENGINE.call_on::<One<_>>(&self.0, &[&low, &high]).0
    }
    #[track_caller]
    pub fn float(&self, low: impl MaybeNumber, high: impl MaybeNumber) -> f64 {
        static ENGINE: EngineFunction = EngineFunction::new("RandomStream", "float", false);
        ENGINE.call_on::<One<_>>(&self.0, &[&low, &high]).0
    }
    #[track_caller]
    pub fn chance(&self, probability: impl Number) -> bool {
        static ENGINE: EngineFunction = EngineFunction::new("RandomStream", "chance", false);
        ENGINE.call_on::<One<_>>(&self.0, &[&probability]).0
    }
    #[track_caller]
    pub fn roll(&self, count: impl Integer, sides: impl Integer, bonus: impl MaybeInteger) -> i64 {
        static ENGINE: EngineFunction = EngineFunction::new("RandomStream", "roll", false);
        ENGINE.call_on::<One<_>>(&self.0, &[&count, &sides, &bonus]).0
    }
    #[track_caller]
    pub fn pick(&self, list: &[Value]) -> Value {
        static ENGINE: EngineFunction = EngineFunction::new("RandomStream", "pick", false);
        ENGINE.call_on::<One<_>>(&self.0, &[&list]).0
    }
    #[track_caller]
    pub fn shuffle(&self, list: &[Value]) -> Vec<Value> {
        static ENGINE: EngineFunction = EngineFunction::new("RandomStream", "shuffle", false);
        ENGINE.call_on::<One<_>>(&self.0, &[&list]).0
    }
    #[track_caller]
    pub fn state(&self) -> Vec<i64> {
        static ENGINE: EngineFunction = EngineFunction::new("RandomStream", "state", false);
        ENGINE.call_on::<One<_>>(&self.0, &[]).0
    }
    #[track_caller]
    pub fn set_state(&self, state: &[i64]) {
        static ENGINE: EngineFunction = EngineFunction::new("RandomStream", "set_state", false);
        ENGINE.call_on::<One<()>>(&self.0, &[&state]).0
    }
}

/// a bus for game events; "door.*" and "*" match many names
pub struct Events;
impl Events {
    /// returns a handle for Events.off; with an owner it goes when that entity dies
    ///
    /// `handler`: `function(...: any)`
    #[track_caller]
    pub fn on<A1>(name: impl Str, handler: impl IntoFunction<A1>, owner: impl Into<Option<Entity>>) -> i64 {
        static ENGINE: EngineFunction = EngineFunction::new("Events", "on", false);
        ENGINE.call::<One<_>>(&[&name, &handler.into_function(), &Into::<Option<Entity>>::into(owner)]).0
    }
    /// `handler`: `function(...: any)`
    #[track_caller]
    pub fn once<A1>(name: impl Str, handler: impl IntoFunction<A1>, owner: impl Into<Option<Entity>>) -> i64 {
        static ENGINE: EngineFunction = EngineFunction::new("Events", "once", false);
        ENGINE.call::<One<_>>(&[&name, &handler.into_function(), &Into::<Option<Entity>>::into(owner)]).0
    }
    #[track_caller]
    pub fn off(handle: impl Integer) -> bool {
        static ENGINE: EngineFunction = EngineFunction::new("Events", "off", false);
        ENGINE.call::<One<_>>(&[&handle]).0
    }
    /// calls the handlers now; returns how many ran
    #[track_caller]
    pub fn emit(name: impl Str, values: impl IntoArguments) -> i64 {
        static ENGINE: EngineFunction = EngineFunction::new("Events", "emit", false);
        ENGINE.call::<One<_>>(&[&name, &Spread(values.into_arguments())]).0
    }
    /// the same at the start of the next frame
    #[track_caller]
    pub fn post(name: impl Str, values: impl IntoArguments) {
        static ENGINE: EngineFunction = EngineFunction::new("Events", "post", false);
        ENGINE.call::<One<()>>(&[&name, &Spread(values.into_arguments())]).0
    }
    #[track_caller]
    pub fn count(name: impl MaybeStr) -> i64 {
        static ENGINE: EngineFunction = EngineFunction::new("Events", "count", false);
        ENGINE.call::<One<_>>(&[&name]).0
    }
    #[track_caller]
    pub fn clear(name: impl MaybeStr) {
        static ENGINE: EngineFunction = EngineFunction::new("Events", "clear", false);
        ENGINE.call::<One<()>>(&[&name]).0
    }
}

// with component: Stats
impl Stats {
    /// `base`: `number | StatDefinition`
    #[track_caller]
    pub fn define(entity: Entity, name: impl Str, base: impl Into<Value>) -> f64 {
        static ENGINE: EngineFunction = EngineFunction::new("Stats", "define", false);
        ENGINE.call::<One<_>>(&[&entity, &name, &Into::<Value>::into(base)]).0
    }
    #[track_caller]
    pub fn get(entity: Entity, name: impl Str, default: impl MaybeNumber) -> Option<f64> {
        static ENGINE: EngineFunction = EngineFunction::new("Stats", "get", false);
        ENGINE.call::<One<_>>(&[&entity, &name, &default]).0
    }
    #[track_caller]
    pub fn base(entity: Entity, name: impl Str) -> f64 {
        static ENGINE: EngineFunction = EngineFunction::new("Stats", "base", false);
        ENGINE.call::<One<_>>(&[&entity, &name]).0
    }
    #[track_caller]
    pub fn has(entity: Entity, name: impl Str) -> bool {
        static ENGINE: EngineFunction = EngineFunction::new("Stats", "has", false);
        ENGINE.call::<One<_>>(&[&entity, &name]).0
    }
    #[track_caller]
    pub fn list(entity: Entity) -> Vec<String> {
        static ENGINE: EngineFunction = EngineFunction::new("Stats", "list", false);
        ENGINE.call::<One<_>>(&[&entity]).0
    }
    /// returns the new value
    #[track_caller]
    pub fn set_base(entity: Entity, name: impl Str, value: impl Number) -> f64 {
        static ENGINE: EngineFunction = EngineFunction::new("Stats", "set_base", false);
        ENGINE.call::<One<_>>(&[&entity, &name, &value]).0
    }
    /// adds to the base; returns the new value
    #[track_caller]
    pub fn change(entity: Entity, name: impl Str, delta: impl Number) -> f64 {
        static ENGINE: EngineFunction = EngineFunction::new("Stats", "change", false);
        ENGINE.call::<One<_>>(&[&entity, &name, &delta]).0
    }
    /// `kind`: `"flat" | "percent" | "mult" | "set"`
    #[track_caller]
    pub fn add_modifier(entity: Entity, name: impl Str, kind: impl Str, value: impl Number, options: impl Into<Option<ModifierOptions>>) -> i64 {
        static ENGINE: EngineFunction = EngineFunction::new("Stats", "add_modifier", false);
        ENGINE.call::<One<_>>(&[&entity, &name, &kind, &value, &Into::<Option<ModifierOptions>>::into(options)]).0
    }
    #[track_caller]
    pub fn remove_modifier(entity: Entity, id: impl Integer) -> bool {
        static ENGINE: EngineFunction = EngineFunction::new("Stats", "remove_modifier", false);
        ENGINE.call::<One<_>>(&[&entity, &id]).0
    }
    /// returns how many went
    #[track_caller]
    pub fn remove_source(entity: Entity, source: impl Str) -> i64 {
        static ENGINE: EngineFunction = EngineFunction::new("Stats", "remove_source", false);
        ENGINE.call::<One<_>>(&[&entity, &source]).0
    }
    #[track_caller]
    pub fn modifiers(entity: Entity, name: impl MaybeStr) -> Vec<StatModifier> {
        static ENGINE: EngineFunction = EngineFunction::new("Stats", "modifiers", false);
        ENGINE.call::<One<_>>(&[&entity, &name]).0
    }
    /// for save files
    #[track_caller]
    pub fn dump(entity: Entity) -> Value {
        static ENGINE: EngineFunction = EngineFunction::new("Stats", "dump", false);
        ENGINE.call::<One<_>>(&[&entity]).0
    }
    #[track_caller]
    pub fn restore(entity: Entity, data: impl Into<Value>) {
        static ENGINE: EngineFunction = EngineFunction::new("Stats", "restore", false);
        ENGINE.call::<One<()>>(&[&entity, &Into::<Value>::into(data)]).0
    }
}

#[derive(Clone, Debug, Default, PartialEq)]
pub struct StatDefinition {
    pub base: Option<f64>,
    pub min: Option<f64>,
    pub max: Option<f64>,
    /// another stat whose value is the most this one can be
    pub max_stat: Option<String>,
}
impl Give for StatDefinition {
    fn put(&self, r: &mut Row) {
        r.start();
        r.field("base", &self.base);
        r.field("min", &self.min);
        r.field("max", &self.max);
        r.field("max_stat", &self.max_stat);
        r.end();
    }
}
impl Take for StatDefinition {
    fn take(v: &RawValue) -> Self {
        let mut to = Self::default();
        each_field(v, |name, item| match name {
            "base" => to.base = Take::take(item),
            "min" => to.min = Take::take(item),
            "max" => to.max = Take::take(item),
            "max_stat" => to.max_stat = Take::take(item),
            _ => {}
        });
        to
    }
}

#[derive(Clone, Debug, Default, PartialEq)]
pub struct ModifierOptions {
    /// a name to remove it by: "ring"
    pub source: Option<String>,
    /// clock ticks
    pub duration: Option<i64>,
}
impl Give for ModifierOptions {
    fn put(&self, r: &mut Row) {
        r.start();
        r.field("source", &self.source);
        r.field("duration", &self.duration);
        r.end();
    }
}
impl Take for ModifierOptions {
    fn take(v: &RawValue) -> Self {
        let mut to = Self::default();
        each_field(v, |name, item| match name {
            "source" => to.source = Take::take(item),
            "duration" => to.duration = Take::take(item),
            _ => {}
        });
        to
    }
}

#[derive(Clone, Debug, Default, PartialEq)]
pub struct StatModifier {
    pub id: i64,
    pub stat: String,
    pub kind: String,
    pub value: f64,
    pub source: String,
    /// the clock tick it ends at
    pub expires: Option<i64>,
}
impl Give for StatModifier {
    fn put(&self, r: &mut Row) {
        r.start();
        r.field("id", &self.id);
        r.field("stat", &self.stat);
        r.field("kind", &self.kind);
        r.field("value", &self.value);
        r.field("source", &self.source);
        r.field("expires", &self.expires);
        r.end();
    }
}
impl Take for StatModifier {
    fn take(v: &RawValue) -> Self {
        let mut to = Self::default();
        each_field(v, |name, item| match name {
            "id" => to.id = Take::take(item),
            "stat" => to.stat = Take::take(item),
            "kind" => to.kind = Take::take(item),
            "value" => to.value = Take::take(item),
            "source" => to.source = Take::take(item),
            "expires" => to.expires = Take::take(item),
            _ => {}
        });
        to
    }
}

/// game time in ticks, and jobs that run at a tick
pub struct Clock;
impl Clock {
    #[track_caller]
    pub fn now() -> i64 {
        static ENGINE: EngineFunction = EngineFunction::new("Clock", "now", false);
        ENGINE.call::<One<_>>(&[]).0
    }
    /// seconds
    #[track_caller]
    pub fn time() -> f64 {
        static ENGINE: EngineFunction = EngineFunction::new("Clock", "time", false);
        ENGINE.call::<One<_>>(&[]).0
    }
    #[track_caller]
    pub fn ticks(seconds: impl Number) -> i64 {
        static ENGINE: EngineFunction = EngineFunction::new("Clock", "ticks", false);
        ENGINE.call::<One<_>>(&[&seconds]).0
    }
    /// Gives `"realtime" | "turn"`
    #[track_caller]
    pub fn mode() -> String {
        static ENGINE: EngineFunction = EngineFunction::new("Clock", "mode", false);
        ENGINE.call::<One<_>>(&[]).0
    }
    /// turn: time moves only by Clock.advance
    ///
    /// `mode`: `"realtime" | "turn"`
    #[track_caller]
    pub fn set_mode(mode: impl Str) {
        static ENGINE: EngineFunction = EngineFunction::new("Clock", "set_mode", false);
        ENGINE.call::<One<()>>(&[&mode]).0
    }
    /// runs every job due in that span, in order
    #[track_caller]
    pub fn advance(ticks: impl Integer) -> i64 {
        static ENGINE: EngineFunction = EngineFunction::new("Clock", "advance", false);
        ENGINE.call::<One<_>>(&[&ticks]).0
    }
    /// ticks a second
    #[track_caller]
    pub fn rate() -> f64 {
        static ENGINE: EngineFunction = EngineFunction::new("Clock", "rate", false);
        ENGINE.call::<One<_>>(&[]).0
    }
    #[track_caller]
    pub fn set_rate(rate: impl Number) {
        static ENGINE: EngineFunction = EngineFunction::new("Clock", "set_rate", false);
        ENGINE.call::<One<()>>(&[&rate]).0
    }
    #[track_caller]
    pub fn scale() -> f64 {
        static ENGINE: EngineFunction = EngineFunction::new("Clock", "scale", false);
        ENGINE.call::<One<_>>(&[]).0
    }
    #[track_caller]
    pub fn set_scale(scale: impl Number) {
        static ENGINE: EngineFunction = EngineFunction::new("Clock", "set_scale", false);
        ENGINE.call::<One<()>>(&[&scale]).0
    }
    #[track_caller]
    pub fn pause(on: impl Into<Option<bool>>) {
        static ENGINE: EngineFunction = EngineFunction::new("Clock", "pause", false);
        ENGINE.call::<One<()>>(&[&Into::<Option<bool>>::into(on)]).0
    }
    #[track_caller]
    pub fn paused() -> bool {
        static ENGINE: EngineFunction = EngineFunction::new("Clock", "paused", false);
        ENGINE.call::<One<_>>(&[]).0
    }
    /// jobs waiting
    #[track_caller]
    pub fn pending() -> i64 {
        static ENGINE: EngineFunction = EngineFunction::new("Clock", "pending", false);
        ENGINE.call::<One<_>>(&[]).0
    }
    /// a function may return a delay to run again; a string emits that event with (data, tick)
    ///
    /// `job`: `string | function(tick: integer): any`
    #[track_caller]
    pub fn schedule(delay: impl Integer, job: impl Into<Value>, data: impl Into<Value>) -> i64 {
        static ENGINE: EngineFunction = EngineFunction::new("Clock", "schedule", false);
        ENGINE.call::<One<_>>(&[&delay, &Into::<Value>::into(job), &Into::<Value>::into(data)]).0
    }
    /// repeats; returning false stops it, a number changes the period
    ///
    /// `job`: `string | function(tick: integer): any`
    #[track_caller]
    pub fn every(period: impl Integer, job: impl Into<Value>, data: impl Into<Value>) -> i64 {
        static ENGINE: EngineFunction = EngineFunction::new("Clock", "every", false);
        ENGINE.call::<One<_>>(&[&period, &Into::<Value>::into(job), &Into::<Value>::into(data)]).0
    }
    #[track_caller]
    pub fn cancel(id: impl Integer) -> bool {
        static ENGINE: EngineFunction = EngineFunction::new("Clock", "cancel", false);
        ENGINE.call::<One<_>>(&[&id]).0
    }
    /// for save files; jobs that run a function cannot be saved
    #[track_caller]
    pub fn state() -> Value {
        static ENGINE: EngineFunction = EngineFunction::new("Clock", "state", false);
        ENGINE.call::<One<_>>(&[]).0
    }
    #[track_caller]
    pub fn restore(state: impl Into<Value>) {
        static ENGINE: EngineFunction = EngineFunction::new("Clock", "restore", false);
        ENGINE.call::<One<()>>(&[&Into::<Value>::into(state)]).0
    }
}

pub struct Grid;
impl Grid {
    #[track_caller]
    pub fn setup(options: &GridOptions) {
        static ENGINE: EngineFunction = EngineFunction::new("Grid", "setup", false);
        ENGINE.call::<One<()>>(&[&options]).0
    }
    #[track_caller]
    pub fn config() -> GridOptions {
        static ENGINE: EngineFunction = EngineFunction::new("Grid", "config", false);
        ENGINE.call::<One<_>>(&[]).0
    }
    /// the cell's centre
    #[track_caller]
    pub fn to_world(x: impl Integer, y: impl Integer, floor: impl MaybeInteger) -> Vector3 {
        static ENGINE: EngineFunction = EngineFunction::new("Grid", "to_world", false);
        ENGINE.call::<One<_>>(&[&x, &y, &floor]).0
    }
    /// x, y, floor
    #[track_caller]
    pub fn to_cell(position: Vector3) -> (i64, i64, i64) {
        static ENGINE: EngineFunction = EngineFunction::new("Grid", "to_cell", false);
        ENGINE.call(&[&position])
    }
    #[track_caller]
    pub fn set(x: impl Integer, y: impl Integer, tile: impl Str, options: impl Into<Option<TileOptions>>) -> Option<Entity> {
        static ENGINE: EngineFunction = EngineFunction::new("Grid", "set", false);
        ENGINE.call::<One<_>>(&[&x, &y, &tile, &Into::<Option<TileOptions>>::into(options)]).0
    }
    /// the tile's id
    #[track_caller]
    pub fn get(x: impl Integer, y: impl Integer, floor: impl MaybeInteger) -> Option<String> {
        static ENGINE: EngineFunction = EngineFunction::new("Grid", "get", false);
        ENGINE.call::<One<_>>(&[&x, &y, &floor]).0
    }
    #[track_caller]
    pub fn entity(x: impl Integer, y: impl Integer, floor: impl MaybeInteger) -> Option<Entity> {
        static ENGINE: EngineFunction = EngineFunction::new("Grid", "entity", false);
        ENGINE.call::<One<_>>(&[&x, &y, &floor]).0
    }
    #[track_caller]
    pub fn definition(x: impl Integer, y: impl Integer, floor: impl MaybeInteger) -> Value {
        static ENGINE: EngineFunction = EngineFunction::new("Grid", "definition", false);
        ENGINE.call::<One<_>>(&[&x, &y, &floor]).0
    }
    #[track_caller]
    pub fn clear(x: impl Integer, y: impl Integer, floor: impl MaybeInteger) -> bool {
        static ENGINE: EngineFunction = EngineFunction::new("Grid", "clear", false);
        ENGINE.call::<One<_>>(&[&x, &y, &floor]).0
    }
    #[track_caller]
    pub fn clear_all() {
        static ENGINE: EngineFunction = EngineFunction::new("Grid", "clear_all", false);
        ENGINE.call::<One<()>>(&[]).0
    }
    #[track_caller]
    pub fn cells() -> Vec<GridCell> {
        static ENGINE: EngineFunction = EngineFunction::new("Grid", "cells", false);
        ENGINE.call::<One<_>>(&[]).0
    }
    /// x1, y1, x2, y2
    #[track_caller]
    pub fn bounds() -> (Option<i64>, Option<i64>, Option<i64>, Option<i64>) {
        static ENGINE: EngineFunction = EngineFunction::new("Grid", "bounds", false);
        ENGINE.call(&[])
    }
    #[track_caller]
    pub fn fill(x1: impl Integer, y1: impl Integer, x2: impl Integer, y2: impl Integer, tile: impl Str, options: impl Into<Option<TileOptions>>) {
        static ENGINE: EngineFunction = EngineFunction::new("Grid", "fill", false);
        ENGINE.call::<One<()>>(&[&x1, &y1, &x2, &y2, &tile, &Into::<Option<TileOptions>>::into(options)]).0
    }
    /// just the outline
    #[track_caller]
    pub fn r#box(x1: impl Integer, y1: impl Integer, x2: impl Integer, y2: impl Integer, tile: impl Str, options: impl Into<Option<TileOptions>>) {
        static ENGINE: EngineFunction = EngineFunction::new("Grid", "box", false);
        ENGINE.call::<One<()>>(&[&x1, &y1, &x2, &y2, &tile, &Into::<Option<TileOptions>>::into(options)]).0
    }
    #[track_caller]
    pub fn walkable(x: impl Integer, y: impl Integer, floor: impl MaybeInteger) -> bool {
        static ENGINE: EngineFunction = EngineFunction::new("Grid", "walkable", false);
        ENGINE.call::<One<_>>(&[&x, &y, &floor]).0
    }
    /// blocks sight
    #[track_caller]
    pub fn opaque(x: impl Integer, y: impl Integer, floor: impl MaybeInteger) -> bool {
        static ENGINE: EngineFunction = EngineFunction::new("Grid", "opaque", false);
        ENGINE.call::<One<_>>(&[&x, &y, &floor]).0
    }
    /// nothing: not walkable
    #[track_caller]
    pub fn cost(x: impl Integer, y: impl Integer, floor: impl MaybeInteger) -> Option<f64> {
        static ENGINE: EngineFunction = EngineFunction::new("Grid", "cost", false);
        ENGINE.call::<One<_>>(&[&x, &y, &floor]).0
    }
    #[track_caller]
    pub fn neighbors(x: impl Integer, y: impl Integer, diagonals: impl Into<Option<bool>>, only_walkable: impl Into<Option<bool>>, floor: impl MaybeInteger) -> Vec<Value> {
        static ENGINE: EngineFunction = EngineFunction::new("Grid", "neighbors", false);
        ENGINE.call::<One<_>>(&[&x, &y, &Into::<Option<bool>>::into(diagonals), &Into::<Option<bool>>::into(only_walkable), &floor]).0
    }
    #[track_caller]
    pub fn line_of_sight(x0: impl Integer, y0: impl Integer, x1: impl Integer, y1: impl Integer, floor: impl MaybeInteger) -> bool {
        static ENGINE: EngineFunction = EngineFunction::new("Grid", "line_of_sight", false);
        ENGINE.call::<One<_>>(&[&x0, &y0, &x1, &y1, &floor]).0
    }
    /// a map drawn in text, or a file of it
    #[track_caller]
    pub fn load_map(source: impl Str, legend: impl Into<Value>, options: impl Into<Option<TileOptions>>) -> Value {
        static ENGINE: EngineFunction = EngineFunction::new("Grid", "load_map", false);
        ENGINE.call::<One<_>>(&[&source, &Into::<Value>::into(legend), &Into::<Option<TileOptions>>::into(options)]).0
    }
    /// rooms and corridors, or pieces joined door to door; the same seed gives the same layout
    #[track_caller]
    pub fn generate(options: impl Into<Value>) -> Value {
        static ENGINE: EngineFunction = EngineFunction::new("Grid", "generate", false);
        ENGINE.call::<One<_>>(&[&Into::<Value>::into(options)]).0
    }
    /// makes the tile entities of a layout
    #[track_caller]
    pub fn build(layout: impl Into<Value>, tiles: impl Into<Value>, options: impl Into<Option<TileOptions>>) -> i64 {
        static ENGINE: EngineFunction = EngineFunction::new("Grid", "build", false);
        ENGINE.call::<One<_>>(&[&Into::<Value>::into(layout), &Into::<Value>::into(tiles), &Into::<Option<TileOptions>>::into(options)]).0
    }
    /// `piece`: `string | table`
    #[track_caller]
    pub fn stamp(piece: impl Into<Value>, x: impl Integer, y: impl Integer, rotation: impl MaybeInteger, options: impl Into<Option<TileOptions>>) -> Value {
        static ENGINE: EngineFunction = EngineFunction::new("Grid", "stamp", false);
        ENGINE.call::<One<_>>(&[&Into::<Value>::into(piece), &x, &y, &rotation, &Into::<Option<TileOptions>>::into(options)]).0
    }
}

#[derive(Clone, Debug, Default, PartialEq)]
pub struct GridOptions {
    /// metres
    pub cell: Option<f64>,
    pub floor_height: Option<f64>,
    pub origin: Option<Vector3>,
    /// the kind of content tiles are
    pub kind: Option<String>,
}
impl Give for GridOptions {
    fn put(&self, r: &mut Row) {
        r.start();
        r.field("cell", &self.cell);
        r.field("floor_height", &self.floor_height);
        r.field("origin", &self.origin);
        r.field("kind", &self.kind);
        r.end();
    }
}
impl Take for GridOptions {
    fn take(v: &RawValue) -> Self {
        let mut to = Self::default();
        each_field(v, |name, item| match name {
            "cell" => to.cell = Take::take(item),
            "floor_height" => to.floor_height = Take::take(item),
            "origin" => to.origin = Take::take(item),
            "kind" => to.kind = Take::take(item),
            _ => {}
        });
        to
    }
}

#[derive(Clone, Debug, Default, PartialEq)]
pub struct TileOptions {
    pub floor: Option<i64>,
    /// quarter turns
    pub rot: Option<i64>,
}
impl Give for TileOptions {
    fn put(&self, r: &mut Row) {
        r.start();
        r.field("floor", &self.floor);
        r.field("rot", &self.rot);
        r.end();
    }
}
impl Take for TileOptions {
    fn take(v: &RawValue) -> Self {
        let mut to = Self::default();
        each_field(v, |name, item| match name {
            "floor" => to.floor = Take::take(item),
            "rot" => to.rot = Take::take(item),
            _ => {}
        });
        to
    }
}

#[derive(Clone, Debug, Default, PartialEq)]
pub struct GridCell {
    pub x: i64,
    pub y: i64,
    pub floor: i64,
    pub tile: Option<String>,
    pub entity: Entity,
}
impl Give for GridCell {
    fn put(&self, r: &mut Row) {
        r.start();
        r.field("x", &self.x);
        r.field("y", &self.y);
        r.field("floor", &self.floor);
        r.field("tile", &self.tile);
        r.field("entity", &self.entity);
        r.end();
    }
}
impl Take for GridCell {
    fn take(v: &RawValue) -> Self {
        let mut to = Self::default();
        each_field(v, |name, item| match name {
            "x" => to.x = Take::take(item),
            "y" => to.y = Take::take(item),
            "floor" => to.floor = Take::take(item),
            "tile" => to.tile = Take::take(item),
            "entity" => to.entity = Take::take(item),
            _ => {}
        });
        to
    }
}

/// hand-made rooms and corridors in .piece files
pub struct Pieces;
impl Pieces {
    #[track_caller]
    pub fn load(path: impl Str, id: impl MaybeStr) -> Option<String> {
        static ENGINE: EngineFunction = EngineFunction::new("Pieces", "load", false);
        ENGINE.call::<One<_>>(&[&path, &id]).0
    }
    #[track_caller]
    pub fn define(id: impl Str, definition: impl Into<Value>) -> (bool, Option<String>) {
        static ENGINE: EngineFunction = EngineFunction::new("Pieces", "define", false);
        ENGINE.call(&[&id, &Into::<Value>::into(definition)])
    }
    #[track_caller]
    pub fn get(id: impl Str) -> Value {
        static ENGINE: EngineFunction = EngineFunction::new("Pieces", "get", false);
        ENGINE.call::<One<_>>(&[&id]).0
    }
    #[track_caller]
    pub fn has(id: impl Str) -> bool {
        static ENGINE: EngineFunction = EngineFunction::new("Pieces", "has", false);
        ENGINE.call::<One<_>>(&[&id]).0
    }
    #[track_caller]
    pub fn ids(tag: impl MaybeStr) -> Vec<String> {
        static ENGINE: EngineFunction = EngineFunction::new("Pieces", "ids", false);
        ENGINE.call::<One<_>>(&[&tag]).0
    }
    #[track_caller]
    pub fn clear() {
        static ENGINE: EngineFunction = EngineFunction::new("Pieces", "clear", false);
        ENGINE.call::<One<()>>(&[]).0
    }
    /// a piece as it is after quarter turns
    #[track_caller]
    pub fn turned(piece: impl Into<Value>, rotation: impl Integer) -> Value {
        static ENGINE: EngineFunction = EngineFunction::new("Pieces", "turned", false);
        ENGINE.call::<One<_>>(&[&Into::<Value>::into(piece), &rotation]).0
    }
    #[track_caller]
    pub fn generate(options: impl Into<Value>) -> Value {
        static ENGINE: EngineFunction = EngineFunction::new("Pieces", "generate", false);
        ENGINE.call::<One<_>>(&[&Into::<Value>::into(options)]).0
    }
}

pub struct Inventory;
impl Inventory {
    #[track_caller]
    pub fn new(size: impl Integer, options: impl Into<Option<InventoryOptions>>) -> InventoryObject {
        static ENGINE: EngineFunction = EngineFunction::new("Inventory", "new", false);
        ENGINE.call::<One<_>>(&[&size, &Into::<Option<InventoryOptions>>::into(options)]).0
    }
    #[track_caller]
    pub fn transfer(from: &InventoryObject, from_slot: impl Integer, to: &InventoryObject, to_slot: impl Integer, count: impl MaybeInteger) -> bool {
        static ENGINE: EngineFunction = EngineFunction::new("Inventory", "transfer", false);
        ENGINE.call::<One<_>>(&[&from, &from_slot, &to, &to_slot, &count]).0
    }
}

#[derive(Clone, Debug, Default, PartialEq)]
pub struct InventoryOptions {
    /// `function(inventory: InventoryObject, slot: integer, item: string): boolean`
    pub accept: Option<Function>,
    pub name: Option<String>,
}
impl Give for InventoryOptions {
    fn put(&self, r: &mut Row) {
        r.start();
        r.field("accept", &self.accept);
        r.field("name", &self.name);
        r.end();
    }
}
impl Take for InventoryOptions {
    fn take(v: &RawValue) -> Self {
        let mut to = Self::default();
        each_field(v, |name, item| match name {
            "accept" => to.accept = Take::take(item),
            "name" => to.name = Take::take(item),
            _ => {}
        });
        to
    }
}

/// slots count from 1
#[derive(Clone, Debug, Default, PartialEq)]
pub struct InventoryObject(pub Object);
impl std::ops::Deref for InventoryObject { type Target = Object; fn deref(&self) -> &Object { &self.0 } }
impl Give for InventoryObject { fn put(&self, r: &mut Row) { self.0.put(r) } }
impl Take for InventoryObject { fn take(v: &RawValue) -> Self { InventoryObject(Take::take(v)) } }
impl From<InventoryObject> for Value { fn from(v: InventoryObject) -> Value { v.0.into() } }
impl InventoryObject {
    #[track_caller]
    pub fn size(&self) -> i64 { get_field(&self.0, &text_key("size")) }
    #[track_caller]
    pub fn set_size(&self, value: impl Integer) { set(&self.0, &text_key("size"), &value) }
    #[track_caller]
    pub fn money(&self) -> f64 { get_field(&self.0, &text_key("money")) }
    #[track_caller]
    pub fn set_money(&self, value: impl Number) { set(&self.0, &text_key("money"), &value) }
    #[track_caller]
    pub fn name(&self) -> String { get_field(&self.0, &text_key("name")) }
    #[track_caller]
    pub fn set_name(&self, value: impl Str) { set(&self.0, &text_key("name"), &value) }
    #[track_caller]
    pub fn get(&self, slot: impl Integer) -> Option<ItemStack> {
        static ENGINE: EngineFunction = EngineFunction::new("InventoryObject", "get", false);
        ENGINE.call_on::<One<_>>(&self.0, &[&slot]).0
    }
    /// no item: empties it
    #[track_caller]
    pub fn set(&self, slot: impl Integer, item: impl MaybeStr, count: impl MaybeInteger) {
        static ENGINE: EngineFunction = EngineFunction::new("InventoryObject", "set", false);
        ENGINE.call_on::<One<()>>(&self.0, &[&slot, &item, &count]).0
    }
    /// returns how many did not fit
    #[track_caller]
    pub fn add(&self, item: impl Str, count: impl MaybeInteger) -> i64 {
        static ENGINE: EngineFunction = EngineFunction::new("InventoryObject", "add", false);
        ENGINE.call_on::<One<_>>(&self.0, &[&item, &count]).0
    }
    /// returns how many went
    #[track_caller]
    pub fn remove(&self, item: impl Str, count: impl MaybeInteger) -> i64 {
        static ENGINE: EngineFunction = EngineFunction::new("InventoryObject", "remove", false);
        ENGINE.call_on::<One<_>>(&self.0, &[&item, &count]).0
    }
    #[track_caller]
    pub fn count(&self, item: impl Str) -> i64 {
        static ENGINE: EngineFunction = EngineFunction::new("InventoryObject", "count", false);
        ENGINE.call_on::<One<_>>(&self.0, &[&item]).0
    }
    #[track_caller]
    pub fn has(&self, item: impl Str, count: impl MaybeInteger) -> bool {
        static ENGINE: EngineFunction = EngineFunction::new("InventoryObject", "has", false);
        ENGINE.call_on::<One<_>>(&self.0, &[&item, &count]).0
    }
    /// empty slots
    #[track_caller]
    pub fn free(&self) -> i64 {
        static ENGINE: EngineFunction = EngineFunction::new("InventoryObject", "free", false);
        ENGINE.call_on::<One<_>>(&self.0, &[]).0
    }
    #[track_caller]
    pub fn room_for(&self, item: impl Str, count: impl MaybeInteger) -> bool {
        static ENGINE: EngineFunction = EngineFunction::new("InventoryObject", "room_for", false);
        ENGINE.call_on::<One<_>>(&self.0, &[&item, &count]).0
    }
    #[track_caller]
    pub fn can_hold(&self, slot: impl Integer, item: impl Str) -> bool {
        static ENGINE: EngineFunction = EngineFunction::new("InventoryObject", "can_hold", false);
        ENGINE.call_on::<One<_>>(&self.0, &[&slot, &item]).0
    }
    /// for save files
    #[track_caller]
    pub fn to_table(&self) -> Value {
        static ENGINE: EngineFunction = EngineFunction::new("InventoryObject", "to_table", false);
        ENGINE.call_on::<One<_>>(&self.0, &[]).0
    }
    #[track_caller]
    pub fn load_table(&self, data: impl Into<Value>) {
        static ENGINE: EngineFunction = EngineFunction::new("InventoryObject", "load_table", false);
        ENGINE.call_on::<One<()>>(&self.0, &[&Into::<Value>::into(data)]).0
    }
}

#[derive(Clone, Debug, Default, PartialEq)]
pub struct ItemStack {
    pub item: String,
    pub n: i64,
}
impl Give for ItemStack {
    fn put(&self, r: &mut Row) {
        r.start();
        r.field("item", &self.item);
        r.field("n", &self.n);
        r.end();
    }
}
impl Take for ItemStack {
    fn take(v: &RawValue) -> Self {
        let mut to = Self::default();
        each_field(v, |name, item| match name {
            "item" => to.item = Take::take(item),
            "n" => to.n = Take::take(item),
            _ => {}
        });
        to
    }
}

pub struct Dialogue;
impl Dialogue {
    #[track_caller]
    pub fn define(id: impl Str, tree: impl Into<Value>) {
        static ENGINE: EngineFunction = EngineFunction::new("Dialogue", "define", false);
        ENGINE.call::<One<()>>(&[&id, &Into::<Value>::into(tree)]).0
    }
    /// `test`: `function(context: any): any`
    #[track_caller]
    pub fn condition<A1>(name: impl Str, test: impl IntoFunction<A1>) {
        static ENGINE: EngineFunction = EngineFunction::new("Dialogue", "condition", false);
        ENGINE.call::<One<()>>(&[&name, &test.into_function()]).0
    }
    /// `run`: `function(context: any)`
    #[track_caller]
    pub fn action<A1>(name: impl Str, run: impl IntoFunction<A1>) {
        static ENGINE: EngineFunction = EngineFunction::new("Dialogue", "action", false);
        ENGINE.call::<One<()>>(&[&name, &run.into_function()]).0
    }
    /// `dialogue`: `string | table`
    #[track_caller]
    pub fn start(dialogue: impl Into<Value>, context: impl Into<Value>) -> DialogueRunner {
        static ENGINE: EngineFunction = EngineFunction::new("Dialogue", "start", false);
        ENGINE.call::<One<_>>(&[&Into::<Value>::into(dialogue), &Into::<Value>::into(context)]).0
    }
    #[track_caller]
    pub fn set_flag(name: impl Str, value: impl Into<Value>) {
        static ENGINE: EngineFunction = EngineFunction::new("Dialogue", "set_flag", false);
        ENGINE.call::<One<()>>(&[&name, &Into::<Value>::into(value)]).0
    }
    #[track_caller]
    pub fn flag(name: impl Str) -> Value {
        static ENGINE: EngineFunction = EngineFunction::new("Dialogue", "flag", false);
        ENGINE.call::<One<_>>(&[&name]).0
    }
}

#[derive(Clone, Debug, Default, PartialEq)]
pub struct DialogueRunner(pub Object);
impl std::ops::Deref for DialogueRunner { type Target = Object; fn deref(&self) -> &Object { &self.0 } }
impl Give for DialogueRunner { fn put(&self, r: &mut Row) { self.0.put(r) } }
impl Take for DialogueRunner { fn take(v: &RawValue) -> Self { DialogueRunner(Take::take(v)) } }
impl From<DialogueRunner> for Value { fn from(v: DialogueRunner) -> Value { v.0.into() } }
impl DialogueRunner {
    #[track_caller]
    pub fn speaker(&self) -> Option<String> { get_field(&self.0, &text_key("speaker")) }
    #[track_caller]
    pub fn set_speaker(&self, value: impl MaybeStr) { set(&self.0, &text_key("speaker"), &value) }
    #[track_caller]
    pub fn text(&self) -> Option<String> { get_field(&self.0, &text_key("text")) }
    #[track_caller]
    pub fn set_text(&self, value: impl MaybeStr) { set(&self.0, &text_key("text"), &value) }
    #[track_caller]
    pub fn choices(&self) -> Vec<DialogueChoice> { get_field(&self.0, &text_key("choices")) }
    #[track_caller]
    pub fn set_choices(&self, value: &[DialogueChoice]) { set(&self.0, &text_key("choices"), &value) }
    #[track_caller]
    pub fn done(&self) -> bool { get_field(&self.0, &text_key("done")) }
    #[track_caller]
    pub fn set_done(&self, value: bool) { set(&self.0, &text_key("done"), &value) }
    #[track_caller]
    pub fn choose(&self, index: impl Integer) -> Value {
        static ENGINE: EngineFunction = EngineFunction::new("DialogueRunner", "choose", false);
        ENGINE.call_on::<One<_>>(&self.0, &[&index]).0
    }
    /// on to the next line when there are no choices
    #[track_caller]
    pub fn advance(&self) -> Value {
        static ENGINE: EngineFunction = EngineFunction::new("DialogueRunner", "advance", false);
        ENGINE.call_on::<One<_>>(&self.0, &[]).0
    }
    #[track_caller]
    pub fn enter(&self, node: impl Str) {
        static ENGINE: EngineFunction = EngineFunction::new("DialogueRunner", "enter", false);
        ENGINE.call_on::<One<()>>(&self.0, &[&node]).0
    }
    #[track_caller]
    pub fn finish(&self) {
        static ENGINE: EngineFunction = EngineFunction::new("DialogueRunner", "finish", false);
        ENGINE.call_on::<One<()>>(&self.0, &[]).0
    }
}

#[derive(Clone, Debug, Default, PartialEq)]
pub struct DialogueChoice {
    pub text: String,
    pub index: i64,
}
impl Give for DialogueChoice {
    fn put(&self, r: &mut Row) {
        r.start();
        r.field("text", &self.text);
        r.field("index", &self.index);
        r.end();
    }
}
impl Take for DialogueChoice {
    fn take(v: &RawValue) -> Self {
        let mut to = Self::default();
        each_field(v, |name, item| match name {
            "text" => to.text = Take::take(item),
            "index" => to.index = Take::take(item),
            _ => {}
        });
        to
    }
}

pub struct Shop;
impl Shop {
    #[track_caller]
    pub fn new(options: &ShopOptions) -> ShopObject {
        static ENGINE: EngineFunction = EngineFunction::new("Shop", "new", false);
        ENGINE.call::<One<_>>(&[&options]).0
    }
}

#[derive(Clone, Debug, Default, PartialEq)]
pub struct ShopOptions {
    /// { item, price, qty } each
    pub stock: Option<Vec<Value>>,
    pub buy_rate: Option<f64>,
    pub sell_rate: Option<f64>,
}
impl Give for ShopOptions {
    fn put(&self, r: &mut Row) {
        r.start();
        r.field("stock", &self.stock);
        r.field("buy_rate", &self.buy_rate);
        r.field("sell_rate", &self.sell_rate);
        r.end();
    }
}
impl Take for ShopOptions {
    fn take(v: &RawValue) -> Self {
        let mut to = Self::default();
        each_field(v, |name, item| match name {
            "stock" => to.stock = Take::take(item),
            "buy_rate" => to.buy_rate = Take::take(item),
            "sell_rate" => to.sell_rate = Take::take(item),
            _ => {}
        });
        to
    }
}

#[derive(Clone, Debug, Default, PartialEq)]
pub struct ShopObject(pub Object);
impl std::ops::Deref for ShopObject { type Target = Object; fn deref(&self) -> &Object { &self.0 } }
impl Give for ShopObject { fn put(&self, r: &mut Row) { self.0.put(r) } }
impl Take for ShopObject { fn take(v: &RawValue) -> Self { ShopObject(Take::take(v)) } }
impl From<ShopObject> for Value { fn from(v: ShopObject) -> Value { v.0.into() } }
impl ShopObject {
    /// what the player pays for one
    #[track_caller]
    pub fn price(&self, item: impl Str) -> Option<f64> {
        static ENGINE: EngineFunction = EngineFunction::new("ShopObject", "price", false);
        ENGINE.call_on::<One<_>>(&self.0, &[&item]).0
    }
    /// what the shop pays for one; nothing: it does not buy it
    #[track_caller]
    pub fn sell_price(&self, item: impl Str) -> Option<f64> {
        static ENGINE: EngineFunction = EngineFunction::new("ShopObject", "sell_price", false);
        ENGINE.call_on::<One<_>>(&self.0, &[&item]).0
    }
    /// false and why
    #[track_caller]
    pub fn buy(&self, inventory: &InventoryObject, item: impl Str, count: impl MaybeInteger) -> (bool, Option<String>) {
        static ENGINE: EngineFunction = EngineFunction::new("ShopObject", "buy", false);
        ENGINE.call_on(&self.0, &[&inventory, &item, &count])
    }
    #[track_caller]
    pub fn sell(&self, inventory: &InventoryObject, slot: impl Integer, count: impl MaybeInteger) -> (bool, Option<String>) {
        static ENGINE: EngineFunction = EngineFunction::new("ShopObject", "sell", false);
        ENGINE.call_on(&self.0, &[&inventory, &slot, &count])
    }
    #[track_caller]
    pub fn entry(&self, item: impl Str) -> Value {
        static ENGINE: EngineFunction = EngineFunction::new("ShopObject", "entry", false);
        ENGINE.call_on::<One<_>>(&self.0, &[&item]).0
    }
    #[track_caller]
    pub fn to_table(&self) -> Value {
        static ENGINE: EngineFunction = EngineFunction::new("ShopObject", "to_table", false);
        ENGINE.call_on::<One<_>>(&self.0, &[]).0
    }
    #[track_caller]
    pub fn load_table(&self, data: impl Into<Value>) {
        static ENGINE: EngineFunction = EngineFunction::new("ShopObject", "load_table", false);
        ENGINE.call_on::<One<()>>(&self.0, &[&Into::<Value>::into(data)]).0
    }
}

// with component: Prefab
impl Prefab {
    /// places a prefab and returns its root
    #[track_caller]
    pub fn spawn(path: impl Str, position: impl Into<Option<Vector3>>, parent: impl Into<Option<Entity>>) -> Entity {
        static ENGINE: EngineFunction = EngineFunction::new("Prefab", "spawn", false);
        ENGINE.call::<One<_>>(&[&path, &Into::<Option<Vector3>>::into(position), &Into::<Option<Entity>>::into(parent)]).0
    }
}

pub struct Level;
impl Level {
    /// next frame: the scene replaces everything but the kept entities
    #[track_caller]
    pub fn load(path: impl Str, options: impl Into<Option<LevelOptions>>) {
        static ENGINE: EngineFunction = EngineFunction::new("Level", "load", false);
        ENGINE.call::<One<()>>(&[&path, &Into::<Option<LevelOptions>>::into(options)]).0
    }
    /// adds a scene now and returns its roots
    #[track_caller]
    pub fn add(path: impl Str) -> Vec<Entity> {
        static ENGINE: EngineFunction = EngineFunction::new("Level", "add", false);
        ENGINE.call::<One<_>>(&[&path]).0
    }
    /// next frame: a parked level goes on as it was left: the same entities, script variables, ground and timers
    #[track_caller]
    pub fn resume(key: impl Str, options: impl Into<Option<LevelOptions>>) {
        static ENGINE: EngineFunction = EngineFunction::new("Level", "resume", false);
        ENGINE.call::<One<()>>(&[&key, &Into::<Option<LevelOptions>>::into(options)]).0
    }
    /// the keys of the parked levels
    #[track_caller]
    pub fn parked() -> Vec<String> {
        static ENGINE: EngineFunction = EngineFunction::new("Level", "parked", false);
        ENGINE.call::<One<_>>(&[]).0
    }
    /// forgets a parked level; its scripts are stopped
    #[track_caller]
    pub fn discard(key: impl Str) -> bool {
        static ENGINE: EngineFunction = EngineFunction::new("Level", "discard", false);
        ENGINE.call::<One<_>>(&[&key]).0
    }
    /// the path given to the last Level.load
    #[track_caller]
    pub fn current() -> String {
        static ENGINE: EngineFunction = EngineFunction::new("Level", "current", false);
        ENGINE.call::<One<_>>(&[]).0
    }
}

#[derive(Clone, Debug, Default, PartialEq)]
pub struct LevelOptions {
    /// stays, with what is under it (the player, a HUD)
    pub keep: Option<Vec<Entity>>,
    /// keep the level being left under this name, to Level.resume it later
    pub park: Option<String>,
    /// makes the level in code instead of from a scene file
    /// `function(name: string)`
    pub build: Option<Function>,
}
impl Give for LevelOptions {
    fn put(&self, r: &mut Row) {
        r.start();
        r.field("keep", &self.keep);
        r.field("park", &self.park);
        r.field("build", &self.build);
        r.end();
    }
}
impl Take for LevelOptions {
    fn take(v: &RawValue) -> Self {
        let mut to = Self::default();
        each_field(v, |name, item| match name {
            "keep" => to.keep = Take::take(item),
            "park" => to.park = Take::take(item),
            "build" => to.build = Take::take(item),
            _ => {}
        });
        to
    }
}

pub struct Mesh;
impl Mesh {
    /// empty
    #[track_caller]
    pub fn New() -> EditableMesh {
        static ENGINE: EngineFunction = EngineFunction::new("Mesh", "New", false);
        ENGINE.call::<One<_>>(&[]).0
    }
    /// parameters by position or by name: { Radius = 2 }
    #[track_caller]
    pub fn Shape(name: impl Str, parameters: impl Into<Value>) -> EditableMesh {
        static ENGINE: EngineFunction = EngineFunction::new("Mesh", "Shape", false);
        ENGINE.call::<One<_>>(&[&name, &Into::<Value>::into(parameters)]).0
    }
    #[track_caller]
    pub fn Shapes() -> Vec<String> {
        static ENGINE: EngineFunction = EngineFunction::new("Mesh", "Shapes", false);
        ENGINE.call::<One<_>>(&[]).0
    }
    /// a solid raised from an outline on the ground
    #[track_caller]
    pub fn FromOutline(points: &[Vector2], height: impl MaybeNumber) -> EditableMesh {
        static ENGINE: EngineFunction = EngineFunction::new("Mesh", "FromOutline", false);
        ENGINE.call::<One<_>>(&[&points, &height]).0
    }
    /// a .emesh file; nothing and why if it cannot be read
    #[track_caller]
    pub fn Load(path: impl Str) -> (Option<EditableMesh>, Option<String>) {
        static ENGINE: EngineFunction = EngineFunction::new("Mesh", "Load", false);
        ENGINE.call(&[&path])
    }
}

#[derive(Clone, Debug, Default, PartialEq)]
pub struct EditableMesh(pub Object);
impl std::ops::Deref for EditableMesh { type Target = Object; fn deref(&self) -> &Object { &self.0 } }
impl Give for EditableMesh { fn put(&self, r: &mut Row) { self.0.put(r) } }
impl Take for EditableMesh { fn take(v: &RawValue) -> Self { EditableMesh(Take::take(v)) } }
impl From<EditableMesh> for Value { fn from(v: EditableMesh) -> Value { v.0.into() } }
impl EditableMesh {
    #[track_caller]
    pub fn VertexCount(&self) -> i64 {
        static ENGINE: EngineFunction = EngineFunction::new("EditableMesh", "VertexCount", false);
        ENGINE.call_on::<One<_>>(&self.0, &[]).0
    }
    #[track_caller]
    pub fn FaceCount(&self) -> i64 {
        static ENGINE: EngineFunction = EngineFunction::new("EditableMesh", "FaceCount", false);
        ENGINE.call_on::<One<_>>(&self.0, &[]).0
    }
    #[track_caller]
    pub fn AddVertex(&self, position: Vector3) -> i64 {
        static ENGINE: EngineFunction = EngineFunction::new("EditableMesh", "AddVertex", false);
        ENGINE.call_on::<One<_>>(&self.0, &[&position]).0
    }
    #[track_caller]
    pub fn Vertex(&self, index: impl Integer) -> Vector3 {
        static ENGINE: EngineFunction = EngineFunction::new("EditableMesh", "Vertex", false);
        ENGINE.call_on::<One<_>>(&self.0, &[&index]).0
    }
    #[track_caller]
    pub fn SetVertex(&self, index: impl Integer, position: Vector3) {
        static ENGINE: EngineFunction = EngineFunction::new("EditableMesh", "SetVertex", false);
        ENGINE.call_on::<One<()>>(&self.0, &[&index, &position]).0
    }
    /// counter-clockwise seen from the front
    #[track_caller]
    pub fn AddFace(&self, vertices: &[i64]) -> Option<i64> {
        static ENGINE: EngineFunction = EngineFunction::new("EditableMesh", "AddFace", false);
        ENGINE.call_on::<One<_>>(&self.0, &[&vertices]).0
    }
    #[track_caller]
    pub fn Face(&self, face: impl Integer) -> Vec<i64> {
        static ENGINE: EngineFunction = EngineFunction::new("EditableMesh", "Face", false);
        ENGINE.call_on::<One<_>>(&self.0, &[&face]).0
    }
    #[track_caller]
    pub fn FaceNormal(&self, face: impl Integer) -> Vector3 {
        static ENGINE: EngineFunction = EngineFunction::new("EditableMesh", "FaceNormal", false);
        ENGINE.call_on::<One<_>>(&self.0, &[&face]).0
    }
    #[track_caller]
    pub fn FaceCenter(&self, face: impl Integer) -> Vector3 {
        static ENGINE: EngineFunction = EngineFunction::new("EditableMesh", "FaceCenter", false);
        ENGINE.call_on::<One<_>>(&self.0, &[&face]).0
    }
    #[track_caller]
    pub fn Bounds(&self) -> (Vector3, Vector3) {
        static ENGINE: EngineFunction = EngineFunction::new("EditableMesh", "Bounds", false);
        ENGINE.call_on(&self.0, &[])
    }
    #[track_caller]
    pub fn Copy(&self) -> EditableMesh {
        static ENGINE: EngineFunction = EngineFunction::new("EditableMesh", "Copy", false);
        ENGINE.call_on::<One<_>>(&self.0, &[]).0
    }
    /// faces: one, several, or nothing for all
    ///
    /// `faces`: `integer | integer[] | nil`
    #[track_caller]
    pub fn SetColor(&self, faces: impl Into<Value>, color: Color) {
        static ENGINE: EngineFunction = EngineFunction::new("EditableMesh", "SetColor", false);
        ENGINE.call_on::<One<()>>(&self.0, &[&Into::<Value>::into(faces), &color]).0
    }
    /// `faces`: `integer | integer[] | nil`
    #[track_caller]
    pub fn SetMaterial(&self, faces: impl Into<Value>, slot: impl Integer) {
        static ENGINE: EngineFunction = EngineFunction::new("EditableMesh", "SetMaterial", false);
        ENGINE.call_on::<One<()>>(&self.0, &[&Into::<Value>::into(faces), &slot]).0
    }
    /// `faces`: `integer | integer[] | nil`
    #[track_caller]
    pub fn SetSmooth(&self, faces: impl Into<Value>, group: impl MaybeInteger) {
        static ENGINE: EngineFunction = EngineFunction::new("EditableMesh", "SetSmooth", false);
        ENGINE.call_on::<One<()>>(&self.0, &[&Into::<Value>::into(faces), &group]).0
    }
    #[track_caller]
    pub fn SetVertexColor(&self, index: impl Integer, color: Color) {
        static ENGINE: EngineFunction = EngineFunction::new("EditableMesh", "SetVertexColor", false);
        ENGINE.call_on::<One<()>>(&self.0, &[&index, &color]).0
    }
    #[track_caller]
    pub fn VertexColor(&self, index: impl Integer) -> Color {
        static ENGINE: EngineFunction = EngineFunction::new("EditableMesh", "VertexColor", false);
        ENGINE.call_on::<One<_>>(&self.0, &[&index]).0
    }
    /// `faces`: `integer | integer[] | nil`
    ///
    /// `mode`: `"planar" | "box"`
    #[track_caller]
    pub fn Unwrap(&self, faces: impl Into<Value>, mode: impl MaybeStr) {
        static ENGINE: EngineFunction = EngineFunction::new("EditableMesh", "Unwrap", false);
        ENGINE.call_on::<One<()>>(&self.0, &[&Into::<Value>::into(faces), &mode]).0
    }
    #[track_caller]
    pub fn UV(&self, face: impl Integer, corner: impl Integer) -> Vector2 {
        static ENGINE: EngineFunction = EngineFunction::new("EditableMesh", "UV", false);
        ENGINE.call_on::<One<_>>(&self.0, &[&face, &corner]).0
    }
    #[track_caller]
    pub fn SetUV(&self, face: impl Integer, corner: impl Integer, uv: Vector2) {
        static ENGINE: EngineFunction = EngineFunction::new("EditableMesh", "SetUV", false);
        ENGINE.call_on::<One<()>>(&self.0, &[&face, &corner, &uv]).0
    }
    /// `faces`: `integer | integer[] | nil`
    #[track_caller]
    pub fn Extrude(&self, faces: impl Into<Value>, distance: impl MaybeNumber) -> bool {
        static ENGINE: EngineFunction = EngineFunction::new("EditableMesh", "Extrude", false);
        ENGINE.call_on::<One<_>>(&self.0, &[&Into::<Value>::into(faces), &distance]).0
    }
    /// `faces`: `integer | integer[] | nil`
    #[track_caller]
    pub fn Inset(&self, faces: impl Into<Value>, distance: impl MaybeNumber) -> bool {
        static ENGINE: EngineFunction = EngineFunction::new("EditableMesh", "Inset", false);
        ENGINE.call_on::<One<_>>(&self.0, &[&Into::<Value>::into(faces), &distance]).0
    }
    /// `faces`: `integer | integer[]`
    #[track_caller]
    pub fn Subdivide(&self, faces: impl Into<Value>) -> bool {
        static ENGINE: EngineFunction = EngineFunction::new("EditableMesh", "Subdivide", false);
        ENGINE.call_on::<One<_>>(&self.0, &[&Into::<Value>::into(faces)]).0
    }
    /// `faces`: `integer | integer[]`
    #[track_caller]
    pub fn Flip(&self, faces: impl Into<Value>) -> bool {
        static ENGINE: EngineFunction = EngineFunction::new("EditableMesh", "Flip", false);
        ENGINE.call_on::<One<_>>(&self.0, &[&Into::<Value>::into(faces)]).0
    }
    /// `faces`: `integer | integer[]`
    #[track_caller]
    pub fn DeleteFaces(&self, faces: impl Into<Value>) -> bool {
        static ENGINE: EngineFunction = EngineFunction::new("EditableMesh", "DeleteFaces", false);
        ENGINE.call_on::<One<_>>(&self.0, &[&Into::<Value>::into(faces)]).0
    }
    /// `faces`: `integer | integer[]`
    #[track_caller]
    pub fn Detach(&self, faces: impl Into<Value>) -> bool {
        static ENGINE: EngineFunction = EngineFunction::new("EditableMesh", "Detach", false);
        ENGINE.call_on::<One<_>>(&self.0, &[&Into::<Value>::into(faces)]).0
    }
    /// edges as pairs of vertices
    #[track_caller]
    pub fn Bevel(&self, edges: &[Vec<i64>], distance: impl MaybeNumber) -> bool {
        static ENGINE: EngineFunction = EngineFunction::new("EditableMesh", "Bevel", false);
        ENGINE.call_on::<One<_>>(&self.0, &[&edges, &distance]).0
    }
    #[track_caller]
    pub fn Weld(&self, distance: impl MaybeNumber) -> i64 {
        static ENGINE: EngineFunction = EngineFunction::new("EditableMesh", "Weld", false);
        ENGINE.call_on::<One<_>>(&self.0, &[&distance]).0
    }
    #[track_caller]
    pub fn Move(&self, offset: Vector3) -> EditableMesh {
        static ENGINE: EngineFunction = EngineFunction::new("EditableMesh", "Move", false);
        ENGINE.call_on::<One<_>>(&self.0, &[&offset]).0
    }
    /// `scale`: `number | vector3`
    #[track_caller]
    pub fn Scale(&self, scale: impl Into<Value>) -> EditableMesh {
        static ENGINE: EngineFunction = EngineFunction::new("EditableMesh", "Scale", false);
        ENGINE.call_on::<One<_>>(&self.0, &[&Into::<Value>::into(scale)]).0
    }
    #[track_caller]
    pub fn Rotate(&self, axis: Vector3, degrees: impl Number) -> EditableMesh {
        static ENGINE: EngineFunction = EngineFunction::new("EditableMesh", "Rotate", false);
        ENGINE.call_on::<One<_>>(&self.0, &[&axis, &degrees]).0
    }
    /// a new mesh; other is moved by offset first
    #[track_caller]
    pub fn Union(&self, other: &EditableMesh, offset: impl Into<Option<Vector3>>) -> EditableMesh {
        static ENGINE: EngineFunction = EngineFunction::new("EditableMesh", "Union", false);
        ENGINE.call_on::<One<_>>(&self.0, &[&other, &Into::<Option<Vector3>>::into(offset)]).0
    }
    #[track_caller]
    pub fn Subtract(&self, other: &EditableMesh, offset: impl Into<Option<Vector3>>) -> EditableMesh {
        static ENGINE: EngineFunction = EngineFunction::new("EditableMesh", "Subtract", false);
        ENGINE.call_on::<One<_>>(&self.0, &[&other, &Into::<Option<Vector3>>::into(offset)]).0
    }
    #[track_caller]
    pub fn Intersect(&self, other: &EditableMesh, offset: impl Into<Option<Vector3>>) -> EditableMesh {
        static ENGINE: EngineFunction = EngineFunction::new("EditableMesh", "Intersect", false);
        ENGINE.call_on::<One<_>>(&self.0, &[&other, &Into::<Option<Vector3>>::into(offset)]).0
    }
    /// adds its faces to this one
    #[track_caller]
    pub fn Append(&self, other: &EditableMesh, offset: impl Into<Option<Vector3>>) -> EditableMesh {
        static ENGINE: EngineFunction = EngineFunction::new("EditableMesh", "Append", false);
        ENGINE.call_on::<One<_>>(&self.0, &[&other, &Into::<Option<Vector3>>::into(offset)]).0
    }
    /// one dab; returns the vertices it changed
    #[track_caller]
    pub fn Brush(&self, brush: &MeshBrush) -> i64 {
        static ENGINE: EngineFunction = EngineFunction::new("EditableMesh", "Brush", false);
        ENGINE.call_on::<One<_>>(&self.0, &[&brush]).0
    }
    /// the first face hit, the distance and the point
    #[track_caller]
    pub fn Raycast(&self, ray: Ray) -> (Option<i64>, Option<f64>, Option<Vector3>) {
        static ENGINE: EngineFunction = EngineFunction::new("EditableMesh", "Raycast", false);
        ENGINE.call_on(&self.0, &[&ray])
    }
    /// a .emesh inside the project
    #[track_caller]
    pub fn Save(&self, path: impl Str) -> bool {
        static ENGINE: EngineFunction = EngineFunction::new("EditableMesh", "Save", false);
        ENGINE.call_on::<One<_>>(&self.0, &[&path]).0
    }
    /// the entity draws the mesh as it is now
    #[track_caller]
    pub fn Show(&self, entity: Entity) {
        static ENGINE: EngineFunction = EngineFunction::new("EditableMesh", "Show", false);
        ENGINE.call_on::<One<()>>(&self.0, &[&entity]).0
    }
}

#[derive(Clone, Debug, Default, PartialEq)]
pub struct MeshBrush {
    /// `"raise" | "lower" | "smooth" | "flatten" | "pinch" | "paint"`
    pub mode: Option<String>,
    pub center: Vector3,
    pub normal: Option<Vector3>,
    pub radius: Option<f64>,
    pub strength: Option<f64>,
    pub hardness: Option<f64>,
    pub color: Option<Color>,
}
impl Give for MeshBrush {
    fn put(&self, r: &mut Row) {
        r.start();
        r.field("mode", &self.mode);
        r.field("center", &self.center);
        r.field("normal", &self.normal);
        r.field("radius", &self.radius);
        r.field("strength", &self.strength);
        r.field("hardness", &self.hardness);
        r.field("color", &self.color);
        r.end();
    }
}
impl Take for MeshBrush {
    fn take(v: &RawValue) -> Self {
        let mut to = Self::default();
        each_field(v, |name, item| match name {
            "mode" => to.mode = Take::take(item),
            "center" => to.center = Take::take(item),
            "normal" => to.normal = Take::take(item),
            "radius" => to.radius = Take::take(item),
            "strength" => to.strength = Take::take(item),
            "hardness" => to.hardness = Take::take(item),
            "color" => to.color = Take::take(item),
            _ => {}
        });
        to
    }
}

#[derive(Clone, Debug, Default, PartialEq)]
pub struct NetworkSpawnOptions {
    /// the player it belongs to; the host when left out
    pub owner: Option<i64>,
    pub rotation: Option<Quaternion>,
    /// a shared entity
    pub parent: Option<Entity>,
    /// named values it starts with, as Set gives
    pub values: Value,
}
impl Give for NetworkSpawnOptions {
    fn put(&self, r: &mut Row) {
        r.start();
        r.field("owner", &self.owner);
        r.field("rotation", &self.rotation);
        r.field("parent", &self.parent);
        r.field("values", &self.values);
        r.end();
    }
}
impl Take for NetworkSpawnOptions {
    fn take(v: &RawValue) -> Self {
        let mut to = Self::default();
        each_field(v, |name, item| match name {
            "owner" => to.owner = Take::take(item),
            "rotation" => to.rotation = Take::take(item),
            "parent" => to.parent = Take::take(item),
            "values" => to.values = Take::take(item),
            _ => {}
        });
        to
    }
}

#[derive(Clone, Debug, Default, PartialEq)]
pub struct NetworkPlayer {
    /// 0 is the host
    pub id: i64,
    pub name: String,
    /// milliseconds; 0 where it is not known
    pub ping: f64,
}
impl Give for NetworkPlayer {
    fn put(&self, r: &mut Row) {
        r.start();
        r.field("id", &self.id);
        r.field("name", &self.name);
        r.field("ping", &self.ping);
        r.end();
    }
}
impl Take for NetworkPlayer {
    fn take(v: &RawValue) -> Self {
        let mut to = Self::default();
        each_field(v, |name, item| match name {
            "id" => to.id = Take::take(item),
            "name" => to.name = Take::take(item),
            "ping" => to.ping = Take::take(item),
            _ => {}
        });
        to
    }
}

#[derive(Clone, Debug, Default, PartialEq)]
pub struct NetworkFound {
    pub address: String,
    pub port: i64,
    pub title: String,
    pub players: i64,
    pub max_players: i64,
    /// it asks for one
    pub password: bool,
}
impl Give for NetworkFound {
    fn put(&self, r: &mut Row) {
        r.start();
        r.field("address", &self.address);
        r.field("port", &self.port);
        r.field("title", &self.title);
        r.field("players", &self.players);
        r.field("max_players", &self.max_players);
        r.field("password", &self.password);
        r.end();
    }
}
impl Take for NetworkFound {
    fn take(v: &RawValue) -> Self {
        let mut to = Self::default();
        each_field(v, |name, item| match name {
            "address" => to.address = Take::take(item),
            "port" => to.port = Take::take(item),
            "title" => to.title = Take::take(item),
            "players" => to.players = Take::take(item),
            "max_players" => to.max_players = Take::take(item),
            "password" => to.password = Take::take(item),
            _ => {}
        });
        to
    }
}

pub struct Physics;
impl Physics {
    /// the first thing hit; max_distance is 1000 when left out
    #[track_caller]
    pub fn raycast(origin: Vector3, direction: Vector3, max_distance: impl MaybeNumber, options: impl Into<Option<QueryOptions>>) -> Option<RayHit> {
        static ENGINE: EngineFunction = EngineFunction::new("Physics", "raycast", false);
        ENGINE.call::<One<_>>(&[&origin, &direction, &max_distance, &Into::<Option<QueryOptions>>::into(options)]).0
    }
    /// the ray through a point of the game view (the mouse when left out): origin, direction; nil outside the view
    #[track_caller]
    pub fn screen_ray(x: impl MaybeNumber, y: impl MaybeNumber) -> (Option<Vector3>, Option<Vector3>) {
        static ENGINE: EngineFunction = EngineFunction::new("Physics", "screen_ray", false);
        ENGINE.call(&[&x, &y])
    }
    /// what is under that point (the mouse): the first collider or the ground; options also take max_distance and models = true (models without colliders count)
    #[track_caller]
    pub fn pick(x: impl MaybeNumber, y: impl MaybeNumber, options: impl Into<Option<QueryOptions>>) -> Option<RayHit> {
        static ENGINE: EngineFunction = EngineFunction::new("Physics", "pick", false);
        ENGINE.call::<One<_>>(&[&x, &y, &Into::<Option<QueryOptions>>::into(options)]).0
    }
    /// a sphere or capsule moved by motion: the first thing it hits
    #[track_caller]
    pub fn sweep(shape: &Shape, motion: Vector3, options: impl Into<Option<QueryOptions>>) -> Option<RayHit> {
        static ENGINE: EngineFunction = EngineFunction::new("Physics", "sweep", false);
        ENGINE.call::<One<_>>(&[&shape, &motion, &Into::<Option<QueryOptions>>::into(options)]).0
    }
    /// what the shape touches; with options.terrain, also whether it touches the ground
    #[track_caller]
    pub fn overlap(shape: &Shape, options: impl Into<Option<QueryOptions>>) -> (Vec<Entity>, Option<bool>) {
        static ENGINE: EngineFunction = EngineFunction::new("Physics", "overlap", false);
        ENGINE.call(&[&shape, &Into::<Option<QueryOptions>>::into(options)])
    }
    /// what is in a trigger collider now
    #[track_caller]
    pub fn inside(trigger: Entity) -> Vec<Entity> {
        static ENGINE: EngineFunction = EngineFunction::new("Physics", "inside", false);
        ENGINE.call::<One<_>>(&[&trigger]).0
    }
    /// adds impulse / mass to the RigidBody's velocity and wakes it
    #[track_caller]
    pub fn impulse(entity: Entity, impulse: Vector3) {
        static ENGINE: EngineFunction = EngineFunction::new("Physics", "impulse", false);
        ENGINE.call::<One<()>>(&[&entity, &impulse]).0
    }
    /// after setting a sleeping body's velocity yourself
    #[track_caller]
    pub fn wake(entity: Entity) {
        static ENGINE: EngineFunction = EngineFunction::new("Physics", "wake", false);
        ENGINE.call::<One<()>>(&[&entity]).0
    }
    #[track_caller]
    pub fn gravity() -> Vector3 {
        static ENGINE: EngineFunction = EngineFunction::new("Physics", "gravity", false);
        ENGINE.call::<One<_>>(&[]).0
    }
    #[track_caller]
    pub fn set_gravity(gravity: Vector3) {
        static ENGINE: EngineFunction = EngineFunction::new("Physics", "set_gravity", false);
        ENGINE.call::<One<()>>(&[&gravity]).0
    }
}

#[derive(Clone, Debug, Default, PartialEq)]
pub struct QueryOptions {
    /// the layers to look at
    pub mask: Option<i64>,
    pub ignore: Option<Entity>,
    /// also hit trigger colliders
    pub triggers: Option<bool>,
    /// false leaves the ground out
    pub terrain: Option<bool>,
    /// pick only: how far to look (1000)
    pub max_distance: Option<f64>,
    /// pick only: models without colliders can be picked too
    pub models: Option<bool>,
}
impl Give for QueryOptions {
    fn put(&self, r: &mut Row) {
        r.start();
        r.field("mask", &self.mask);
        r.field("ignore", &self.ignore);
        r.field("triggers", &self.triggers);
        r.field("terrain", &self.terrain);
        r.field("max_distance", &self.max_distance);
        r.field("models", &self.models);
        r.end();
    }
}
impl Take for QueryOptions {
    fn take(v: &RawValue) -> Self {
        let mut to = Self::default();
        each_field(v, |name, item| match name {
            "mask" => to.mask = Take::take(item),
            "ignore" => to.ignore = Take::take(item),
            "triggers" => to.triggers = Take::take(item),
            "terrain" => to.terrain = Take::take(item),
            "max_distance" => to.max_distance = Take::take(item),
            "models" => to.models = Take::take(item),
            _ => {}
        });
        to
    }
}

/// in world space
#[derive(Clone, Debug, Default, PartialEq)]
pub struct Shape {
    /// `"sphere" | "capsule" | "box"`
    pub r#type: String,
    /// sphere and box
    pub center: Option<Vector3>,
    /// sphere and capsule
    pub radius: Option<f64>,
    /// capsule: its ends
    pub a: Option<Vector3>,
    pub b: Option<Vector3>,
    /// box: half its size
    pub half: Option<Vector3>,
    /// box
    pub rotation: Option<Quaternion>,
}
impl Give for Shape {
    fn put(&self, r: &mut Row) {
        r.start();
        r.field("type", &self.r#type);
        r.field("center", &self.center);
        r.field("radius", &self.radius);
        r.field("a", &self.a);
        r.field("b", &self.b);
        r.field("half", &self.half);
        r.field("rotation", &self.rotation);
        r.end();
    }
}
impl Take for Shape {
    fn take(v: &RawValue) -> Self {
        let mut to = Self::default();
        each_field(v, |name, item| match name {
            "type" => to.r#type = Take::take(item),
            "center" => to.center = Take::take(item),
            "radius" => to.radius = Take::take(item),
            "a" => to.a = Take::take(item),
            "b" => to.b = Take::take(item),
            "half" => to.half = Take::take(item),
            "rotation" => to.rotation = Take::take(item),
            _ => {}
        });
        to
    }
}

#[derive(Clone, Debug, Default, PartialEq)]
pub struct RayHit {
    /// nothing when the terrain was hit
    pub entity: Option<Entity>,
    pub point: Vector3,
    pub normal: Vector3,
    pub distance: f64,
    /// sweep: 0 to 1 along the motion
    pub fraction: f64,
    pub terrain: bool,
}
impl Give for RayHit {
    fn put(&self, r: &mut Row) {
        r.start();
        r.field("entity", &self.entity);
        r.field("point", &self.point);
        r.field("normal", &self.normal);
        r.field("distance", &self.distance);
        r.field("fraction", &self.fraction);
        r.field("terrain", &self.terrain);
        r.end();
    }
}
impl Take for RayHit {
    fn take(v: &RawValue) -> Self {
        let mut to = Self::default();
        each_field(v, |name, item| match name {
            "entity" => to.entity = Take::take(item),
            "point" => to.point = Take::take(item),
            "normal" => to.normal = Take::take(item),
            "distance" => to.distance = Take::take(item),
            "fraction" => to.fraction = Take::take(item),
            "terrain" => to.terrain = Take::take(item),
            _ => {}
        });
        to
    }
}

pub struct Save;
impl Save {
    /// false and why; slots are letters, digits, _ and -
    #[track_caller]
    pub fn write(slot: impl Str, data: impl Into<Value>) -> (bool, Option<String>) {
        static ENGINE: EngineFunction = EngineFunction::new("Save", "write", false);
        ENGINE.call(&[&slot, &Into::<Value>::into(data)])
    }
    #[track_caller]
    pub fn read(slot: impl Str) -> Value {
        static ENGINE: EngineFunction = EngineFunction::new("Save", "read", false);
        ENGINE.call::<One<_>>(&[&slot]).0
    }
    #[track_caller]
    pub fn exists(slot: impl Str) -> bool {
        static ENGINE: EngineFunction = EngineFunction::new("Save", "exists", false);
        ENGINE.call::<One<_>>(&[&slot]).0
    }
    #[track_caller]
    pub fn delete(slot: impl Str) -> bool {
        static ENGINE: EngineFunction = EngineFunction::new("Save", "delete", false);
        ENGINE.call::<One<_>>(&[&slot]).0
    }
    /// the slots, sorted
    #[track_caller]
    pub fn list() -> Vec<String> {
        static ENGINE: EngineFunction = EngineFunction::new("Save", "list", false);
        ENGINE.call::<One<_>>(&[]).0
    }
    /// where they live
    #[track_caller]
    pub fn folder() -> String {
        static ENGINE: EngineFunction = EngineFunction::new("Save", "folder", false);
        ENGINE.call::<One<_>>(&[]).0
    }
    /// everything: level, content entities, Random, Clock and registered sections. While a level is parked: every level whole, with its scripts' variables
    #[track_caller]
    pub fn game(slot: impl Str, meta: impl Into<Value>, options: impl Into<Option<SaveOptions>>) -> (bool, Option<String>) {
        static ENGINE: EngineFunction = EngineFunction::new("Save", "game", false);
        ENGINE.call(&[&slot, &Into::<Value>::into(meta), &Into::<Option<SaveOptions>>::into(options)])
    }
    /// takes effect next frame, then "game.loaded"
    #[track_caller]
    pub fn load_game(slot: impl Str, options: impl Into<Option<LevelOptions>>) -> bool {
        static ENGINE: EngineFunction = EngineFunction::new("Save", "load_game", false);
        ENGINE.call::<One<_>>(&[&slot, &Into::<Option<LevelOptions>>::into(options)]).0
    }
    #[track_caller]
    pub fn info(slot: impl Str) -> Option<SaveInfo> {
        static ENGINE: EngineFunction = EngineFunction::new("Save", "info", false);
        ENGINE.call::<One<_>>(&[&slot]).0
    }
    /// your own part of a saved game
    #[track_caller]
    pub fn register(name: impl Str, section: &SaveSection) {
        static ENGINE: EngineFunction = EngineFunction::new("Save", "register", false);
        ENGINE.call::<One<()>>(&[&name, &section]).0
    }
}

#[derive(Clone, Debug, Default, PartialEq)]
pub struct SaveOptions {
    /// the running level whole too (all entities, timers, variables of scripts), when no level is parked
    pub whole: Option<bool>,
}
impl Give for SaveOptions {
    fn put(&self, r: &mut Row) {
        r.start();
        r.field("whole", &self.whole);
        r.end();
    }
}
impl Take for SaveOptions {
    fn take(v: &RawValue) -> Self {
        let mut to = Self::default();
        each_field(v, |name, item| match name {
            "whole" => to.whole = Take::take(item),
            _ => {}
        });
        to
    }
}

#[derive(Clone, Debug, Default, PartialEq)]
pub struct SaveInfo {
    pub meta: Value,
    pub saved_at: Option<i64>,
    pub level: Option<String>,
}
impl Give for SaveInfo {
    fn put(&self, r: &mut Row) {
        r.start();
        r.field("meta", &self.meta);
        r.field("saved_at", &self.saved_at);
        r.field("level", &self.level);
        r.end();
    }
}
impl Take for SaveInfo {
    fn take(v: &RawValue) -> Self {
        let mut to = Self::default();
        each_field(v, |name, item| match name {
            "meta" => to.meta = Take::take(item),
            "saved_at" => to.saved_at = Take::take(item),
            "level" => to.level = Take::take(item),
            _ => {}
        });
        to
    }
}

#[derive(Clone, Debug, Default, PartialEq)]
pub struct SaveSection {
    /// `function(): table`
    pub save: Function,
    /// `function(data: table)`
    pub load: Function,
}
impl Give for SaveSection {
    fn put(&self, r: &mut Row) {
        r.start();
        r.field("save", &self.save);
        r.field("load", &self.load);
        r.end();
    }
}
impl Take for SaveSection {
    fn take(v: &RawValue) -> Self {
        let mut to = Self::default();
        each_field(v, |name, item| match name {
            "save" => to.save = Take::take(item),
            "load" => to.load = Take::take(item),
            _ => {}
        });
        to
    }
}

pub struct Selection;
impl Selection {
    /// the selected units (a copy)
    #[track_caller]
    pub fn get() -> Vec<Entity> {
        static ENGINE: EngineFunction = EngineFunction::new("Selection", "get", false);
        ENGINE.call::<One<_>>(&[]).0
    }
    #[track_caller]
    pub fn count() -> i64 {
        static ENGINE: EngineFunction = EngineFunction::new("Selection", "count", false);
        ENGINE.call::<One<_>>(&[]).0
    }
    #[track_caller]
    pub fn contains(unit: Entity) -> bool {
        static ENGINE: EngineFunction = EngineFunction::new("Selection", "contains", false);
        ENGINE.call::<One<_>>(&[&unit]).0
    }
    /// `units`: `entity | entity[]`
    #[track_caller]
    pub fn set(units: impl Into<Value>) {
        static ENGINE: EngineFunction = EngineFunction::new("Selection", "set", false);
        ENGINE.call::<One<()>>(&[&Into::<Value>::into(units)]).0
    }
    #[track_caller]
    pub fn clear() {
        static ENGINE: EngineFunction = EngineFunction::new("Selection", "clear", false);
        ENGINE.call::<One<()>>(&[]).0
    }
    /// `units`: `entity | entity[]`
    #[track_caller]
    pub fn add(units: impl Into<Value>) {
        static ENGINE: EngineFunction = EngineFunction::new("Selection", "add", false);
        ENGINE.call::<One<()>>(&[&Into::<Value>::into(units)]).0
    }
    /// `units`: `entity | entity[]`
    #[track_caller]
    pub fn remove(units: impl Into<Value>) {
        static ENGINE: EngineFunction = EngineFunction::new("Selection", "remove", false);
        ENGINE.call::<One<()>>(&[&Into::<Value>::into(units)]).0
    }
    #[track_caller]
    pub fn toggle(unit: Entity) {
        static ENGINE: EngineFunction = EngineFunction::new("Selection", "toggle", false);
        ENGINE.call::<One<()>>(&[&unit]).0
    }
    /// what a double click compares: Selectable.type, else the content id, else the model
    #[track_caller]
    pub fn type_of(unit: Entity) -> String {
        static ENGINE: EngineFunction = EngineFunction::new("Selection", "type_of", false);
        ENGINE.call::<One<_>>(&[&unit]).0
    }
    /// the Selectable under a pixel of the view; the mouse by default
    #[track_caller]
    pub fn unit_at(x: impl MaybeNumber, y: impl MaybeNumber) -> Option<Entity> {
        static ENGINE: EngineFunction = EngineFunction::new("Selection", "unit_at", false);
        ENGINE.call::<One<_>>(&[&x, &y]).0
    }
    /// this team's units in a box of pixels
    #[track_caller]
    pub fn units_in_rect(x0: impl Number, y0: impl Number, x1: impl Number, y1: impl Number) -> Vec<Entity> {
        static ENGINE: EngineFunction = EngineFunction::new("Selection", "units_in_rect", false);
        ENGINE.call::<One<_>>(&[&x0, &y0, &x1, &y1]).0
    }
    /// a click; nothing under it clears
    #[track_caller]
    pub fn select_at(x: impl MaybeNumber, y: impl MaybeNumber, additive: impl Into<Option<bool>>) -> Option<Entity> {
        static ENGINE: EngineFunction = EngineFunction::new("Selection", "select_at", false);
        ENGINE.call::<One<_>>(&[&x, &y, &Into::<Option<bool>>::into(additive)]).0
    }
    #[track_caller]
    pub fn select_rect(x0: impl Number, y0: impl Number, x1: impl Number, y1: impl Number, additive: impl Into<Option<bool>>) -> Vec<Entity> {
        static ENGINE: EngineFunction = EngineFunction::new("Selection", "select_rect", false);
        ENGINE.call::<One<_>>(&[&x0, &y0, &x1, &y1, &Into::<Option<bool>>::into(additive)]).0
    }
    /// on screen unless on_screen is false
    #[track_caller]
    pub fn select_same_type(unit: Entity, on_screen: impl Into<Option<bool>>, additive: impl Into<Option<bool>>) -> Vec<Entity> {
        static ENGINE: EngineFunction = EngineFunction::new("Selection", "select_same_type", false);
        ENGINE.call::<One<_>>(&[&unit, &Into::<Option<bool>>::into(on_screen), &Into::<Option<bool>>::into(additive)]).0
    }
    /// control group n becomes the selection (Ctrl + number key)
    #[track_caller]
    pub fn assign_group(n: impl Integer) {
        static ENGINE: EngineFunction = EngineFunction::new("Selection", "assign_group", false);
        ENGINE.call::<One<()>>(&[&n]).0
    }
    #[track_caller]
    pub fn add_to_group(n: impl Integer) {
        static ENGINE: EngineFunction = EngineFunction::new("Selection", "add_to_group", false);
        ENGINE.call::<One<()>>(&[&n]).0
    }
    #[track_caller]
    pub fn group(n: impl Integer) -> Vec<Entity> {
        static ENGINE: EngineFunction = EngineFunction::new("Selection", "group", false);
        ENGINE.call::<One<_>>(&[&n]).0
    }
    #[track_caller]
    pub fn recall_group(n: impl Integer, focus_camera: impl Into<Option<bool>>) -> bool {
        static ENGINE: EngineFunction = EngineFunction::new("Selection", "recall_group", false);
        ENGINE.call::<One<_>>(&[&n, &Into::<Option<bool>>::into(focus_camera)]).0
    }
    /// x, z of the middle of the selection
    #[track_caller]
    pub fn center(units: Option<&[Entity]>) -> (Option<f64>, Option<f64>) {
        static ENGINE: EngineFunction = EngineFunction::new("Selection", "center", false);
        ENGINE.call(&[&units])
    }
    /// team, click_pixels, drag_pixels, double_click, rings, ring_color, groups
    #[track_caller]
    pub fn configure(options: impl Into<Value>) {
        static ENGINE: EngineFunction = EngineFunction::new("Selection", "configure", false);
        ENGINE.call::<One<()>>(&[&Into::<Value>::into(options)]).0
    }
    /// clicks, box dragging, double clicks, number keys and the rings under the selected
    #[track_caller]
    pub fn enable(options: impl Into<Value>) {
        static ENGINE: EngineFunction = EngineFunction::new("Selection", "enable", false);
        ENGINE.call::<One<()>>(&[&Into::<Value>::into(options)]).0
    }
    #[track_caller]
    pub fn disable() {
        static ENGINE: EngineFunction = EngineFunction::new("Selection", "disable", false);
        ENGINE.call::<One<()>>(&[]).0
    }
}

pub struct Orders;
impl Orders {
    /// arrive, retarget, attack_interval, spacing
    #[track_caller]
    pub fn configure(options: impl Into<Value>) {
        static ENGINE: EngineFunction = EngineFunction::new("Orders", "configure", false);
        ENGINE.call::<One<()>>(&[&Into::<Value>::into(options)]).0
    }
    /// n offsets { x, z } in a block, the middle one first
    #[track_caller]
    pub fn formation(n: impl Integer, spacing: impl MaybeNumber) -> Vec<Value> {
        static ENGINE: EngineFunction = EngineFunction::new("Orders", "formation", false);
        ENGINE.call::<One<_>>(&[&n, &spacing]).0
    }
    /// order = { kind = "move" | "attack" | "patrol" | "hold" | "stop", ... }; queued adds it to the end
    ///
    /// `units`: `entity | entity[]`
    #[track_caller]
    pub fn give(units: impl Into<Value>, order: impl Into<Value>, queued: impl Into<Option<bool>>) {
        static ENGINE: EngineFunction = EngineFunction::new("Orders", "give", false);
        ENGINE.call::<One<()>>(&[&Into::<Value>::into(units), &Into::<Value>::into(order), &Into::<Option<bool>>::into(queued)]).0
    }
    /// many units spread around the point (options.spread = false: not)
    ///
    /// `units`: `entity | entity[]`
    #[track_caller]
    pub fn r#move(units: impl Into<Value>, point: Vector3, queued: impl Into<Option<bool>>, options: impl Into<Value>) {
        static ENGINE: EngineFunction = EngineFunction::new("Orders", "move", false);
        ENGINE.call::<One<()>>(&[&Into::<Value>::into(units), &point, &Into::<Option<bool>>::into(queued), &Into::<Value>::into(options)]).0
    }
    /// options.range, options.interval; the event orders.attack fires in range
    ///
    /// `units`: `entity | entity[]`
    #[track_caller]
    pub fn attack(units: impl Into<Value>, target: Entity, queued: impl Into<Option<bool>>, options: impl Into<Value>) {
        static ENGINE: EngineFunction = EngineFunction::new("Orders", "attack", false);
        ENGINE.call::<One<()>>(&[&Into::<Value>::into(units), &target, &Into::<Option<bool>>::into(queued), &Into::<Value>::into(options)]).0
    }
    /// `units`: `entity | entity[]`
    #[track_caller]
    pub fn patrol(units: impl Into<Value>, points: &[Vector3], queued: impl Into<Option<bool>>) {
        static ENGINE: EngineFunction = EngineFunction::new("Orders", "patrol", false);
        ENGINE.call::<One<()>>(&[&Into::<Value>::into(units), &points, &Into::<Option<bool>>::into(queued)]).0
    }
    /// `units`: `entity | entity[]`
    #[track_caller]
    pub fn hold(units: impl Into<Value>, queued: impl Into<Option<bool>>) {
        static ENGINE: EngineFunction = EngineFunction::new("Orders", "hold", false);
        ENGINE.call::<One<()>>(&[&Into::<Value>::into(units), &Into::<Option<bool>>::into(queued)]).0
    }
    /// forgets every order
    ///
    /// `units`: `entity | entity[]`
    #[track_caller]
    pub fn stop(units: impl Into<Value>) {
        static ENGINE: EngineFunction = EngineFunction::new("Orders", "stop", false);
        ENGINE.call::<One<()>>(&[&Into::<Value>::into(units)]).0
    }
    #[track_caller]
    pub fn current(unit: Entity) -> Value {
        static ENGINE: EngineFunction = EngineFunction::new("Orders", "current", false);
        ENGINE.call::<One<_>>(&[&unit]).0
    }
    #[track_caller]
    pub fn queued(unit: Entity) -> Vec<Value> {
        static ENGINE: EngineFunction = EngineFunction::new("Orders", "queued", false);
        ENGINE.call::<One<_>>(&[&unit]).0
    }
    /// the current order and the queued ones
    #[track_caller]
    pub fn count(unit: Entity) -> i64 {
        static ENGINE: EngineFunction = EngineFunction::new("Orders", "count", false);
        ENGINE.call::<One<_>>(&[&unit]).0
    }
    /// the points its orders go to, as { x, y, z }
    #[track_caller]
    pub fn waypoints(unit: Entity) -> Vec<Value> {
        static ENGINE: EngineFunction = EngineFunction::new("Orders", "waypoints", false);
        ENGINE.call::<One<_>>(&[&unit]).0
    }
    /// right click orders the selection (shift queues); options.team, options.can_attack
    #[track_caller]
    pub fn enable(options: impl Into<Value>) {
        static ENGINE: EngineFunction = EngineFunction::new("Orders", "enable", false);
        ENGINE.call::<One<()>>(&[&Into::<Value>::into(options)]).0
    }
    #[track_caller]
    pub fn disable() {
        static ENGINE: EngineFunction = EngineFunction::new("Orders", "disable", false);
        ENGINE.call::<One<()>>(&[]).0
    }
    /// a mark on the ground where the selected are going
    #[track_caller]
    pub fn show_markers(on: impl Into<Option<bool>>) {
        static ENGINE: EngineFunction = EngineFunction::new("Orders", "show_markers", false);
        ENGINE.call::<One<()>>(&[&Into::<Option<bool>>::into(on)]).0
    }
}

pub struct Placement;
impl Placement {
    /// cell (metres), origin, max_slope (degrees), max_height_diff, team, good, bad (colours)
    #[track_caller]
    pub fn setup(options: impl Into<Value>) -> Value {
        static ENGINE: EngineFunction = EngineFunction::new("Placement", "setup", false);
        ENGINE.call::<One<_>>(&[&Into::<Value>::into(options)]).0
    }
    /// the grid cell under a world point
    #[track_caller]
    pub fn snap(point: Vector3) -> (i64, i64) {
        static ENGINE: EngineFunction = EngineFunction::new("Placement", "snap", false);
        ENGINE.call(&[&point])
    }
    /// the corner cell that centres the footprint on the point
    #[track_caller]
    pub fn cell_for(def: impl Into<Value>, point: Vector3, rotation: impl MaybeInteger) -> (i64, i64) {
        static ENGINE: EngineFunction = EngineFunction::new("Placement", "cell_for", false);
        ENGINE.call(&[&Into::<Value>::into(def), &point, &rotation])
    }
    #[track_caller]
    pub fn center(def: impl Into<Value>, x: impl Integer, y: impl Integer, rotation: impl MaybeInteger) -> Vector3 {
        static ENGINE: EngineFunction = EngineFunction::new("Placement", "center", false);
        ENGINE.call::<One<_>>(&[&Into::<Value>::into(def), &x, &y, &rotation]).0
    }
    #[track_caller]
    pub fn cells(def: impl Into<Value>, x: impl Integer, y: impl Integer, rotation: impl MaybeInteger) -> Vec<Value> {
        static ENGINE: EngineFunction = EngineFunction::new("Placement", "cells", false);
        ENGINE.call::<One<_>>(&[&Into::<Value>::into(def), &x, &y, &rotation]).0
    }
    #[track_caller]
    pub fn occupant(x: impl Integer, y: impl Integer) -> Option<Entity> {
        static ENGINE: EngineFunction = EngineFunction::new("Placement", "occupant", false);
        ENGINE.call::<One<_>>(&[&x, &y]).0
    }
    /// for buildings the scene already has
    #[track_caller]
    pub fn occupy(building: Entity, x: impl Integer, y: impl Integer, w: impl MaybeInteger, h: impl MaybeInteger) {
        static ENGINE: EngineFunction = EngineFunction::new("Placement", "occupy", false);
        ENGINE.call::<One<()>>(&[&building, &x, &y, &w, &h]).0
    }
    #[track_caller]
    pub fn release(building: Entity) {
        static ENGINE: EngineFunction = EngineFunction::new("Placement", "release", false);
        ENGINE.call::<One<()>>(&[&building]).0
    }
    #[track_caller]
    pub fn clear() {
        static ENGINE: EngineFunction = EngineFunction::new("Placement", "clear", false);
        ENGINE.call::<One<()>>(&[]).0
    }
    /// false and "outside", "blocked", "steep", "uneven", "unexplored" or the check's reason
    #[track_caller]
    pub fn can_place(def: impl Into<Value>, x: impl Integer, y: impl Integer, rotation: impl MaybeInteger) -> (bool, Option<String>) {
        static ENGINE: EngineFunction = EngineFunction::new("Placement", "can_place", false);
        ENGINE.call(&[&Into::<Value>::into(def), &x, &y, &rotation])
    }
    /// no preview and no checking
    #[track_caller]
    pub fn place(def: impl Into<Value>, x: impl Integer, y: impl Integer, rotation: impl MaybeInteger) -> Option<Entity> {
        static ENGINE: EngineFunction = EngineFunction::new("Placement", "place", false);
        ENGINE.call::<One<_>>(&[&Into::<Value>::into(def), &x, &y, &rotation]).0
    }
    /// a preview follows the mouse; click places, R turns, right click or Escape cancels
    #[track_caller]
    pub fn start(def: impl Into<Value>) {
        static ENGINE: EngineFunction = EngineFunction::new("Placement", "start", false);
        ENGINE.call::<One<()>>(&[&Into::<Value>::into(def)]).0
    }
    #[track_caller]
    pub fn cancel() {
        static ENGINE: EngineFunction = EngineFunction::new("Placement", "cancel", false);
        ENGINE.call::<One<()>>(&[]).0
    }
    #[track_caller]
    pub fn active() -> Value {
        static ENGINE: EngineFunction = EngineFunction::new("Placement", "active", false);
        ENGINE.call::<One<_>>(&[]).0
    }
    #[track_caller]
    pub fn rotate(quarter_turns: impl MaybeInteger) {
        static ENGINE: EngineFunction = EngineFunction::new("Placement", "rotate", false);
        ENGINE.call::<One<()>>(&[&quarter_turns]).0
    }
    #[track_caller]
    pub fn rotation() -> i64 {
        static ENGINE: EngineFunction = EngineFunction::new("Placement", "rotation", false);
        ENGINE.call::<One<_>>(&[]).0
    }
    /// moves the preview to a cell without the mouse
    #[track_caller]
    pub fn preview(x: impl Integer, y: impl Integer) -> (bool, Option<String>) {
        static ENGINE: EngineFunction = EngineFunction::new("Placement", "preview", false);
        ENGINE.call(&[&x, &y])
    }
    /// places the preview where it is, if it fits
    #[track_caller]
    pub fn confirm() -> Option<Entity> {
        static ENGINE: EngineFunction = EngineFunction::new("Placement", "confirm", false);
        ENGINE.call::<One<_>>(&[]).0
    }
}

pub struct UI;
impl UI {
    /// an element by name, or a path from a root: "HUD/Score"
    #[track_caller]
    pub fn find(path: impl Str) -> Option<Entity> {
        static ENGINE: EngineFunction = EngineFunction::new("UI", "find", false);
        ENGINE.call::<One<_>>(&[&path]).0
    }
    #[track_caller]
    pub fn text(element: Entity) -> String {
        static ENGINE: EngineFunction = EngineFunction::new("UI", "text", false);
        ENGINE.call::<One<_>>(&[&element]).0
    }
    #[track_caller]
    pub fn set_text(element: Entity, text: impl Str) {
        static ENGINE: EngineFunction = EngineFunction::new("UI", "set_text", false);
        ENGINE.call::<One<()>>(&[&element, &text]).0
    }
    #[track_caller]
    pub fn show(element: Entity, on: impl Into<Option<bool>>) {
        static ENGINE: EngineFunction = EngineFunction::new("UI", "show", false);
        ENGINE.call::<One<()>>(&[&element, &Into::<Option<bool>>::into(on)]).0
    }
    #[track_caller]
    pub fn hide(element: Entity) {
        static ENGINE: EngineFunction = EngineFunction::new("UI", "hide", false);
        ENGINE.call::<One<()>>(&[&element]).0
    }
    #[track_caller]
    pub fn visible(element: Entity) -> bool {
        static ENGINE: EngineFunction = EngineFunction::new("UI", "visible", false);
        ENGINE.call::<One<_>>(&[&element]).0
    }
    /// in canvas units
    #[track_caller]
    pub fn rect(element: Entity) -> UIRect {
        static ENGINE: EngineFunction = EngineFunction::new("UI", "rect", false);
        ENGINE.call::<One<_>>(&[&element]).0
    }
    /// gives a TextBox the keyboard; nothing: takes it back
    #[track_caller]
    pub fn focus(element: impl Into<Option<Entity>>) {
        static ENGINE: EngineFunction = EngineFunction::new("UI", "focus", false);
        ENGINE.call::<One<()>>(&[&Into::<Option<Entity>>::into(element)]).0
    }
    #[track_caller]
    pub fn focused() -> Option<Entity> {
        static ENGINE: EngineFunction = EngineFunction::new("UI", "focused", false);
        ENGINE.call::<One<_>>(&[]).0
    }
    /// the UI took the mouse
    #[track_caller]
    pub fn wants_mouse() -> bool {
        static ENGINE: EngineFunction = EngineFunction::new("UI", "wants_mouse", false);
        ENGINE.call::<One<_>>(&[]).0
    }
    /// something is being typed in
    #[track_caller]
    pub fn wants_keyboard() -> bool {
        static ENGINE: EngineFunction = EngineFunction::new("UI", "wants_keyboard", false);
        ENGINE.call::<One<_>>(&[]).0
    }
    /// the Button was pressed this frame
    #[track_caller]
    pub fn pressed(element: impl Into<Option<Entity>>) -> bool {
        static ENGINE: EngineFunction = EngineFunction::new("UI", "pressed", false);
        ENGINE.call::<One<_>>(&[&Into::<Option<Entity>>::into(element)]).0
    }
    /// "Canvas", "Label", "Button", "TextBox", "Image", "Panel", "CheckBox", "Slider", "ProgressBar", "Column", "Row", "Grid" ...
    #[track_caller]
    pub fn create(kind: impl Str, name: impl MaybeStr, parent: impl Into<Option<Entity>>) -> Entity {
        static ENGINE: EngineFunction = EngineFunction::new("UI", "create", false);
        ENGINE.call::<One<_>>(&[&kind, &name, &Into::<Option<Entity>>::into(parent)]).0
    }
    /// "pressed", "toggled", "text_changed", "value_changed" ...
    ///
    /// `handler`: `function(element: entity, value: any)`
    #[track_caller]
    pub fn connect<A2>(element: Entity, event: impl Str, handler: impl IntoFunction<A2>) {
        static ENGINE: EngineFunction = EngineFunction::new("UI", "connect", false);
        ENGINE.call::<One<()>>(&[&element, &event, &handler.into_function()]).0
    }
    /// the mouse in the element's own space
    #[track_caller]
    pub fn mouse(element: Entity) -> (Option<f64>, Option<f64>) {
        static ENGINE: EngineFunction = EngineFunction::new("UI", "mouse", false);
        ENGINE.call(&[&element])
    }
    /// the element under the mouse
    #[track_caller]
    pub fn pick() -> Option<Entity> {
        static ENGINE: EngineFunction = EngineFunction::new("UI", "pick", false);
        ENGINE.call::<One<_>>(&[]).0
    }
    /// even over the UI
    #[track_caller]
    pub fn mouse_down(button: impl MaybeInteger) -> bool {
        static ENGINE: EngineFunction = EngineFunction::new("UI", "mouse_down", false);
        ENGINE.call::<One<_>>(&[&button]).0
    }
    /// wheel turns this frame, when over the UI
    #[track_caller]
    pub fn wheel() -> f64 {
        static ENGINE: EngineFunction = EngineFunction::new("UI", "wheel", false);
        ENGINE.call::<One<_>>(&[]).0
    }
    /// tween(e, "Control.modulate.a", 0, 0.3)
    #[track_caller]
    pub fn tween(element: Entity, property: impl Str, to: impl Number, seconds: impl MaybeNumber, ease: impl MaybeStr, delay: impl MaybeNumber) -> Option<Entity> {
        static ENGINE: EngineFunction = EngineFunction::new("UI", "tween", false);
        ENGINE.call::<One<_>>(&[&element, &property, &to, &seconds, &ease, &delay]).0
    }
    #[track_caller]
    pub fn stop_tweens(element: Entity) {
        static ENGINE: EngineFunction = EngineFunction::new("UI", "stop_tweens", false);
        ENGINE.call::<One<()>>(&[&element]).0
    }
    #[track_caller]
    pub fn translate(key: impl Str) -> String {
        static ENGINE: EngineFunction = EngineFunction::new("UI", "translate", false);
        ENGINE.call::<One<_>>(&[&key]).0
    }
    #[track_caller]
    pub fn set_language(name: impl Str) -> bool {
        static ENGINE: EngineFunction = EngineFunction::new("UI", "set_language", false);
        ENGINE.call::<One<_>>(&[&name]).0
    }
    #[track_caller]
    pub fn language() -> String {
        static ENGINE: EngineFunction = EngineFunction::new("UI", "language", false);
        ENGINE.call::<One<_>>(&[]).0
    }
    #[track_caller]
    pub fn languages() -> Vec<String> {
        static ENGINE: EngineFunction = EngineFunction::new("UI", "languages", false);
        ENGINE.call::<One<_>>(&[]).0
    }
    #[track_caller]
    pub fn load_strings(path: impl Str) -> bool {
        static ENGINE: EngineFunction = EngineFunction::new("UI", "load_strings", false);
        ENGINE.call::<One<_>>(&[&path]).0
    }
    /// the element keys and gamepads are on; sets it when given
    #[track_caller]
    pub fn navigation_focus(element: impl Into<Option<Entity>>) -> Option<Entity> {
        static ENGINE: EngineFunction = EngineFunction::new("UI", "navigation_focus", false);
        ENGINE.call::<One<_>>(&[&Into::<Option<Entity>>::into(element)]).0
    }
    #[track_caller]
    pub fn open(dropdown: Entity, on: impl Into<Option<bool>>) {
        static ENGINE: EngineFunction = EngineFunction::new("UI", "open", false);
        ENGINE.call::<One<()>>(&[&dropdown, &Into::<Option<bool>>::into(on)]).0
    }
    /// a ListBox's, Dropdown's or Tabs' picked line, from 0; -1: none
    #[track_caller]
    pub fn selected(element: Entity) -> i64 {
        static ENGINE: EngineFunction = EngineFunction::new("UI", "selected", false);
        ENGINE.call::<One<_>>(&[&element]).0
    }
    #[track_caller]
    pub fn select(element: Entity, index: impl Integer) {
        static ENGINE: EngineFunction = EngineFunction::new("UI", "select", false);
        ENGINE.call::<One<()>>(&[&element, &index]).0
    }
    #[track_caller]
    pub fn items(element: Entity) -> Vec<String> {
        static ENGINE: EngineFunction = EngineFunction::new("UI", "items", false);
        ENGINE.call::<One<_>>(&[&element]).0
    }
    #[track_caller]
    pub fn set_items(element: Entity, items: &[impl Str]) {
        static ENGINE: EngineFunction = EngineFunction::new("UI", "set_items", false);
        ENGINE.call::<One<()>>(&[&element, &items]).0
    }
    /// the mouse in the game's pixels (what Physics.pick uses); nil when it is outside the view
    #[track_caller]
    pub fn mouse_position() -> (Option<f64>, Option<f64>) {
        static ENGINE: EngineFunction = EngineFunction::new("UI", "mouse_position", false);
        ENGINE.call(&[])
    }
    /// entities (with a Model, or that component) whose position is in a screen rectangle: a box dragged over units
    #[track_caller]
    pub fn entities_in_rect(x: impl Number, y: impl Number, w: impl Number, h: impl Number, component: impl MaybeStr) -> Vec<Entity> {
        static ENGINE: EngineFunction = EngineFunction::new("UI", "entities_in_rect", false);
        ENGINE.call::<One<_>>(&[&x, &y, &w, &h, &component]).0
    }
    /// a DataTable: how many rows the game has
    #[track_caller]
    pub fn set_row_count(table: Entity, rows: impl Integer) {
        static ENGINE: EngineFunction = EngineFunction::new("UI", "set_row_count", false);
        ENGINE.call::<One<()>>(&[&table, &rows]).0
    }
    /// the rows from 'first' (0-based, up to 512), each a list of values
    #[track_caller]
    pub fn set_cells(table: Entity, first: impl Integer, rows: &[Vec<Value>]) {
        static ENGINE: EngineFunction = EngineFunction::new("UI", "set_cells", false);
        ENGINE.call::<One<()>>(&[&table, &first, &rows]).0
    }
    /// the first row showing and how many
    #[track_caller]
    pub fn view(table: Entity) -> (i64, i64) {
        static ENGINE: EngineFunction = EngineFunction::new("UI", "view", false);
        ENGINE.call(&[&table])
    }
    /// the column its title click picked (-1 none) and whether it is descending
    #[track_caller]
    pub fn sort(table: Entity) -> (i64, bool) {
        static ENGINE: EngineFunction = EngineFunction::new("UI", "sort", false);
        ENGINE.call(&[&table])
    }
    /// a NodeView: {id, x, y, w, h, text, color={r,g,b}} and {from, to, color}
    #[track_caller]
    pub fn set_nodes(view: Entity, nodes: &[Value], links: Option<&[Value]>) {
        static ENGINE: EngineFunction = EngineFunction::new("UI", "set_nodes", false);
        ENGINE.call::<One<()>>(&[&view, &nodes, &links]).0
    }
    /// pans and zooms to show every node
    #[track_caller]
    pub fn frame_nodes(view: Entity) {
        static ENGINE: EngineFunction = EngineFunction::new("UI", "frame_nodes", false);
        ENGINE.call::<One<()>>(&[&view]).0
    }
    /// a LineChart's series 1 to 8; up to a million values
    #[track_caller]
    pub fn set_series(chart: Entity, index: impl Integer, values: &[f64], name: impl MaybeStr, color: Option<&[i64]>) {
        static ENGINE: EngineFunction = EngineFunction::new("UI", "set_series", false);
        ENGINE.call::<One<()>>(&[&chart, &index, &values, &name, &color]).0
    }
}

#[derive(Clone, Debug, Default, PartialEq)]
pub struct UIRect {
    pub x: f64,
    pub y: f64,
    pub w: f64,
    pub h: f64,
}
impl Give for UIRect {
    fn put(&self, r: &mut Row) {
        r.start();
        r.field("x", &self.x);
        r.field("y", &self.y);
        r.field("w", &self.w);
        r.field("h", &self.h);
        r.end();
    }
}
impl Take for UIRect {
    fn take(v: &RawValue) -> Self {
        let mut to = Self::default();
        each_field(v, |name, item| match name {
            "x" => to.x = Take::take(item),
            "y" => to.y = Take::take(item),
            "w" => to.w = Take::take(item),
            "h" => to.h = Take::take(item),
            _ => {}
        });
        to
    }
}

pub struct Widgets;
impl Widgets {
    #[track_caller]
    pub fn tooltip(canvas: Entity) -> Tooltip {
        static ENGINE: EngineFunction = EngineFunction::new("Widgets", "tooltip", false);
        ENGINE.call::<One<_>>(&[&canvas]).0
    }
    #[track_caller]
    pub fn window(parent: Entity, title: impl Str, x: impl Number, y: impl Number, w: impl Number, h: impl Number) -> WidgetWindow {
        static ENGINE: EngineFunction = EngineFunction::new("Widgets", "window", false);
        ENGINE.call::<One<_>>(&[&parent, &title, &x, &y, &w, &h]).0
    }
    /// shows an Inventory's slots; stacks can be dragged
    #[track_caller]
    pub fn item_grid(parent: Entity, inventory: &InventoryObject, options: impl Into<Value>) -> Value {
        static ENGINE: EngineFunction = EngineFunction::new("Widgets", "item_grid", false);
        ENGINE.call::<One<_>>(&[&parent, &inventory, &Into::<Value>::into(options)]).0
    }
    #[track_caller]
    pub fn scroll_list(parent: Entity, x: impl Number, y: impl Number, w: impl Number, h: impl Number, row_height: impl MaybeNumber) -> ScrollList {
        static ENGINE: EngineFunction = EngineFunction::new("Widgets", "scroll_list", false);
        ENGINE.call::<One<_>>(&[&parent, &x, &y, &w, &h, &row_height]).0
    }
    #[track_caller]
    pub fn dialogue_box(parent: Entity, options: impl Into<Value>) -> DialogueBox {
        static ENGINE: EngineFunction = EngineFunction::new("Widgets", "dialogue_box", false);
        ENGINE.call::<One<_>>(&[&parent, &Into::<Value>::into(options)]).0
    }
    #[track_caller]
    pub fn shop_screen(parent: Entity, shop: &ShopObject, inventory: &InventoryObject, tooltip: Option<&Tooltip>) -> Value {
        static ENGINE: EngineFunction = EngineFunction::new("Widgets", "shop_screen", false);
        ENGINE.call::<One<_>>(&[&parent, &shop, &inventory, &tooltip]).0
    }
}

#[derive(Clone, Debug, Default, PartialEq)]
pub struct Tooltip(pub Object);
impl std::ops::Deref for Tooltip { type Target = Object; fn deref(&self) -> &Object { &self.0 } }
impl Give for Tooltip { fn put(&self, r: &mut Row) { self.0.put(r) } }
impl Take for Tooltip { fn take(v: &RawValue) -> Self { Tooltip(Take::take(v)) } }
impl From<Tooltip> for Value { fn from(v: Tooltip) -> Value { v.0.into() } }
impl Tooltip {
    /// follows the mouse unless given a rect
    #[track_caller]
    pub fn show(&self, text: impl Str, rect: impl Into<Option<UIRect>>) {
        static ENGINE: EngineFunction = EngineFunction::new("Tooltip", "show", false);
        ENGINE.call_on::<One<()>>(&self.0, &[&text, &Into::<Option<UIRect>>::into(rect)]).0
    }
    #[track_caller]
    pub fn hide(&self) {
        static ENGINE: EngineFunction = EngineFunction::new("Tooltip", "hide", false);
        ENGINE.call_on::<One<()>>(&self.0, &[]).0
    }
}

#[derive(Clone, Debug, Default, PartialEq)]
pub struct WidgetWindow {
    pub root: Entity,
    /// put your own elements under it
    pub body: Entity,
    pub close: Entity,
    pub title: Entity,
}
impl Give for WidgetWindow {
    fn put(&self, r: &mut Row) {
        r.start();
        r.field("root", &self.root);
        r.field("body", &self.body);
        r.field("close", &self.close);
        r.field("title", &self.title);
        r.end();
    }
}
impl Take for WidgetWindow {
    fn take(v: &RawValue) -> Self {
        let mut to = Self::default();
        each_field(v, |name, item| match name {
            "root" => to.root = Take::take(item),
            "body" => to.body = Take::take(item),
            "close" => to.close = Take::take(item),
            "title" => to.title = Take::take(item),
            _ => {}
        });
        to
    }
}

#[derive(Clone, Debug, Default, PartialEq)]
pub struct ScrollList(pub Object);
impl std::ops::Deref for ScrollList { type Target = Object; fn deref(&self) -> &Object { &self.0 } }
impl Give for ScrollList { fn put(&self, r: &mut Row) { self.0.put(r) } }
impl Take for ScrollList { fn take(v: &RawValue) -> Self { ScrollList(Take::take(v)) } }
impl From<ScrollList> for Value { fn from(v: ScrollList) -> Value { v.0.into() } }
impl ScrollList {
    /// `on_press`: `function()`
    #[track_caller]
    pub fn add(&self, text: impl Str, on_press: impl Into<Option<Function>>) -> Entity {
        static ENGINE: EngineFunction = EngineFunction::new("ScrollList", "add", false);
        ENGINE.call_on::<One<_>>(&self.0, &[&text, &Into::<Option<Function>>::into(on_press)]).0
    }
    #[track_caller]
    pub fn clear(&self) {
        static ENGINE: EngineFunction = EngineFunction::new("ScrollList", "clear", false);
        ENGINE.call_on::<One<()>>(&self.0, &[]).0
    }
    #[track_caller]
    pub fn scroll_to(&self, row: impl Integer) {
        static ENGINE: EngineFunction = EngineFunction::new("ScrollList", "scroll_to", false);
        ENGINE.call_on::<One<()>>(&self.0, &[&row]).0
    }
}

#[derive(Clone, Debug, Default, PartialEq)]
pub struct DialogueBox(pub Object);
impl std::ops::Deref for DialogueBox { type Target = Object; fn deref(&self) -> &Object { &self.0 } }
impl Give for DialogueBox { fn put(&self, r: &mut Row) { self.0.put(r) } }
impl Take for DialogueBox { fn take(v: &RawValue) -> Self { DialogueBox(Take::take(v)) } }
impl From<DialogueBox> for Value { fn from(v: DialogueBox) -> Value { v.0.into() } }
impl DialogueBox {
    #[track_caller]
    pub fn show(&self, runner: &DialogueRunner) {
        static ENGINE: EngineFunction = EngineFunction::new("DialogueBox", "show", false);
        ENGINE.call_on::<One<()>>(&self.0, &[&runner]).0
    }
}

impl World {
    /// a bare entity
    #[track_caller]
    pub fn create(self) -> Entity {
        static ENGINE: EngineFunction = EngineFunction::new("world", "create", false);
        ENGINE.call::<One<_>>(&[]).0
    }
    /// a scene entity, with Name, Transform and Hierarchy
    #[track_caller]
    pub fn spawn(self, name: impl MaybeStr, parent: impl Into<Option<Entity>>) -> Entity {
        static ENGINE: EngineFunction = EngineFunction::new("world", "spawn", false);
        ENGINE.call::<One<_>>(&[&name, &Into::<Option<Entity>>::into(parent)]).0
    }
    /// a scene entity goes with everything under it
    #[track_caller]
    pub fn destroy(self, entity: impl Into<Option<Entity>>) {
        static ENGINE: EngineFunction = EngineFunction::new("world", "destroy", false);
        ENGINE.call::<One<()>>(&[&Into::<Option<Entity>>::into(entity)]).0
    }
    #[track_caller]
    pub fn alive(self, entity: impl Into<Option<Entity>>) -> bool {
        static ENGINE: EngineFunction = EngineFunction::new("world", "alive", false);
        ENGINE.call::<One<_>>(&[&Into::<Option<Entity>>::into(entity)]).0
    }
    #[track_caller]
    pub fn has_named(self, entity: impl Into<Option<Entity>>, r#type: impl Str) -> bool {
        static ENGINE: EngineFunction = EngineFunction::new("world", "has", false);
        ENGINE.call::<One<_>>(&[&Into::<Option<Entity>>::into(entity), &r#type]).0
    }
    #[track_caller]
    pub fn remove_named(self, entity: impl Into<Option<Entity>>, r#type: impl Str) {
        static ENGINE: EngineFunction = EngineFunction::new("world", "remove", false);
        ENGINE.call::<One<()>>(&[&Into::<Option<Entity>>::into(entity), &r#type]).0
    }
    /// how many entities have it
    #[track_caller]
    pub fn count_named(self, r#type: impl Str) -> i64 {
        static ENGINE: EngineFunction = EngineFunction::new("world", "count", false);
        ENGINE.call::<One<_>>(&[&r#type]).0
    }
    #[track_caller]
    pub fn name(self, entity: impl Into<Option<Entity>>) -> String {
        static ENGINE: EngineFunction = EngineFunction::new("world", "name", false);
        ENGINE.call::<One<_>>(&[&Into::<Option<Entity>>::into(entity)]).0
    }
    #[track_caller]
    pub fn set_name(self, entity: Entity, name: impl Str) {
        static ENGINE: EngineFunction = EngineFunction::new("world", "set_name", false);
        ENGINE.call::<One<()>>(&[&entity, &name]).0
    }
    #[track_caller]
    pub fn parent(self, entity: impl Into<Option<Entity>>) -> Option<Entity> {
        static ENGINE: EngineFunction = EngineFunction::new("world", "parent", false);
        ENGINE.call::<One<_>>(&[&Into::<Option<Entity>>::into(entity)]).0
    }
    /// no entity: the roots
    #[track_caller]
    pub fn children(self, entity: impl Into<Option<Entity>>) -> Vec<Entity> {
        static ENGINE: EngineFunction = EngineFunction::new("world", "children", false);
        ENGINE.call::<One<_>>(&[&Into::<Option<Entity>>::into(entity)]).0
    }
    #[track_caller]
    pub fn set_parent(self, entity: Entity, parent: impl Into<Option<Entity>>, keep_world_position: impl Into<Option<bool>>) -> bool {
        static ENGINE: EngineFunction = EngineFunction::new("world", "set_parent", false);
        ENGINE.call::<One<_>>(&[&entity, &Into::<Option<Entity>>::into(parent), &Into::<Option<bool>>::into(keep_world_position)]).0
    }
    /// in the world
    #[track_caller]
    pub fn position(self, entity: Entity) -> Vector3 {
        static ENGINE: EngineFunction = EngineFunction::new("world", "position", false);
        ENGINE.call::<One<_>>(&[&entity]).0
    }
    /// moves it there, wherever its parent is
    #[track_caller]
    pub fn set_position(self, entity: Entity, position: Vector3) {
        static ENGINE: EngineFunction = EngineFunction::new("world", "set_position", false);
        ENGINE.call::<One<()>>(&[&entity, &position]).0
    }
}

/// button codes for Input
pub mod Mouse {
    use crate::value::Constant;
    pub const LEFT: Constant = Constant { module: "Mouse", name: "LEFT" };
    pub const RIGHT: Constant = Constant { module: "Mouse", name: "RIGHT" };
    pub const MIDDLE: Constant = Constant { module: "Mouse", name: "MIDDLE" };
}

/// key codes for Input
pub mod Key {
    use crate::value::Constant;
    pub const SPACE: Constant = Constant { module: "Key", name: "SPACE" };
    pub const ESCAPE: Constant = Constant { module: "Key", name: "ESCAPE" };
    pub const ENTER: Constant = Constant { module: "Key", name: "ENTER" };
    pub const TAB: Constant = Constant { module: "Key", name: "TAB" };
    pub const BACKSPACE: Constant = Constant { module: "Key", name: "BACKSPACE" };
    pub const LEFT_SHIFT: Constant = Constant { module: "Key", name: "LEFT_SHIFT" };
    pub const RIGHT_SHIFT: Constant = Constant { module: "Key", name: "RIGHT_SHIFT" };
    pub const LEFT_CONTROL: Constant = Constant { module: "Key", name: "LEFT_CONTROL" };
    pub const RIGHT_CONTROL: Constant = Constant { module: "Key", name: "RIGHT_CONTROL" };
    pub const LEFT_ALT: Constant = Constant { module: "Key", name: "LEFT_ALT" };
    pub const RIGHT_ALT: Constant = Constant { module: "Key", name: "RIGHT_ALT" };
    pub const UP: Constant = Constant { module: "Key", name: "UP" };
    pub const DOWN: Constant = Constant { module: "Key", name: "DOWN" };
    pub const LEFT: Constant = Constant { module: "Key", name: "LEFT" };
    pub const RIGHT: Constant = Constant { module: "Key", name: "RIGHT" };
    pub const F1: Constant = Constant { module: "Key", name: "F1" };
    pub const F2: Constant = Constant { module: "Key", name: "F2" };
    pub const F3: Constant = Constant { module: "Key", name: "F3" };
    pub const F4: Constant = Constant { module: "Key", name: "F4" };
    pub const F5: Constant = Constant { module: "Key", name: "F5" };
    pub const F6: Constant = Constant { module: "Key", name: "F6" };
    pub const F7: Constant = Constant { module: "Key", name: "F7" };
    pub const F8: Constant = Constant { module: "Key", name: "F8" };
    pub const F9: Constant = Constant { module: "Key", name: "F9" };
    pub const F10: Constant = Constant { module: "Key", name: "F10" };
    pub const F11: Constant = Constant { module: "Key", name: "F11" };
    pub const F12: Constant = Constant { module: "Key", name: "F12" };
    pub const A: Constant = Constant { module: "Key", name: "A" };
    pub const B: Constant = Constant { module: "Key", name: "B" };
    pub const C: Constant = Constant { module: "Key", name: "C" };
    pub const D: Constant = Constant { module: "Key", name: "D" };
    pub const E: Constant = Constant { module: "Key", name: "E" };
    pub const F: Constant = Constant { module: "Key", name: "F" };
    pub const G: Constant = Constant { module: "Key", name: "G" };
    pub const H: Constant = Constant { module: "Key", name: "H" };
    pub const I: Constant = Constant { module: "Key", name: "I" };
    pub const J: Constant = Constant { module: "Key", name: "J" };
    pub const K: Constant = Constant { module: "Key", name: "K" };
    pub const L: Constant = Constant { module: "Key", name: "L" };
    pub const M: Constant = Constant { module: "Key", name: "M" };
    pub const N: Constant = Constant { module: "Key", name: "N" };
    pub const O: Constant = Constant { module: "Key", name: "O" };
    pub const P: Constant = Constant { module: "Key", name: "P" };
    pub const Q: Constant = Constant { module: "Key", name: "Q" };
    pub const R: Constant = Constant { module: "Key", name: "R" };
    pub const S: Constant = Constant { module: "Key", name: "S" };
    pub const T: Constant = Constant { module: "Key", name: "T" };
    pub const U: Constant = Constant { module: "Key", name: "U" };
    pub const V: Constant = Constant { module: "Key", name: "V" };
    pub const W: Constant = Constant { module: "Key", name: "W" };
    pub const X: Constant = Constant { module: "Key", name: "X" };
    pub const Y: Constant = Constant { module: "Key", name: "Y" };
    pub const Z: Constant = Constant { module: "Key", name: "Z" };
    pub const _0: Constant = Constant { module: "Key", name: "0" };
    pub const _1: Constant = Constant { module: "Key", name: "1" };
    pub const _2: Constant = Constant { module: "Key", name: "2" };
    pub const _3: Constant = Constant { module: "Key", name: "3" };
    pub const _4: Constant = Constant { module: "Key", name: "4" };
    pub const _5: Constant = Constant { module: "Key", name: "5" };
    pub const _6: Constant = Constant { module: "Key", name: "6" };
    pub const _7: Constant = Constant { module: "Key", name: "7" };
    pub const _8: Constant = Constant { module: "Key", name: "8" };
    pub const _9: Constant = Constant { module: "Key", name: "9" };
}

/// codes for Input.AddAction and Input.Rebind; keys are Key.W as they are
pub mod Bind {
    use crate::value::Constant;
    pub const MOUSE_LEFT: Constant = Constant { module: "Bind", name: "MOUSE_LEFT" };
    pub const MOUSE_RIGHT: Constant = Constant { module: "Bind", name: "MOUSE_RIGHT" };
    pub const MOUSE_MIDDLE: Constant = Constant { module: "Bind", name: "MOUSE_MIDDLE" };
    pub const PAD_UP: Constant = Constant { module: "Bind", name: "PAD_UP" };
    pub const PAD_RIGHT: Constant = Constant { module: "Bind", name: "PAD_RIGHT" };
    pub const PAD_DOWN: Constant = Constant { module: "Bind", name: "PAD_DOWN" };
    pub const PAD_LEFT: Constant = Constant { module: "Bind", name: "PAD_LEFT" };
    pub const PAD_Y: Constant = Constant { module: "Bind", name: "PAD_Y" };
    pub const PAD_B: Constant = Constant { module: "Bind", name: "PAD_B" };
    pub const PAD_A: Constant = Constant { module: "Bind", name: "PAD_A" };
    pub const PAD_X: Constant = Constant { module: "Bind", name: "PAD_X" };
    pub const PAD_LB: Constant = Constant { module: "Bind", name: "PAD_LB" };
    pub const PAD_LT: Constant = Constant { module: "Bind", name: "PAD_LT" };
    pub const PAD_RB: Constant = Constant { module: "Bind", name: "PAD_RB" };
    pub const PAD_RT: Constant = Constant { module: "Bind", name: "PAD_RT" };
    pub const PAD_BACK: Constant = Constant { module: "Bind", name: "PAD_BACK" };
    pub const PAD_GUIDE: Constant = Constant { module: "Bind", name: "PAD_GUIDE" };
    pub const PAD_START: Constant = Constant { module: "Bind", name: "PAD_START" };
    pub const PAD_LSTICK: Constant = Constant { module: "Bind", name: "PAD_LSTICK" };
    pub const PAD_RSTICK: Constant = Constant { module: "Bind", name: "PAD_RSTICK" };
    pub const LEFT_STICK_LEFT: Constant = Constant { module: "Bind", name: "LEFT_STICK_LEFT" };
    pub const LEFT_STICK_RIGHT: Constant = Constant { module: "Bind", name: "LEFT_STICK_RIGHT" };
    pub const LEFT_STICK_UP: Constant = Constant { module: "Bind", name: "LEFT_STICK_UP" };
    pub const LEFT_STICK_DOWN: Constant = Constant { module: "Bind", name: "LEFT_STICK_DOWN" };
    pub const RIGHT_STICK_LEFT: Constant = Constant { module: "Bind", name: "RIGHT_STICK_LEFT" };
    pub const RIGHT_STICK_RIGHT: Constant = Constant { module: "Bind", name: "RIGHT_STICK_RIGHT" };
    pub const RIGHT_STICK_UP: Constant = Constant { module: "Bind", name: "RIGHT_STICK_UP" };
    pub const RIGHT_STICK_DOWN: Constant = Constant { module: "Bind", name: "RIGHT_STICK_DOWN" };
}

/// The script of an entity. The engine calls the functions it has.
#[allow(unused_variables)]
pub trait EntityScript: Sized + 'static {
    /// Makes the script's object, for the entity it is on
    fn new(entity: Entity) -> Self;
    /// the host set or changed a named value of this entity
    fn on_network_changed(&mut self, name: &str, value: &Value, old: &Value) { missing() }
    /// once, before the first update
    fn start(&mut self) { missing() }
    /// every frame; dt is in seconds
    fn update(&mut self, dt: f32) { missing() }
    /// the entity went, or its script was removed or turned off
    fn stop(&mut self) { missing() }
    /// the file was edited while the game runs
    fn reload(&mut self) { missing() }
    /// its body starts touching something; nothing: the terrain
    fn on_collision(&mut self, other: Option<Entity>) { missing() }
    /// on the trigger's script and on the script of what entered it
    fn on_trigger_enter(&mut self, other: Entity) { missing() }
    fn on_trigger_exit(&mut self, other: Entity) { missing() }
    /// its SpriteAnimator's clip reached an event
    fn on_animation_event(&mut self, name: &str) { missing() }
    /// a clip that does not loop finished
    fn on_animation_end(&mut self, clip: &str) { missing() }
    /// its Timeline passed an event key
    fn on_timeline_event(&mut self, name: &str) { missing() }
    /// its Timeline reached its end (one that loops never does)
    fn on_timeline_end(&mut self) { missing() }
    /// its level is about to be parked (Level.load's park option); nothing is called until it is resumed
    fn on_parked(&mut self) { missing() }
    /// it comes from a saved game (Save.game) with its variables; called instead of start. Add its functions to Events and the Clock again
    fn on_loaded(&mut self) { missing() }
    /// its level is back: every variable and entity is as it was
    fn on_resumed(&mut self) { missing() }
    /// its NavAgent arrived
    fn on_nav_arrived(&mut self) { missing() }
    /// its NavAgent found no way
    fn on_nav_failed(&mut self) { missing() }
    /// UI: a button was pressed
    fn on_pressed(&mut self) { missing() }
    fn on_toggled(&mut self, on: bool) { missing() }
    fn on_text_changed(&mut self, text: &str) { missing() }
    fn on_text_submitted(&mut self, text: &str) { missing() }
    fn on_value_changed(&mut self, value: f32) { missing() }
    fn on_mouse_entered(&mut self) { missing() }
    fn on_mouse_exited(&mut self) { missing() }
    /// a ListBox, Dropdown or Tabs; from 0. A DataTable: the row; a NodeView: the node's id
    fn on_selected(&mut self, index: i64) { missing() }
    /// a DataTable's title was clicked: sort your data, then give the rows again
    fn on_sort(&mut self, column: i64) { missing() }
    /// a DataTable shows rows you have not given (UI.view for the count): UI.set_cells them
    fn on_view(&mut self, first: i64) { missing() }
    /// a Minimap was clicked (0 left, 1 right): world:get(self, "Minimap").click_x and click_z are the place
    fn on_map_clicked(&mut self, button: i64) { missing() }
    fn on_tween_finished(&mut self, value: f32) { missing() }
    fn on_focus_entered(&mut self) { missing() }
    fn on_focus_exited(&mut self) { missing() }
    /// `keep!` writes it
    fn keep_state(&mut self, state: &mut State) {}
}

/// Calls the function of that name; false if no script has one
pub(crate) fn call_hook<T: EntityScript>(script: &mut T, name: &str, args: &[RawValue]) -> bool {
    match name {
        "on_network_changed" => script.on_network_changed(&<String as Take>::take(argument(args, 0)), &<Value as Take>::take(argument(args, 1)), &<Value as Take>::take(argument(args, 2))),
        "start" => script.start(),
        "update" => script.update(<f32 as Take>::take(argument(args, 0))),
        "stop" => script.stop(),
        "reload" => script.reload(),
        "on_collision" => script.on_collision(<Option<Entity> as Take>::take(argument(args, 0))),
        "on_trigger_enter" => script.on_trigger_enter(<Entity as Take>::take(argument(args, 0))),
        "on_trigger_exit" => script.on_trigger_exit(<Entity as Take>::take(argument(args, 0))),
        "on_animation_event" => script.on_animation_event(&<String as Take>::take(argument(args, 0))),
        "on_animation_end" => script.on_animation_end(&<String as Take>::take(argument(args, 0))),
        "on_timeline_event" => script.on_timeline_event(&<String as Take>::take(argument(args, 0))),
        "on_timeline_end" => script.on_timeline_end(),
        "on_parked" => script.on_parked(),
        "on_loaded" => script.on_loaded(),
        "on_resumed" => script.on_resumed(),
        "on_nav_arrived" => script.on_nav_arrived(),
        "on_nav_failed" => script.on_nav_failed(),
        "on_pressed" => script.on_pressed(),
        "on_toggled" => script.on_toggled(<bool as Take>::take(argument(args, 0))),
        "on_text_changed" => script.on_text_changed(&<String as Take>::take(argument(args, 0))),
        "on_text_submitted" => script.on_text_submitted(&<String as Take>::take(argument(args, 0))),
        "on_value_changed" => script.on_value_changed(<f32 as Take>::take(argument(args, 0))),
        "on_mouse_entered" => script.on_mouse_entered(),
        "on_mouse_exited" => script.on_mouse_exited(),
        "on_selected" => script.on_selected(<i64 as Take>::take(argument(args, 0))),
        "on_sort" => script.on_sort(<i64 as Take>::take(argument(args, 0))),
        "on_view" => script.on_view(<i64 as Take>::take(argument(args, 0))),
        "on_map_clicked" => script.on_map_clicked(<i64 as Take>::take(argument(args, 0))),
        "on_tween_finished" => script.on_tween_finished(<f32 as Take>::take(argument(args, 0))),
        "on_focus_entered" => script.on_focus_entered(),
        "on_focus_exited" => script.on_focus_exited(),
        _ => return false,
    }
    true
}
