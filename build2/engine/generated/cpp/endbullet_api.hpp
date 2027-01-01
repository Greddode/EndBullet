#pragma once
// Everything the engine offers to scripts. Generated from the engine's script API: do not edit.
// Included by endbullet.hpp.

namespace eb {

struct PathOptions;
struct Brain;
struct ContentKind;
struct RandomStream;
struct StatDefinition;
struct ModifierOptions;
struct StatModifier;
struct GridOptions;
struct TileOptions;
struct GridCell;
struct InventoryOptions;
struct InventoryObject;
struct ItemStack;
struct DialogueRunner;
struct DialogueChoice;
struct ShopOptions;
struct ShopObject;
struct LevelOptions;
struct EditableMesh;
struct MeshBrush;
struct NetworkSpawnOptions;
struct NetworkPlayer;
struct NetworkFound;
struct QueryOptions;
struct Shape;
struct RayHit;
struct SaveOptions;
struct SaveInfo;
struct SaveSection;
struct UIRect;
struct Tooltip;
struct WidgetWindow;
struct ScrollList;
struct DialogueBox;
struct WorldFunctions;

struct PathOptions {
    std::optional<int64_t> floor{};
    std::optional<bool> diagonals{};
    // function(x: integer, y: integer): boolean
    Function walkable{};
    // function(x: integer, y: integer): number
    Function cost{};
    // function(x: integer, y: integer): boolean
    Function blocked{};
    // stop next to the goal
    std::optional<bool> adjacent{};
    std::optional<double> max_cost{};
    std::optional<int64_t> max_nodes{};
};

struct Brain : Object {
    Entity entity() const;
    void set_entity(const Entity &value) const;
    std::string state() const;
    // the settings given to AI.attach
    Value cfg() const;
    void set_cfg(const Value &value) const;
    // yours to keep things in
    Value mem() const;
    void set_mem(const Value &value) const;
    std::tuple<int64_t, int64_t, int64_t> cell() const;
    void set_state(std::string_view name) const;
    bool sees(Entity other, std::optional<double> range = {}) const;
    // in cells
    double distance_to(Entity other) const;
    std::tuple<std::optional<std::vector<Value>>, std::optional<double>> path_to(int64_t x, int64_t y, const PathOptions &options = {}) const;
    bool move(const Value &path) const;
    bool walking() const;
    bool wander(std::optional<int64_t> radius = {}) const;
};

struct ContentKind {
    Value defaults{};
    std::optional<std::vector<std::string>> required{};
};

struct RandomStream : Object {
    int64_t seed(std::optional<int64_t> seed = {}) const;
    int64_t int_(int64_t low, std::optional<int64_t> high = {}) const;
    double float_(std::optional<double> low = {}, std::optional<double> high = {}) const;
    bool chance(double probability) const;
    int64_t roll(int64_t count, int64_t sides, std::optional<int64_t> bonus = {}) const;
    Value pick(const std::vector<Value> &list) const;
    std::vector<Value> shuffle(const std::vector<Value> &list) const;
    std::vector<int64_t> state() const;
    void set_state(const std::vector<int64_t> &state) const;
};

struct StatDefinition {
    std::optional<double> base{};
    std::optional<double> min{};
    std::optional<double> max{};
    // another stat whose value is the most this one can be
    std::optional<std::string> max_stat{};
};

struct ModifierOptions {
    // a name to remove it by: "ring"
    std::optional<std::string> source{};
    // clock ticks
    std::optional<int64_t> duration{};
};

struct StatModifier {
    int64_t id{};
    std::string stat{};
    std::string kind{};
    double value{};
    std::string source{};
    // the clock tick it ends at
    std::optional<int64_t> expires{};
};

struct GridOptions {
    // metres
    std::optional<double> cell{};
    std::optional<double> floor_height{};
    std::optional<Vector3> origin{};
    // the kind of content tiles are
    std::optional<std::string> kind{};
};

struct TileOptions {
    std::optional<int64_t> floor{};
    // quarter turns
    std::optional<int64_t> rot{};
};

struct GridCell {
    int64_t x{};
    int64_t y{};
    int64_t floor{};
    std::optional<std::string> tile{};
    Entity entity{};
};

struct InventoryOptions {
    // function(inventory: InventoryObject, slot: integer, item: string): boolean
    Function accept{};
    std::optional<std::string> name{};
};

// slots count from 1
struct InventoryObject : Object {
    int64_t size() const;
    void set_size(const int64_t &value) const;
    double money() const;
    void set_money(const double &value) const;
    std::string name() const;
    void set_name(const std::string &value) const;
    std::optional<ItemStack> get(int64_t slot) const;
    // no item: empties it
    void set(int64_t slot, std::optional<std::string_view> item = {}, std::optional<int64_t> count = {}) const;
    // returns how many did not fit
    int64_t add(std::string_view item, std::optional<int64_t> count = {}) const;
    // returns how many went
    int64_t remove(std::string_view item, std::optional<int64_t> count = {}) const;
    int64_t count(std::string_view item) const;
    bool has(std::string_view item, std::optional<int64_t> count = {}) const;
    // empty slots
    int64_t free() const;
    bool room_for(std::string_view item, std::optional<int64_t> count = {}) const;
    bool can_hold(int64_t slot, std::string_view item) const;
    // for save files
    Value to_table() const;
    void load_table(const Value &data) const;
};

struct ItemStack {
    std::string item{};
    int64_t n{};
};

struct DialogueChoice {
    std::string text{};
    int64_t index{};
};

struct DialogueRunner : Object {
    std::optional<std::string> speaker() const;
    void set_speaker(const std::optional<std::string> &value) const;
    std::optional<std::string> text() const;
    void set_text(const std::optional<std::string> &value) const;
    std::vector<DialogueChoice> choices() const;
    void set_choices(const std::vector<DialogueChoice> &value) const;
    bool done() const;
    void set_done(const bool &value) const;
    Value choose(int64_t index) const;
    // on to the next line when there are no choices
    Value advance() const;
    void enter(std::string_view node) const;
    void finish() const;
};

struct ShopOptions {
    // { item, price, qty } each
    std::optional<std::vector<Value>> stock{};
    std::optional<double> buy_rate{};
    std::optional<double> sell_rate{};
};

struct ShopObject : Object {
    // what the player pays for one
    std::optional<double> price(std::string_view item) const;
    // what the shop pays for one; nothing: it does not buy it
    std::optional<double> sell_price(std::string_view item) const;
    // false and why
    std::tuple<bool, std::optional<std::string>> buy(const InventoryObject &inventory, std::string_view item, std::optional<int64_t> count = {}) const;
    std::tuple<bool, std::optional<std::string>> sell(const InventoryObject &inventory, int64_t slot, std::optional<int64_t> count = {}) const;
    Value entry(std::string_view item) const;
    Value to_table() const;
    void load_table(const Value &data) const;
};

struct LevelOptions {
    // stays, with what is under it (the player, a HUD)
    std::optional<std::vector<Entity>> keep{};
    // keep the level being left under this name, to Level.resume it later
    std::optional<std::string> park{};
    // makes the level in code instead of from a scene file
    // function(name: string)
    Function build{};
};

struct MeshBrush {
    // "raise" | "lower" | "smooth" | "flatten" | "pinch" | "paint"
    std::optional<std::string> mode{};
    Vector3 center{};
    std::optional<Vector3> normal{};
    std::optional<double> radius{};
    std::optional<double> strength{};
    std::optional<double> hardness{};
    std::optional<Color> color{};
};

struct EditableMesh : Object {
    int64_t VertexCount() const;
    int64_t FaceCount() const;
    int64_t AddVertex(Vector3 position) const;
    Vector3 Vertex(int64_t index) const;
    void SetVertex(int64_t index, Vector3 position) const;
    // counter-clockwise seen from the front
    std::optional<int64_t> AddFace(const std::vector<int64_t> &vertices) const;
    std::vector<int64_t> Face(int64_t face) const;
    Vector3 FaceNormal(int64_t face) const;
    Vector3 FaceCenter(int64_t face) const;
    std::tuple<Vector3, Vector3> Bounds() const;
    EditableMesh Copy() const;
    // faces: one, several, or nothing for all
    // faces: integer | integer[] | nil
    void SetColor(const Value &faces, Color color) const;
    // faces: integer | integer[] | nil
    void SetMaterial(const Value &faces, int64_t slot) const;
    // faces: integer | integer[] | nil
    void SetSmooth(const Value &faces, std::optional<int64_t> group = {}) const;
    void SetVertexColor(int64_t index, Color color) const;
    Color VertexColor(int64_t index) const;
    // faces: integer | integer[] | nil
    // mode: "planar" | "box"
    void Unwrap(const Value &faces, std::optional<std::string_view> mode = {}) const;
    Vector2 UV(int64_t face, int64_t corner) const;
    void SetUV(int64_t face, int64_t corner, Vector2 uv) const;
    // faces: integer | integer[] | nil
    bool Extrude(const Value &faces, std::optional<double> distance = {}) const;
    // faces: integer | integer[] | nil
    bool Inset(const Value &faces, std::optional<double> distance = {}) const;
    // faces: integer | integer[]
    bool Subdivide(const Value &faces = {}) const;
    // faces: integer | integer[]
    bool Flip(const Value &faces = {}) const;
    // faces: integer | integer[]
    bool DeleteFaces(const Value &faces = {}) const;
    // faces: integer | integer[]
    bool Detach(const Value &faces = {}) const;
    // edges as pairs of vertices
    bool Bevel(const std::vector<std::vector<int64_t>> &edges, std::optional<double> distance = {}) const;
    int64_t Weld(std::optional<double> distance = {}) const;
    EditableMesh Move(Vector3 offset) const;
    // scale: number | vector3
    EditableMesh Scale(const Value &scale) const;
    EditableMesh Rotate(Vector3 axis, double degrees) const;
    // a new mesh; other is moved by offset first
    EditableMesh Union(const EditableMesh &other, std::optional<Vector3> offset = {}) const;
    EditableMesh Subtract(const EditableMesh &other, std::optional<Vector3> offset = {}) const;
    EditableMesh Intersect(const EditableMesh &other, std::optional<Vector3> offset = {}) const;
    // adds its faces to this one
    EditableMesh Append(const EditableMesh &other, std::optional<Vector3> offset = {}) const;
    // one dab; returns the vertices it changed
    int64_t Brush(const MeshBrush &brush) const;
    // the first face hit, the distance and the point
    std::tuple<std::optional<int64_t>, std::optional<double>, std::optional<Vector3>> Raycast(const Ray &ray) const;
    // a .emesh inside the project
    bool Save(std::string_view path) const;
    // the entity draws the mesh as it is now
    void Show(Entity entity) const;
};

struct NetworkSpawnOptions {
    // the player it belongs to; the host when left out
    std::optional<int64_t> owner{};
    std::optional<Quaternion> rotation{};
    // a shared entity
    Entity parent{};
    // named values it starts with, as Set gives
    Value values{};
};

struct NetworkPlayer {
    // 0 is the host
    int64_t id{};
    std::string name{};
    // milliseconds; 0 where it is not known
    double ping{};
};

struct NetworkFound {
    std::string address{};
    int64_t port{};
    std::string title{};
    int64_t players{};
    int64_t max_players{};
    // it asks for one
    bool password{};
};

struct QueryOptions {
    // the layers to look at
    std::optional<int64_t> mask{};
    Entity ignore{};
    // also hit trigger colliders
    std::optional<bool> triggers{};
    // false leaves the ground out
    std::optional<bool> terrain{};
    // pick only: how far to look (1000)
    std::optional<double> max_distance{};
    // pick only: models without colliders can be picked too
    std::optional<bool> models{};
};

// in world space
struct Shape {
    // "sphere" | "capsule" | "box"
    std::string type{};
    // sphere and box
    std::optional<Vector3> center{};
    // sphere and capsule
    std::optional<double> radius{};
    // capsule: its ends
    std::optional<Vector3> a{};
    std::optional<Vector3> b{};
    // box: half its size
    std::optional<Vector3> half{};
    // box
    std::optional<Quaternion> rotation{};
};

struct RayHit {
    // nothing when the terrain was hit
    Entity entity{};
    Vector3 point{};
    Vector3 normal{};
    double distance{};
    // sweep: 0 to 1 along the motion
    double fraction{};
    bool terrain{};
};

struct SaveOptions {
    // the running level whole too (all entities, timers, variables of scripts), when no level is parked
    std::optional<bool> whole{};
};

struct SaveInfo {
    Value meta{};
    std::optional<int64_t> saved_at{};
    std::optional<std::string> level{};
};

struct SaveSection {
    // function(): table
    Function save{};
    // function(data: table)
    Function load{};
};

struct UIRect {
    double x{};
    double y{};
    double w{};
    double h{};
};

struct Tooltip : Object {
    // follows the mouse unless given a rect
    void show(std::string_view text, const std::optional<UIRect> &rect = {}) const;
    void hide() const;
};

struct WidgetWindow {
    Entity root{};
    // put your own elements under it
    Entity body{};
    Entity close{};
    Entity title{};
};

struct ScrollList : Object {
    // on_press: function()
    Entity add(std::string_view text, const Function &on_press = {}) const;
    void clear() const;
    void scroll_to(int64_t row) const;
};

struct DialogueBox : Object {
    void show(const DialogueRunner &runner) const;
};

namespace detail {
void put(Row &r, const PathOptions &v);
template <> struct Take<PathOptions> { static PathOptions take(const EbValue &v); };
void put(Row &r, const ContentKind &v);
template <> struct Take<ContentKind> { static ContentKind take(const EbValue &v); };
void put(Row &r, const StatDefinition &v);
template <> struct Take<StatDefinition> { static StatDefinition take(const EbValue &v); };
void put(Row &r, const ModifierOptions &v);
template <> struct Take<ModifierOptions> { static ModifierOptions take(const EbValue &v); };
void put(Row &r, const StatModifier &v);
template <> struct Take<StatModifier> { static StatModifier take(const EbValue &v); };
void put(Row &r, const GridOptions &v);
template <> struct Take<GridOptions> { static GridOptions take(const EbValue &v); };
void put(Row &r, const TileOptions &v);
template <> struct Take<TileOptions> { static TileOptions take(const EbValue &v); };
void put(Row &r, const GridCell &v);
template <> struct Take<GridCell> { static GridCell take(const EbValue &v); };
void put(Row &r, const InventoryOptions &v);
template <> struct Take<InventoryOptions> { static InventoryOptions take(const EbValue &v); };
void put(Row &r, const ItemStack &v);
template <> struct Take<ItemStack> { static ItemStack take(const EbValue &v); };
void put(Row &r, const DialogueChoice &v);
template <> struct Take<DialogueChoice> { static DialogueChoice take(const EbValue &v); };
void put(Row &r, const ShopOptions &v);
template <> struct Take<ShopOptions> { static ShopOptions take(const EbValue &v); };
void put(Row &r, const LevelOptions &v);
template <> struct Take<LevelOptions> { static LevelOptions take(const EbValue &v); };
void put(Row &r, const MeshBrush &v);
template <> struct Take<MeshBrush> { static MeshBrush take(const EbValue &v); };
void put(Row &r, const NetworkSpawnOptions &v);
template <> struct Take<NetworkSpawnOptions> { static NetworkSpawnOptions take(const EbValue &v); };
void put(Row &r, const NetworkPlayer &v);
template <> struct Take<NetworkPlayer> { static NetworkPlayer take(const EbValue &v); };
void put(Row &r, const NetworkFound &v);
template <> struct Take<NetworkFound> { static NetworkFound take(const EbValue &v); };
void put(Row &r, const QueryOptions &v);
template <> struct Take<QueryOptions> { static QueryOptions take(const EbValue &v); };
void put(Row &r, const Shape &v);
template <> struct Take<Shape> { static Shape take(const EbValue &v); };
void put(Row &r, const RayHit &v);
template <> struct Take<RayHit> { static RayHit take(const EbValue &v); };
void put(Row &r, const SaveOptions &v);
template <> struct Take<SaveOptions> { static SaveOptions take(const EbValue &v); };
void put(Row &r, const SaveInfo &v);
template <> struct Take<SaveInfo> { static SaveInfo take(const EbValue &v); };
void put(Row &r, const SaveSection &v);
template <> struct Take<SaveSection> { static SaveSection take(const EbValue &v); };
void put(Row &r, const UIRect &v);
template <> struct Take<UIRect> { static UIRect take(const EbValue &v); };
void put(Row &r, const WidgetWindow &v);
template <> struct Take<WidgetWindow> { static WidgetWindow take(const EbValue &v); };
} // namespace detail

struct Accessibility {
    // UI text size, 0.75 .. 1.75 times what the game designed
    static double TextScale();
    static void SetTextScale(double scale);
    // Every UI in black, white and yellow, whatever its theme and colours (pictures are left alone)
    static bool HighContrast();
    static void SetHighContrast(bool on);
    // Tweens go straight to where they end (looping ones rest where they started). A game should also leave out screen shake and flashes of its own when this is on.
    static bool ReduceMotion();
    static void SetReduceMotion(bool on);
    // Every option here, and the look settings, back to normal (bindings: Input_ResetBindings)
    static void Reset();
};

struct AnimationGraph {
    static bool SetFloat(Entity entity, std::string_view name, double value);
    static bool SetBool(Entity entity, std::string_view name, bool value);
    static bool Trigger(Entity entity, std::string_view name);
    static double GetFloat(Entity entity, std::string_view name);
    // the state's name ("" if none yet)
    static std::string State(Entity entity);
};

struct Audio {
    // 0..1; 1 for an unknown name
    static double BusVolume(std::string_view bus);
    // "master", "music", "sfx", "voice", "ambient", "ui"
    static void SetBusVolume(std::string_view bus, double volume);
    static void SetBusMuted(std::string_view bus, bool muted);
    static bool BusMuted(std::string_view bus);
    // false: no file, or none set; the buses are left as they were
    static bool LoadSettings();
    // now, instead of waiting; false: none set, or it could not be written
    static bool SaveSettings();
    // every bus back to full volume, unmuted (and saved, with a file)
    static void ResetBuses();
    // not positioned (UI, a stinger)
    static int64_t Play(std::string_view sound, std::string_view bus, double volume);
    // positioned; 0 distances: 2 and 40 m
    static int64_t PlayAt(std::string_view sound, Vector3 position, std::string_view bus, double volume, double min_distance, double max_distance);
    // positioned, until stopped
    static int64_t PlayLoop(std::string_view sound, Vector3 position, std::string_view bus, double volume, double min_distance, double max_distance);
    static void Stop(int64_t handle);
    static bool IsPlaying(int64_t handle);
    static void SetPosition(int64_t handle, Vector3 position);
    static void SetVolume(int64_t handle, double volume);
    // sounds playing now
    static int64_t VoiceCount();
    // Music: one track on the music bus; a new track fades in while the old one fades out.
    static void PlayMusic(std::string_view sound, double fade_seconds);
    static void StopMusic(double fade_seconds);
    static bool MusicPlaying();
    // A source component by hand
    static void PlaySource(Entity entity);
    static void StopSource(Entity entity);
};

struct Decal {
    // A new entity with a Decal lying on a surface: at a point, on a surface facing 'normal' (a raycast gives both), 'size' metres across, turned 'turn' degrees, gone after 'seconds' (0: stays).
    static Entity Place(std::string_view material, Vector3 at, Vector3 normal, double size, double turn, double seconds);
};

struct Input {
    // up to 2 keys per action
    static void Bind(int64_t action, int64_t key);
    // held this frame
    static bool Down(int64_t action);
    // went down this frame
    static bool Pressed(int64_t action);
    // with the player's look settings
    static std::tuple<double, double> MouseDelta();
    // Lock and hide the mouse cursor (the camera then follows mouse movement); false gives it back. The editor and a game's exit always release it.
    static void SetMouseLocked(bool locked);
    static bool MouseLocked();
    // Keys and mouse buttons directly (raylib codes; in Lua, Key.W, Mouse.LEFT ...)
    static bool KeyDown(int64_t key);
    static bool KeyPressed(int64_t key);
    static bool KeyReleased(int64_t key);
    static bool MouseDown(int64_t button);
    static bool MousePressed(int64_t button);
    // Declares an action and its default bindings (again is harmless). A binding the player already changed is kept.
    static void AddAction(std::string_view action, int64_t key, int64_t other_key, int64_t pad);
    static bool ActionDown(std::string_view action);
    static bool ActionPressed(std::string_view action);
    // 0..1: how far a stick is pushed, 1 for a held key
    static double ActionValue(std::string_view action);
    static int64_t ActionCount();
    // 0 .. count-1, in the order they were added
    static std::string ActionName(int64_t index);
    // 0 .. INPUT_SLOTS-1
    static int64_t Binding(std::string_view action, int64_t slot);
    // the player's choice; code 0 empties the slot
    static void Rebind(std::string_view action, int64_t slot, int64_t code);
    // every action back to its defaults, held again
    static void ResetBindings();
    // "W", "Left mouse", "Pad A" ... "-" for 0
    static std::string CodeName(int64_t code);
    // Another action already using code, or "" (for a warning on a rebinding screen)
    static std::string Conflict(std::string_view action, int64_t code);
    // For a "press a key" screen: the next key, button or stick push goes into the slot. Escape or pad Start cancels. While it waits (and on the frame it takes one) the game and UI get no input.
    static void StartRebind(std::string_view action, int64_t slot);
    static bool Rebinding();
    static void CancelRebind();
    // Hold or toggle: a toggle action is down from one press to the next
    static void SetToggle(std::string_view action, bool toggle);
    static bool Toggle(std::string_view action);
    // Looking around: a multiplier (0.1 .. 5) and inverted up/down, applied to Input_MouseDelta, the right stick and the FollowCamera
    static double LookSensitivity();
    static void SetLookSensitivity(double multiplier);
    static bool LookInvertY();
    static void SetLookInvertY(bool invert);
};

struct Log {
    // Log_Info("%s", text)
    static void Print(std::string_view text);
    // Log_Warning("%s", text)
    static void PrintWarning(std::string_view text);
    // Log_Error("%s", text)
    static void PrintError(std::string_view text);
};

struct Material {
    // still being compressed: for a loading screen
    static int64_t PicturesLeft();
    // until none are left
    static void WaitForPictures();
};

struct Navigation {
    // Sends the agent to a point. False if the entity has no NavAgent.
    static bool SetTarget(Entity entity, Vector3 target);
    static void Stop(Entity entity);
    static std::string State(Entity entity);
    // Sends every agent whose NavAgent.group is 'group' to a target, together: one flow field is made for the squad (not a path each) and each agent walks to target + its formation slot, turned to face the way the squad goes. Returns how many agents were sent. Agents with a radius keep from overlapping, whether they are in a squad or not.
    static int64_t SetGroupTarget(int64_t group, Vector3 target);
    // Switches an entity's NavObstacle on or off. False if it has none.
    static bool SetObstacle(Entity entity, bool enabled);
    // Path searching an Update may do, in floor spans looked at (default 3000: about 2 ms on a desktop processor). Agents over it stand until a later frame, so that many new targets at once do not stall one frame. At least one path is found each frame. 0 = no limit.
    static void SetPathBudget(int64_t spans);
    // the way as points; partial: as near as it gets
    static std::optional<std::vector<Vector3>> find(Vector3 from, Vector3 to, std::optional<bool> partial = {});
    // the closest walkable point
    static std::optional<Vector3> nearest(Vector3 point, std::optional<double> max_distance = {});
    // whether the straight line between them can be walked
    static bool walkable(Vector3 from, Vector3 to);
    // whether a NavObstacle blocks the mesh there
    static bool blocked(Vector3 point);
    // a mesh is loaded
    static bool ready();
    // bakes the colliders now; also the number of spans
    static std::tuple<bool, std::optional<int64_t>> bake();
    // bakes each loaded world cell to its own .navmesh (worldcells.h); agents then walk across cells
    static std::optional<int64_t> bake_cells(std::optional<bool> overwrite = {});
    // a .navmesh file in the project
    static bool load(std::string_view path);
    static bool save(std::string_view path);
};

struct Network {
    // opens this game to others (port 0: any free one); it goes on as it was. max_players counts the host. False if the port cannot be used
    static bool Host(int64_t port, int64_t max_players);
    // returns at once; the event "network.connected" or "network.disconnected" (with the reason) follows
    static bool Join(std::string_view address, int64_t port);
    // or stop hosting; back to playing alone
    static void Leave();
    // this machine decides: hosting, or playing alone
    static bool IsHost();
    // hosting, or joined to a host
    static bool IsOnline();
    // "offline", "hosting", "connecting" or "connected"
    static std::string Status();
    // this program runs with no window (a server): there is no local player, so do not place a character for player 0
    static bool IsDedicated();
    // the port this machine hosts on; 0 if it does not
    static int64_t Port();
    // what the others see; up to 31 bytes
    static void SetPlayerName(std::string_view name);
    // a host's joiners must have set the same one; "" = none
    static void SetPassword(std::string_view password);
    // what a search shows for this host; "" = hide from searches
    static void SetGameTitle(std::string_view title);
    // which player this machine is; the host is 0
    static int64_t LocalPlayer();
    // with the host; 1 when playing alone
    static int64_t PlayerCount();
    static bool HasPlayer(int64_t player);
    // "" if there is no such player
    static std::string PlayerName(int64_t player);
    // milliseconds there and back; the host knows everyone's, others only the host's
    static double Ping(int64_t player);
    // host
    static void Kick(int64_t player, std::string_view reason);
    // looks for hosts on the local network; the event "network.found" follows for each
    static void Search(int64_t port);
    // its number, the same on every machine, to put in a message; 0 if it is not shared
    static int64_t EntityId(Entity entity);
    // nothing if there is no such entity (any more)
    static Entity EntityFromId(int64_t id);
    // the player it belongs to; 0 (the host) unless given away
    static int64_t Owner(Entity entity);
    // it belongs to the player at this machine
    static bool IsMine(Entity entity);
    // host
    static void SetOwner(Entity entity, int64_t player);
    // puts it there with no gliding; the host for any entity, an owner for theirs
    static void Teleport(Entity entity, Vector3 position);
    // seconds, the same moment on every machine (to within a few hundredths)
    static double Time();
    // host: updates sent a second; 30 to begin with, 5 to 120
    static void SetTickRate(int64_t per_second);
    // a bad connection on purpose, each way; 0, 0, 0 ends it
    static void Simulate(double latency_ms, double jitter_ms, double loss_percent);
    // sent and received lately
    static int64_t BytesPerSecond();
    // host
    static bool RemoveData(std::string_view name);
    // goes up with every change; 0 if there is no such block
    static int64_t DataVersion(std::string_view name);
    // everything the host shared is here (always true on the host)
    static bool DataReady();
    // client: tell the host what is held; it sends whatever differs
    static void VerifyData();
    // host: what each player is sent a second
    static void SetDataRate(int64_t bytes_per_second);
    // host: places a prefab for every player, those who join later too
    static Entity Spawn(std::string_view prefab, std::optional<Vector3> position = {}, const NetworkSpawnOptions &options = {});
    // everyone in the game, the host (0) first; when playing alone, just you
    static std::vector<NetworkPlayer> Players();
    // host: a named value every player can Get, on a shared entity or (no entity) on the game; plain data up to 4 KB; nothing removes it
    static void Set(Entity entity, std::string_view name, const Value &value);
    // host: a block of bytes every player holds a copy of (a simulation's state; up to 512 MB). Only what changed is sent, a little each tick; a late joiner is brought up to date
    static bool SetData(std::string_view name, std::string_view bytes);
    // host: change bytes inside a block (offset from 0); only the chunks it touches are sent
    static bool PatchData(std::string_view name, int64_t offset, std::string_view bytes);
    // the block's bytes (a copy), nil if there is none. Check Network.DataReady() on a client first
    static std::optional<std::string> GetData(std::string_view name);
    // the value the host set
    static Value Get(Entity entity, std::string_view name, const Value &default_ = {});
    // what to do with a message of that name; one handler each, a new one replaces it
    // handler: function(sender: integer, ...: any)?
    static void On(std::string_view name, const Function &handler);
    // a message to the host; the host's own come straight back. Plain data, up to 64 KB, always arrives and in order
    static bool SendHost_list(std::string_view name, const std::vector<Value> &values);
    template <class... A> static bool SendHost(std::string_view name, const A &...values) { return SendHost_list(name, { Value(values)... }); }
    // host: to every player, this one too
    static bool SendAll_list(std::string_view name, const std::vector<Value> &values);
    template <class... A> static bool SendAll(std::string_view name, const A &...values) { return SendAll_list(name, { Value(values)... }); }
    // host: to one player
    static bool SendTo_list(int64_t player, std::string_view name, const std::vector<Value> &values);
    template <class... A> static bool SendTo(int64_t player, std::string_view name, const A &...values) { return SendTo_list(player, name, { Value(values)... }); }
    // runs net_<name>(self, sender, ...) of the entity's script on the host
    static bool CallHost_list(Entity entity, std::string_view name, const std::vector<Value> &values);
    template <class... A> static bool CallHost(Entity entity, std::string_view name, const A &...values) { return CallHost_list(entity, name, { Value(values)... }); }
    // host: runs it on every machine, this one too
    static bool CallAll_list(Entity entity, std::string_view name, const std::vector<Value> &values);
    template <class... A> static bool CallAll(Entity entity, std::string_view name, const A &...values) { return CallAll_list(entity, name, { Value(values)... }); }
    // host: runs it on the machine of the entity's owner
    static bool CallOwner_list(Entity entity, std::string_view name, const std::vector<Value> &values);
    template <class... A> static bool CallOwner(Entity entity, std::string_view name, const A &...values) { return CallOwner_list(entity, name, { Value(values)... }); }
};

struct Noise {
    // a different seed gives a different world
    static void SetSeed(int64_t seed);
    static int64_t Seed();
    // range -1..1
    static double Value3(double x, double y, double z);
    // layered, range -1..1
    static double Fractal3(double x, double y, double z, int64_t octaves);
};

struct Physics2D {
    // world units / s / s; default 0, -20
    static void SetGravity(Vector2 gravity);
    // Moves an entity with a Collider2D by velocity * dt, sliding along what stops it, and returns the velocity that is left (0 on an axis that was blocked). Sets the Body2D's on_floor...
    static Vector2 MoveAndSlide(Entity entity, Vector2 velocity, double dt);
    static bool OnFloor(Entity entity);
    static bool OnWall(Entity entity);
    static bool OnCeiling(Entity entity);
    // The first solid thing from 'from' to 'to' (nil: nothing, or a tile: see RaycastPoint).
    static Entity Raycast(Vector2 from, Vector2 to);
    // where the ray stops: 'to' if nothing
    static Vector2 RaycastPoint(Vector2 from, Vector2 to);
    // a solid thing in the box
    static Entity OverlapBox(Vector2 centre, Vector2 size);
    static Entity OverlapCircle(Vector2 centre, double radius);
};

struct Quality {
    // For the game's options menu. "Low", "Medium", "High", "Ultra", or "Custom" when a setting was changed by itself
    static std::string Level();
    // false: no such level
    static bool SetLevel(std::string_view name);
    // One setting by its name: "render_scale", "shadow_size", "shadow_cascades", "shadow_distance", "lamp_shadows", "draw_distance", and 0 or 1 for "relief", "bloom", "occlusion", "screen_reflections", "sun_rays", "focus", "motion_blur", "mist", "flares". "antialiasing" is 0, 1 or 2, "texture_size" pixels (0: no limit), "texture_filter" 1 to 16, "grass" 0 to 1. Get gives 0 for an unknown name
    static double Get(std::string_view name);
    // false: no such setting. Values out of range are brought into it
    static bool Set(std::string_view name, double value);
    // back to the level this computer starts with
    static void Reset();
};

struct ReflectionProbe {
    // Takes a probe's picture again, over the next frames. ENTITY_NULL: every probe's.
    static void Capture(Entity entity);
};

struct ScatterFunctions {
    // For Lua: the Scatter component of entity e
    static int64_t Count(Entity entity);
    static void Add(Entity entity, Vector3 position, double yaw, double scale);
    static void Clear(Entity entity);
    static int64_t Erase(Entity entity, Vector3 centre, double radius);
    static bool Save(Entity entity);
    // Fills a rectangle (x1, z1)..(x2, z2) of the terrain: density per 100 m2, scale between min and max, ground no steeper than max_slope degrees, between min_h and max_h metres, no two closer than spacing.
    static int64_t Fill(Entity entity, double x1, double z1, double x2, double z2, double density, double min_scale, double max_scale, double max_slope, double min_h, double max_h, double spacing, int64_t seed);
    static int64_t FillCircle2(Entity entity, Vector3 centre, double radius, double density, double min_scale, double max_scale, double max_slope, double min_h, double max_h, double spacing, int64_t seed);
};

struct Scene {
    // Where a world point is on a screen of width x height pixels, seen through the main camera (call Scene_UpdateTransforms first). False (and *out untouched) when there is no camera or the point is behind it.
    static std::tuple<bool, Vector2> WorldToScreen(Vector3 point, int64_t width, int64_t height);
    // it and everything under it
    static void DestroyTree(Entity root);
    static Entity Parent(Entity entity);
    static Entity FirstChild(Entity entity);
    static Entity NextSibling(Entity entity);
    static bool IsAncestor(Entity ancestor, Entity entity);
    // Root entities in order: Scene_FirstRoot, then Scene_NextSibling.
    static Entity FirstRoot();
    // "" if it has none
    static std::string Name(Entity entity);
    static void SetName(Entity entity, std::string_view name);
    // every WorldTransform, parents first
    static void UpdateTransforms();
    // moves every playing Animator on by dt seconds
    static void Animate(double dt);
    static Vector3 WorldPosition(Entity entity);
    static void SetWorldPosition(Entity entity, Vector3 p);
    // So are models, Scatter chunks and grass behind something large: still, solid models and the ground hide what is behind them. On by default.
    static void SetHiding(bool on);
    static bool Hiding();
    // 0 = no limit
    static void SetDrawDistance(double metres);
    static double DrawDistance();
};

struct AnimatorFunctions {
    // Starts clip ("" = the first one) on e's Animator, fading from what it plays now over fade seconds (0 = cut). Playing it again while it is already the current clip changes nothing. Adds no Animator: false if e has none. Starts it playing from time 0.
    static bool Play(Entity entity, std::string_view clip, double fade);
    // the clip it plays ("" if none)
    static std::string Clip(Entity entity);
    // a crossfade is still running
    static bool Fading(Entity entity);
};

struct Spline {
    // 0 if it has no Spline
    static int64_t PointCount(Entity entity);
    static bool IsClosed(Entity entity);
    // metres, in the world
    static double Length(Entity entity);
    // Where the entity's curve is a distance along it, and the unit direction it runs there. False if it has no curve.
    static std::tuple<bool, Vector3, Vector3> PointAt(Entity entity, double distance);
    // The point on the entity's curve nearest to a world point: how far along it is, and where. False if it has no curve.
    static std::tuple<bool, double, Vector3> Closest(Entity entity, Vector3 point);
    // Control point number (from 1) in the world; zero when there is none
    static Vector3 Point(Entity entity, int64_t number);
    // moves a control point (world position)
    static bool SetPoint(Entity entity, int64_t number, Vector3 position);
    // at the end
    static bool AddPoint(Entity entity, Vector3 position);
    static bool RemovePoint(Entity entity, int64_t number);
};

struct Camera2DFunctions {
    // strength: world units
    static void Shake(Entity camera, double strength, double seconds);
};

struct SpriteAnimatorFunctions {
    // Plays a clip from its start ("" = the sheet's first). Asking for the clip already playing changes nothing. False if the entity has no SpriteAnimator.
    static bool Play(Entity entity, std::string_view clip);
    // a clip that does not loop is at its end
    static bool Finished(Entity entity);
};

struct OverheadCamera {
    // Pixels of the game view (x, y: from its top left; width and height of the view) to the ground
    static std::tuple<bool, Vector3> GroundAt(double x, double y, double view_w, double view_h);
    // The same for the mouse, in the game view
    static std::tuple<bool, Vector3> CursorGround();
    // Moves the camera rig's focus to x, z (a click on the minimap). False without a rig.
    static bool LookAt(double x, double z);
};

struct Fog {
    // Makes the fog: a grid of width x height cells over the rectangle (x, z, size_x, size_z), unexplored for every team (teams 1 .. FOG_MAX_TEAMS). Heights come from the terrain, so run Fog.RefreshHeights after it changes.
    static bool Setup(int64_t width, int64_t height, double x, double z, double size_x, double size_z, int64_t teams);
    // no fog at all: hidden models are seen again, and its overlay leaves the ground at the next Fog_Step
    static void Clear();
    static bool Active();
    static void RefreshHeights();
    // Every Vision's sight is worked out this often (seconds, default 0.2); 0: only when Fog.Update is called
    static void SetInterval(double seconds);
    // the teams' sight now: what was seen stays explored
    static void Update();
    // Uncovers a circle by hand for this frame's sight (Fog.Update starts again from what Vision components see)
    static void Reveal(int64_t team, double x, double z, double radius, double eye_height);
    // 0 unexplored, 1 explored, 2 in sight; -1: no fog there
    static int64_t StateAt(int64_t team, double x, double z);
    static bool Visible(int64_t team, double x, double z);
    // seen once, now or before
    static bool Explored(int64_t team, double x, double z);
    // the whole map (a cheat, a scouting reward), or back to dark
    static void ExploreAll(int64_t team, bool explored);
    // whose eyes the screen shows: Vision.hide_in_fog models of other teams hide; -1: nobody's
    static void SetViewer(int64_t team);
    static int64_t Viewer();
    // Shows the viewer's fog on the terrain as overlay 'slot' (0 or 1); -1 takes it off. The overlay is the fog's own grid.
    static bool Show(int64_t slot);
    // A team's explored cells for a save file, and back. The text is run-length coded; valid until the next call.
    static std::string Dump(int64_t team);
    // A Fog.Setup later in the same frame, or the first one when there is no fog yet, starts with it (a saved game is read before its level's scripts start).
    static bool Restore(int64_t team, std::string_view text);
};

struct Minimap {
    // The ground seen from above, baked into a picture for the Minimap widget (gui.h) to draw. Colours follow the height, shaded by the slope; 'size' pixels a side (up to 1024).
    static bool Bake(int64_t size, double x, double z, double size_x, double size_z);
    static void Clear();
    // a right click on the map sends the selection there
    static void orders(Entity element, const Value &options = {});
};

struct Strategy {
    // The game view's size in pixels (what UI.entities_in_rect and the mouse use); the window's when it is all of it
    static std::tuple<double, double> ViewSize();
    // a part of the ground markers: fn calls add(x, z, half_x, half_z, angle, shape, color, thickness) for each
    // fn: function(add: function)
    static void add_markers(std::string_view name, const Function &fn);
    static void remove_markers(std::string_view name);
};

struct GameSpeed {
    // How fast the game runs: the scripts, physics, navigation, timers and the Clock all get the time times this. The UI, the camera rig and the sound settings keep real time, so a paused game can still be looked around and given orders in. Not saved. 0 pauses; up to 16.
    static void Set(double speed);
    static double Get();
    // pauses, keeping the speed to come back to
    static void Pause(bool paused);
    static bool Paused();
    // what the frame's time is multiplied by: 0 paused, else the speed
    static double Scale();
    // seconds of real time since the game started: keeps counting while paused (double clicks, key repeats)
    static double RealTime();
    // while paused: the next frame runs once at the normal 1/60 s step
    static void Step();
};

struct TerrainFunctions {
    static int64_t Cells();
    static double Spacing();
    // metres per side
    static double Size();
    // middle of the grid, on the ground
    static Vector3 Center();
    // outside: the nearest edge
    static double HeightAt(double x, double z);
    // the ground's up direction
    static Vector3 NormalAt(double x, double z);
    static bool Contains(double x, double z);
    // First point where the ray meets the ground within max_dist metres; false if none.
    static std::tuple<bool, Vector3> Raycast(const Ray &ray, double max_dist);
    // 0 outside the grid
    static double GetSample(int64_t ix, int64_t iz);
    static void SetSample(int64_t ix, int64_t iz, double h);
    static int64_t GetWeight(int64_t ix, int64_t iz, int64_t layer);
    // The same for layers 0..3 alone, in r, g, b, a. SetSplat takes the others away.
    static Color GetSplat(int64_t ix, int64_t iz);
    static std::string SurfaceAt(double x, double z);
    // 0..7, -1 over a hole or outside
    static int64_t LayerAt(double x, double z);
    static std::string LayerSurface(int64_t layer);
    // the cell under the point
    static bool IsHole(double x, double z);
    static void SetHole(int64_t ix, int64_t iz, bool hole);
    static int64_t HoleCount();
    // a smooth hill, or a crater when metres is below 0
    static void Raise(double x, double z, double radius, double metres);
    // level ground at that height, easing out over its outer third
    static void Flatten(double x, double z, double radius, double height);
    // amount 0..1: how much of the layer (0..7) is added
    static void Paint(double x, double z, double radius, int64_t layer, double amount);
    // false closes the holes there
    static void CutHole(double x, double z, double radius, bool open);
    // layer 0..7
    static Color LayerTint(int64_t layer);
    // at once and without cost: grass that turns yellow in autumn
    static void SetLayerTint(int64_t layer, Color tint);
    // width 0 removes it
    static bool SetOverlay(int64_t slot, int64_t width, int64_t height, double x, double z, double size_x, double size_z);
    // NaN outside
    static double OverlayAt(int64_t slot, double x, double z);
    // a three-colour ramp
    static void SetOverlayColors(int64_t slot, Color low, Color mid, Color high, double lo, double hi);
    // every cell
    static void FillOverlay(int64_t slot, double value);
    // the cells whose centre is within radius
    static void PaintOverlay(int64_t slot, double x, double z, double radius, double value);
    // Decal number 'index' (0 up; at most one past the last set); Terrain.ClearDecals() removes them all. shape: 0 disc, 1 ring, 2 square, 3 frame, 4 image
    static void SetDecal(int64_t index, Vector2 center, Vector2 size, double angle, int64_t shape, Color color, double thickness);
    static void ClearDecals();
    // true if the ground under the point is in memory (a map: always)
    static bool IsLoadedAt(double x, double z);
    // per side; 1 for a map
    static int64_t Regions();
    // cells per region side; a map: its cells
    static int64_t RegionCells();
};

struct TileMapFunctions {
    // -1: empty
    static int64_t Get(Entity entity, int64_t x, int64_t y);
    // -1 clears
    static bool Set(Entity entity, int64_t x, int64_t y, int64_t tile);
    static void Fill(Entity entity, int64_t x, int64_t y, int64_t width, int64_t height, int64_t tile);
    // the cell a world point is in
    static Vector2 Cell(Entity entity, Vector3 point);
    // a solid tile is there
    static bool Solid(Entity entity, int64_t x, int64_t y);
};

struct TimelineFunctions {
    // Starts the entity's timeline from its beginning (restart) or from where it is paused. False if it has none.
    static bool Play(Entity entity, bool restart);
    static bool Pause(Entity entity);
    // Stops it and goes back to the start (what it changed goes back too, if its Timeline says restore)
    static bool Stop(Entity entity);
    // Jumps to a time: the world is set to it next update, with no events or sounds on the way
    static bool Seek(Entity entity, double seconds);
    static bool IsPlaying(Entity entity);
    // played to its end (not looping)
    static bool Finished(Entity entity);
    static double Time(Entity entity);
};

struct VoxelWorld {
    // Density at a point (positive solid, negative air; about 1 per metre below a surface) and its material.
    static double GetDensity(Entity entity, double x, double y, double z);
    static int64_t GetMaterial(Entity entity, double x, double y, double z);
    // true when the point is inside solid ground
    static bool IsSolid(Entity entity, double x, double y, double z);
    // Sets one voxel (whole metres) to a density and material. false only if the world's edit list is full.
    static bool SetVoxel(Entity entity, int64_t x, int64_t y, int64_t z, double density, int64_t material);
    // A round brush: dig removes ground within radius metres of the point; build adds the material there. Both return how many voxels changed.
    static int64_t Dig(Entity entity, double x, double y, double z, double radius);
    static int64_t Build(Entity entity, double x, double y, double z, double radius, int64_t material);
    // The first ground along a ray: true with the point where it enters in 'hit'.
    static std::tuple<bool, Vector3> Raycast(Entity entity, Vector3 origin, Vector3 direction, double max_distance);
    static bool SaveEdits(Entity entity);
};

struct WaterFunctions {
    // The surface height of the highest water over (x, z), or WATER_NONE. Needs Scene_UpdateTransforms (it reads WorldTransform).
    static double LevelAt(double x, double z);
    // Whether the point is below the surface of some water (inside its sheet).
    static bool Contains(Vector3 p);
    // The height of the surface with its waves at this moment (LevelAt is without them), or WATER_NONE: for things that float.
    static double WaveAt(double x, double z);
    // How far below the surface the point is (0 when it is not in water).
    static double Depth(Vector3 p);
};

struct Wind {
    // direction times strength now, gusts included: for smoke, flags and sails of the game's own
    static Vector3 At(Vector3 position);
};

struct WorldCells {
    // Loads every cell around the focus now, without waiting for the worker threads: for a start, or after a jump across the map. The game does it by itself at the start of a level.
    static void LoadNow();
    // Are all the cells that cover this point loaded? (a and b are x and z, or x and y in an XY world). True when the scene has no WorldCells.
    static bool IsLoaded(double a, double b);
    // How many cells are loaded, and how many are still being read or made.
    static int64_t Loaded();
    static int64_t Pending();
    // The root entity of the cell at a point (ENTITY_NULL if it is not loaded): put things there to keep them with the cell.
    static Entity RootAt(double a, double b);
    // Everything that changed in every cell, as text (empty when nothing did). Loaded cells are compared now. The text is valid until the next call.
    static std::string State();
    // Puts the changes back (as WorldCells_State gave them): cells that are loaded are made again with them.
    static bool Restore(std::string_view state);
    // Forgets what changed in the cells, for a new game.
    static void Forget();
    // Cuts a scene file into cells: each top-level entity (with everything under it) goes into the cell its position is in (entities for the whole scene, such as the camera and lights, are left out; see WorldCells_CutScene). Writes <folder>/c<x>_<z>.scene for every cell that gets something, and returns how many (-1 on an error). Paths are in the project. axis: 0 for x and z, 1 for x and y.
    static int64_t Split(std::string_view scene, std::string_view folder, double cell_size, int64_t axis);
};

struct Path {
    // the cells to walk and what they cost
    static std::tuple<std::optional<std::vector<Value>>, std::optional<double>> find(int64_t from_x, int64_t from_y, int64_t to_x, int64_t to_y, const PathOptions &options = {});
    // cheapest first
    static std::vector<Value> reachable(int64_t x, int64_t y, double budget, const PathOptions &options = {});
    static std::optional<double> distance(int64_t from_x, int64_t from_y, int64_t to_x, int64_t to_y, const PathOptions &options = {});
};

struct AI {
    // { start, states = { name = { enter, think, exit } } }; states are given the brain
    static void define(std::string_view name, const Value &behaviour);
    // "hunter", "patrol", "flee" and "ranged" are built in
    // behaviour: string | table
    static Brain attach(Entity entity, const Value &behaviour, const Value &settings = {});
    static void detach(Entity entity);
    static Brain brain(Entity entity);
    // a brain's entity stands on that cell
    static Value occupied(int64_t x, int64_t y);
    // turn mode: every brain thinks once
    static void take_turns();
};

struct Content {
    static void kind(std::string_view kind, const ContentKind &spec);
    static bool define(std::string_view kind, std::string_view id, const Value &definition);
    // a .json or .lua file of definitions; returns how many
    static std::optional<int64_t> load(std::string_view path);
    // every file again
    static void reload();
    static bool has(std::string_view kind, std::string_view id);
    // shared: do not change it (Content.copy)
    static Value get(std::string_view kind, std::string_view id);
    static Value copy(std::string_view kind, std::string_view id);
    static std::vector<std::string> ids(std::string_view kind);
    static std::vector<std::string> kinds();
    static Entity spawn(std::string_view kind, std::string_view id, std::optional<Vector3> position = {}, Entity parent = {});
    // the kind, id and definition an entity was made from
    static std::tuple<std::optional<std::string>, std::optional<std::string>, Value> of(Entity entity);
    static std::vector<Entity> entities(std::optional<std::string_view> kind = {}, std::optional<std::string_view> id = {});
    static Entity find(std::optional<std::string_view> kind = {}, std::optional<std::string_view> id = {});
    // a table that belongs to the entity and is saved with it
    static Object data(Entity entity);
    // gives new ContentRef entities their definitions now; the engine does it every frame
    static void apply_pending();
    // what a level remembers of its content; no level: all of them
    static void forget(std::optional<std::string_view> level = {});
};

// repeatable random numbers: the same seed gives the same ones everywhere
struct Random {
    // no seed: from the time; returns the one used
    static int64_t seed(std::optional<int64_t> seed = {});
    // low to high; with one number, 1 to it
    static int64_t int_(int64_t low, std::optional<int64_t> high = {});
    // 0 to 1; with one number, 0 to it
    static double float_(std::optional<double> low = {}, std::optional<double> high = {});
    // true that often (0 to 1)
    static bool chance(double probability);
    // dice: roll(2, 6, 1) is 2d6+1
    static int64_t roll(int64_t count, int64_t sides, std::optional<int64_t> bonus = {});
    static Value pick(const std::vector<Value> &list);
    // the array, shuffled; Lua's own table is changed in place
    static std::vector<Value> shuffle(const std::vector<Value> &list);
    static std::vector<int64_t> state();
    static void set_state(const std::vector<int64_t> &state);
    // another stream, apart from the main one
    static RandomStream new_(std::optional<int64_t> seed = {});
};

// a bus for game events; "door.*" and "*" match many names
struct Events {
    // returns a handle for Events.off; with an owner it goes when that entity dies
    // handler: function(...: any)
    static int64_t on(std::string_view name, const Function &handler, Entity owner = {});
    // handler: function(...: any)
    static int64_t once(std::string_view name, const Function &handler, Entity owner = {});
    static bool off(int64_t handle);
    // calls the handlers now; returns how many ran
    static int64_t emit_list(std::string_view name, const std::vector<Value> &values);
    template <class... A> static int64_t emit(std::string_view name, const A &...values) { return emit_list(name, { Value(values)... }); }
    // the same at the start of the next frame
    static void post_list(std::string_view name, const std::vector<Value> &values);
    template <class... A> static void post(std::string_view name, const A &...values) { return post_list(name, { Value(values)... }); }
    static int64_t count(std::optional<std::string_view> name = {});
    static void clear(std::optional<std::string_view> name = {});
};

// named numbers with modifiers on an entity (stats.h)
struct StatsFunctions {
    // base: number | StatDefinition
    static double define(Entity entity, std::string_view name, const Value &base = {});
    static std::optional<double> get(Entity entity, std::string_view name, std::optional<double> default_ = {});
    static double base(Entity entity, std::string_view name);
    static bool has(Entity entity, std::string_view name);
    static std::vector<std::string> list(Entity entity);
    // returns the new value
    static double set_base(Entity entity, std::string_view name, double value);
    // adds to the base; returns the new value
    static double change(Entity entity, std::string_view name, double delta);
    // kind: "flat" | "percent" | "mult" | "set"
    static int64_t add_modifier(Entity entity, std::string_view name, std::string_view kind, double value, const ModifierOptions &options = {});
    static bool remove_modifier(Entity entity, int64_t id);
    // returns how many went
    static int64_t remove_source(Entity entity, std::string_view source);
    static std::vector<StatModifier> modifiers(Entity entity, std::optional<std::string_view> name = {});
    // for save files
    static Value dump(Entity entity);
    static void restore(Entity entity, const Value &data);
};

// game time in ticks, and jobs that run at a tick
struct Clock {
    static int64_t now();
    // seconds
    static double time();
    static int64_t ticks(double seconds);
    // gives "realtime" | "turn"
    static std::string mode();
    // turn: time moves only by Clock.advance
    // mode: "realtime" | "turn"
    static void set_mode(std::string_view mode);
    // runs every job due in that span, in order
    static int64_t advance(int64_t ticks);
    // ticks a second
    static double rate();
    static void set_rate(double rate);
    static double scale();
    static void set_scale(double scale);
    static void pause(std::optional<bool> on = {});
    static bool paused();
    // jobs waiting
    static int64_t pending();
    // a function may return a delay to run again; a string emits that event with (data, tick)
    // job: string | function(tick: integer): any
    static int64_t schedule(int64_t delay, const Value &job, const Value &data = {});
    // repeats; returning false stops it, a number changes the period
    // job: string | function(tick: integer): any
    static int64_t every(int64_t period, const Value &job, const Value &data = {});
    static bool cancel(int64_t id);
    // for save files; jobs that run a function cannot be saved
    static Value state();
    static void restore(const Value &state);
};

struct Grid {
    static void setup(const GridOptions &options);
    static GridOptions config();
    // the cell's centre
    static Vector3 to_world(int64_t x, int64_t y, std::optional<int64_t> floor = {});
    // x, y, floor
    static std::tuple<int64_t, int64_t, int64_t> to_cell(Vector3 position);
    static Entity set(int64_t x, int64_t y, std::string_view tile, const TileOptions &options = {});
    // the tile's id
    static std::optional<std::string> get(int64_t x, int64_t y, std::optional<int64_t> floor = {});
    static Entity entity(int64_t x, int64_t y, std::optional<int64_t> floor = {});
    static Value definition(int64_t x, int64_t y, std::optional<int64_t> floor = {});
    static bool clear(int64_t x, int64_t y, std::optional<int64_t> floor = {});
    static void clear_all();
    static std::vector<GridCell> cells();
    // x1, y1, x2, y2
    static std::tuple<std::optional<int64_t>, std::optional<int64_t>, std::optional<int64_t>, std::optional<int64_t>> bounds();
    static void fill(int64_t x1, int64_t y1, int64_t x2, int64_t y2, std::string_view tile, const TileOptions &options = {});
    // just the outline
    static void box(int64_t x1, int64_t y1, int64_t x2, int64_t y2, std::string_view tile, const TileOptions &options = {});
    static bool walkable(int64_t x, int64_t y, std::optional<int64_t> floor = {});
    // blocks sight
    static bool opaque(int64_t x, int64_t y, std::optional<int64_t> floor = {});
    // nothing: not walkable
    static std::optional<double> cost(int64_t x, int64_t y, std::optional<int64_t> floor = {});
    static std::vector<Value> neighbors(int64_t x, int64_t y, std::optional<bool> diagonals = {}, std::optional<bool> only_walkable = {}, std::optional<int64_t> floor = {});
    static bool line_of_sight(int64_t x0, int64_t y0, int64_t x1, int64_t y1, std::optional<int64_t> floor = {});
    // a map drawn in text, or a file of it
    static Value load_map(std::string_view source, const Value &legend, const TileOptions &options = {});
    // rooms and corridors, or pieces joined door to door; the same seed gives the same layout
    static Value generate(const Value &options);
    // makes the tile entities of a layout
    static int64_t build(const Value &layout, const Value &tiles, const TileOptions &options = {});
    // piece: string | table
    static Value stamp(const Value &piece, int64_t x, int64_t y, std::optional<int64_t> rotation = {}, const TileOptions &options = {});
};

// hand-made rooms and corridors in .piece files
struct Pieces {
    static std::optional<std::string> load(std::string_view path, std::optional<std::string_view> id = {});
    static std::tuple<bool, std::optional<std::string>> define(std::string_view id, const Value &definition);
    static Value get(std::string_view id);
    static bool has(std::string_view id);
    static std::vector<std::string> ids(std::optional<std::string_view> tag = {});
    static void clear();
    // a piece as it is after quarter turns
    static Value turned(const Value &piece, int64_t rotation);
    static Value generate(const Value &options);
};

struct Inventory {
    static InventoryObject new_(int64_t size, const InventoryOptions &options = {});
    static bool transfer(const InventoryObject &from, int64_t from_slot, const InventoryObject &to, int64_t to_slot, std::optional<int64_t> count = {});
};

struct Dialogue {
    static void define(std::string_view id, const Value &tree);
    // test: function(context: any): any
    static void condition(std::string_view name, const Function &test);
    // run: function(context: any)
    static void action(std::string_view name, const Function &run);
    // dialogue: string | table
    static DialogueRunner start(const Value &dialogue, const Value &context = {});
    static void set_flag(std::string_view name, const Value &value);
    static Value flag(std::string_view name);
};

struct Shop {
    static ShopObject new_(const ShopOptions &options);
};

struct PrefabFunctions {
    // places a prefab and returns its root
    static Entity spawn(std::string_view path, std::optional<Vector3> position = {}, Entity parent = {});
};

struct Level {
    // next frame: the scene replaces everything but the kept entities
    static void load(std::string_view path, const LevelOptions &options = {});
    // adds a scene now and returns its roots
    static std::vector<Entity> add(std::string_view path);
    // next frame: a parked level goes on as it was left: the same entities, script variables, ground and timers
    static void resume(std::string_view key, const LevelOptions &options = {});
    // the keys of the parked levels
    static std::vector<std::string> parked();
    // forgets a parked level; its scripts are stopped
    static bool discard(std::string_view key);
    // the path given to the last Level.load
    static std::string current();
};

struct Mesh {
    // empty
    static EditableMesh New();
    // parameters by position or by name: { Radius = 2 }
    static EditableMesh Shape(std::string_view name, const Value &parameters = {});
    static std::vector<std::string> Shapes();
    // a solid raised from an outline on the ground
    static EditableMesh FromOutline(const std::vector<Vector2> &points, std::optional<double> height = {});
    // a .emesh file; nothing and why if it cannot be read
    static std::tuple<EditableMesh, std::optional<std::string>> Load(std::string_view path);
};

struct Physics {
    // the first thing hit; max_distance is 1000 when left out
    static std::optional<RayHit> raycast(Vector3 origin, Vector3 direction, std::optional<double> max_distance = {}, const QueryOptions &options = {});
    // the ray through a point of the game view (the mouse when left out): origin, direction; nil outside the view
    static std::tuple<std::optional<Vector3>, std::optional<Vector3>> screen_ray(std::optional<double> x = {}, std::optional<double> y = {});
    // what is under that point (the mouse): the first collider or the ground; options also take max_distance and models = true (models without colliders count)
    static std::optional<RayHit> pick(std::optional<double> x = {}, std::optional<double> y = {}, const QueryOptions &options = {});
    // a sphere or capsule moved by motion: the first thing it hits
    static std::optional<RayHit> sweep(const Shape &shape, Vector3 motion, const QueryOptions &options = {});
    // what the shape touches; with options.terrain, also whether it touches the ground
    static std::tuple<std::vector<Entity>, std::optional<bool>> overlap(const Shape &shape, const QueryOptions &options = {});
    // what is in a trigger collider now
    static std::vector<Entity> inside(Entity trigger);
    // adds impulse / mass to the RigidBody's velocity and wakes it
    static void impulse(Entity entity, Vector3 impulse);
    // after setting a sleeping body's velocity yourself
    static void wake(Entity entity);
    static Vector3 gravity();
    static void set_gravity(Vector3 gravity);
};

struct Save {
    // false and why; slots are letters, digits, _ and -
    static std::tuple<bool, std::optional<std::string>> write(std::string_view slot, const Value &data);
    static Value read(std::string_view slot);
    static bool exists(std::string_view slot);
    static bool delete_(std::string_view slot);
    // the slots, sorted
    static std::vector<std::string> list();
    // where they live
    static std::string folder();
    // everything: level, content entities, Random, Clock and registered sections. While a level is parked: every level whole, with its scripts' variables
    static std::tuple<bool, std::optional<std::string>> game(std::string_view slot, const Value &meta = {}, const SaveOptions &options = {});
    // takes effect next frame, then "game.loaded"
    static bool load_game(std::string_view slot, const LevelOptions &options = {});
    static std::optional<SaveInfo> info(std::string_view slot);
    // your own part of a saved game
    static void register_(std::string_view name, const SaveSection &section);
};

struct Selection {
    // the selected units (a copy)
    static std::vector<Entity> get();
    static int64_t count();
    static bool contains(Entity unit);
    // units: entity | entity[]
    static void set(const Value &units);
    static void clear();
    // units: entity | entity[]
    static void add(const Value &units);
    // units: entity | entity[]
    static void remove(const Value &units);
    static void toggle(Entity unit);
    // what a double click compares: Selectable.type, else the content id, else the model
    static std::string type_of(Entity unit);
    // the Selectable under a pixel of the view; the mouse by default
    static Entity unit_at(std::optional<double> x = {}, std::optional<double> y = {});
    // this team's units in a box of pixels
    static std::vector<Entity> units_in_rect(double x0, double y0, double x1, double y1);
    // a click; nothing under it clears
    static Entity select_at(std::optional<double> x = {}, std::optional<double> y = {}, std::optional<bool> additive = {});
    static std::vector<Entity> select_rect(double x0, double y0, double x1, double y1, std::optional<bool> additive = {});
    // on screen unless on_screen is false
    static std::vector<Entity> select_same_type(Entity unit, std::optional<bool> on_screen = {}, std::optional<bool> additive = {});
    // control group n becomes the selection (Ctrl + number key)
    static void assign_group(int64_t n);
    static void add_to_group(int64_t n);
    static std::vector<Entity> group(int64_t n);
    static bool recall_group(int64_t n, std::optional<bool> focus_camera = {});
    // x, z of the middle of the selection
    static std::tuple<std::optional<double>, std::optional<double>> center(const std::optional<std::vector<Entity>> &units = {});
    // team, click_pixels, drag_pixels, double_click, rings, ring_color, groups
    static void configure(const Value &options);
    // clicks, box dragging, double clicks, number keys and the rings under the selected
    static void enable(const Value &options = {});
    static void disable();
};

struct Orders {
    // arrive, retarget, attack_interval, spacing
    static void configure(const Value &options);
    // n offsets { x, z } in a block, the middle one first
    static std::vector<Value> formation(int64_t n, std::optional<double> spacing = {});
    // order = { kind = "move" | "attack" | "patrol" | "hold" | "stop", ... }; queued adds it to the end
    // units: entity | entity[]
    static void give(const Value &units, const Value &order, std::optional<bool> queued = {});
    // many units spread around the point (options.spread = false: not)
    // units: entity | entity[]
    static void move(const Value &units, Vector3 point, std::optional<bool> queued = {}, const Value &options = {});
    // options.range, options.interval; the event orders.attack fires in range
    // units: entity | entity[]
    static void attack(const Value &units, Entity target, std::optional<bool> queued = {}, const Value &options = {});
    // units: entity | entity[]
    static void patrol(const Value &units, const std::vector<Vector3> &points, std::optional<bool> queued = {});
    // units: entity | entity[]
    static void hold(const Value &units, std::optional<bool> queued = {});
    // forgets every order
    // units: entity | entity[]
    static void stop(const Value &units);
    static Value current(Entity unit);
    static std::vector<Value> queued(Entity unit);
    // the current order and the queued ones
    static int64_t count(Entity unit);
    // the points its orders go to, as { x, y, z }
    static std::vector<Value> waypoints(Entity unit);
    // right click orders the selection (shift queues); options.team, options.can_attack
    static void enable(const Value &options = {});
    static void disable();
    // a mark on the ground where the selected are going
    static void show_markers(std::optional<bool> on = {});
};

struct Placement {
    // cell (metres), origin, max_slope (degrees), max_height_diff, team, good, bad (colours)
    static Value setup(const Value &options);
    // the grid cell under a world point
    static std::tuple<int64_t, int64_t> snap(Vector3 point);
    // the corner cell that centres the footprint on the point
    static std::tuple<int64_t, int64_t> cell_for(const Value &def, Vector3 point, std::optional<int64_t> rotation = {});
    static Vector3 center(const Value &def, int64_t x, int64_t y, std::optional<int64_t> rotation = {});
    static std::vector<Value> cells(const Value &def, int64_t x, int64_t y, std::optional<int64_t> rotation = {});
    static Entity occupant(int64_t x, int64_t y);
    // for buildings the scene already has
    static void occupy(Entity building, int64_t x, int64_t y, std::optional<int64_t> w = {}, std::optional<int64_t> h = {});
    static void release(Entity building);
    static void clear();
    // false and "outside", "blocked", "steep", "uneven", "unexplored" or the check's reason
    static std::tuple<bool, std::optional<std::string>> can_place(const Value &def, int64_t x, int64_t y, std::optional<int64_t> rotation = {});
    // no preview and no checking
    static Entity place(const Value &def, int64_t x, int64_t y, std::optional<int64_t> rotation = {});
    // a preview follows the mouse; click places, R turns, right click or Escape cancels
    static void start(const Value &def);
    static void cancel();
    static Value active();
    static void rotate(std::optional<int64_t> quarter_turns = {});
    static int64_t rotation();
    // moves the preview to a cell without the mouse
    static std::tuple<bool, std::optional<std::string>> preview(int64_t x, int64_t y);
    // places the preview where it is, if it fits
    static Entity confirm();
};

struct UI {
    // an element by name, or a path from a root: "HUD/Score"
    static Entity find(std::string_view path);
    static std::string text(Entity element);
    static void set_text(Entity element, std::string_view text);
    static void show(Entity element, std::optional<bool> on = {});
    static void hide(Entity element);
    static bool visible(Entity element);
    // in canvas units
    static UIRect rect(Entity element);
    // gives a TextBox the keyboard; nothing: takes it back
    static void focus(Entity element = {});
    static Entity focused();
    // the UI took the mouse
    static bool wants_mouse();
    // something is being typed in
    static bool wants_keyboard();
    // the Button was pressed this frame
    static bool pressed(Entity element);
    // "Canvas", "Label", "Button", "TextBox", "Image", "Panel", "CheckBox", "Slider", "ProgressBar", "Column", "Row", "Grid" ...
    static Entity create(std::string_view kind, std::optional<std::string_view> name = {}, Entity parent = {});
    // "pressed", "toggled", "text_changed", "value_changed" ...
    // handler: function(element: entity, value: any)
    static void connect(Entity element, std::string_view event, const Function &handler);
    // the mouse in the element's own space
    static std::tuple<std::optional<double>, std::optional<double>> mouse(Entity element);
    // the element under the mouse
    static Entity pick();
    // even over the UI
    static bool mouse_down(std::optional<int64_t> button = {});
    // wheel turns this frame, when over the UI
    static double wheel();
    // tween(e, "Control.modulate.a", 0, 0.3)
    static Entity tween(Entity element, std::string_view property, double to, std::optional<double> seconds = {}, std::optional<std::string_view> ease = {}, std::optional<double> delay = {});
    static void stop_tweens(Entity element);
    static std::string translate(std::string_view key);
    static bool set_language(std::string_view name);
    static std::string language();
    static std::vector<std::string> languages();
    static bool load_strings(std::string_view path);
    // the element keys and gamepads are on; sets it when given
    static Entity navigation_focus(Entity element = {});
    static void open(Entity dropdown, std::optional<bool> on = {});
    // a ListBox's, Dropdown's or Tabs' picked line, from 0; -1: none
    static int64_t selected(Entity element);
    static void select(Entity element, int64_t index);
    static std::vector<std::string> items(Entity element);
    static void set_items(Entity element, const std::vector<std::string> &items);
    // the mouse in the game's pixels (what Physics.pick uses); nil when it is outside the view
    static std::tuple<std::optional<double>, std::optional<double>> mouse_position();
    // entities (with a Model, or that component) whose position is in a screen rectangle: a box dragged over units
    static std::vector<Entity> entities_in_rect(double x, double y, double w, double h, std::optional<std::string_view> component = {});
    // a DataTable: how many rows the game has
    static void set_row_count(Entity table, int64_t rows);
    // the rows from 'first' (0-based, up to 512), each a list of values
    static void set_cells(Entity table, int64_t first, const std::vector<std::vector<Value>> &rows);
    // the first row showing and how many
    static std::tuple<int64_t, int64_t> view(Entity table);
    // the column its title click picked (-1 none) and whether it is descending
    static std::tuple<int64_t, bool> sort(Entity table);
    // a NodeView: {id, x, y, w, h, text, color={r,g,b}} and {from, to, color}
    static void set_nodes(Entity view, const std::vector<Value> &nodes, const std::optional<std::vector<Value>> &links = {});
    // pans and zooms to show every node
    static void frame_nodes(Entity view);
    // a LineChart's series 1 to 8; up to a million values
    static void set_series(Entity chart, int64_t index, const std::vector<double> &values, std::optional<std::string_view> name = {}, const std::optional<std::vector<int64_t>> &color = {});
};

struct Widgets {
    static Tooltip tooltip(Entity canvas);
    static WidgetWindow window(Entity parent, std::string_view title, double x, double y, double w, double h);
    // shows an Inventory's slots; stacks can be dragged
    static Value item_grid(Entity parent, const InventoryObject &inventory, const Value &options = {});
    static ScrollList scroll_list(Entity parent, double x, double y, double w, double h, std::optional<double> row_height = {});
    static DialogueBox dialogue_box(Entity parent, const Value &options = {});
    static Value shop_screen(Entity parent, const ShopObject &shop, const InventoryObject &inventory, const Tooltip &tooltip = {});
};

struct WorldFunctions {
    // a bare entity
    Entity create() const;
    // a scene entity, with Name, Transform and Hierarchy
    Entity spawn(std::optional<std::string_view> name = {}, Entity parent = {}) const;
    // a scene entity goes with everything under it
    void destroy(Entity entity) const;
    bool alive(Entity entity) const;
    bool has(Entity entity, std::string_view type) const;
    void remove(Entity entity, std::string_view type) const;
    // how many entities have it
    int64_t count(std::string_view type) const;
    std::string name(Entity entity) const;
    void set_name(Entity entity, std::string_view name) const;
    Entity parent(Entity entity) const;
    // no entity: the roots
    std::vector<Entity> children(Entity entity = {}) const;
    bool set_parent(Entity entity, Entity parent = {}, std::optional<bool> keep_world_position = {}) const;
    // in the world
    Vector3 position(Entity entity) const;
    // moves it there, wherever its parent is
    void set_position(Entity entity, Vector3 position) const;
};

// button codes for Input
namespace Mouse {
    inline constexpr detail::Constant LEFT{ "Mouse", "LEFT" };
    inline constexpr detail::Constant RIGHT{ "Mouse", "RIGHT" };
    inline constexpr detail::Constant MIDDLE{ "Mouse", "MIDDLE" };
}

// key codes for Input
namespace Key {
    inline constexpr detail::Constant SPACE{ "Key", "SPACE" };
    inline constexpr detail::Constant ESCAPE{ "Key", "ESCAPE" };
    inline constexpr detail::Constant ENTER{ "Key", "ENTER" };
    inline constexpr detail::Constant TAB{ "Key", "TAB" };
    inline constexpr detail::Constant BACKSPACE{ "Key", "BACKSPACE" };
    inline constexpr detail::Constant LEFT_SHIFT{ "Key", "LEFT_SHIFT" };
    inline constexpr detail::Constant RIGHT_SHIFT{ "Key", "RIGHT_SHIFT" };
    inline constexpr detail::Constant LEFT_CONTROL{ "Key", "LEFT_CONTROL" };
    inline constexpr detail::Constant RIGHT_CONTROL{ "Key", "RIGHT_CONTROL" };
    inline constexpr detail::Constant LEFT_ALT{ "Key", "LEFT_ALT" };
    inline constexpr detail::Constant RIGHT_ALT{ "Key", "RIGHT_ALT" };
    inline constexpr detail::Constant UP{ "Key", "UP" };
    inline constexpr detail::Constant DOWN{ "Key", "DOWN" };
    inline constexpr detail::Constant LEFT{ "Key", "LEFT" };
    inline constexpr detail::Constant RIGHT{ "Key", "RIGHT" };
    inline constexpr detail::Constant F1{ "Key", "F1" };
    inline constexpr detail::Constant F2{ "Key", "F2" };
    inline constexpr detail::Constant F3{ "Key", "F3" };
    inline constexpr detail::Constant F4{ "Key", "F4" };
    inline constexpr detail::Constant F5{ "Key", "F5" };
    inline constexpr detail::Constant F6{ "Key", "F6" };
    inline constexpr detail::Constant F7{ "Key", "F7" };
    inline constexpr detail::Constant F8{ "Key", "F8" };
    inline constexpr detail::Constant F9{ "Key", "F9" };
    inline constexpr detail::Constant F10{ "Key", "F10" };
    inline constexpr detail::Constant F11{ "Key", "F11" };
    inline constexpr detail::Constant F12{ "Key", "F12" };
    inline constexpr detail::Constant A{ "Key", "A" };
    inline constexpr detail::Constant B{ "Key", "B" };
    inline constexpr detail::Constant C{ "Key", "C" };
    inline constexpr detail::Constant D{ "Key", "D" };
    inline constexpr detail::Constant E{ "Key", "E" };
    inline constexpr detail::Constant F{ "Key", "F" };
    inline constexpr detail::Constant G{ "Key", "G" };
    inline constexpr detail::Constant H{ "Key", "H" };
    inline constexpr detail::Constant I{ "Key", "I" };
    inline constexpr detail::Constant J{ "Key", "J" };
    inline constexpr detail::Constant K{ "Key", "K" };
    inline constexpr detail::Constant L{ "Key", "L" };
    inline constexpr detail::Constant M{ "Key", "M" };
    inline constexpr detail::Constant N{ "Key", "N" };
    inline constexpr detail::Constant O{ "Key", "O" };
    inline constexpr detail::Constant P{ "Key", "P" };
    inline constexpr detail::Constant Q{ "Key", "Q" };
    inline constexpr detail::Constant R{ "Key", "R" };
    inline constexpr detail::Constant S{ "Key", "S" };
    inline constexpr detail::Constant T{ "Key", "T" };
    inline constexpr detail::Constant U{ "Key", "U" };
    inline constexpr detail::Constant V{ "Key", "V" };
    inline constexpr detail::Constant W{ "Key", "W" };
    inline constexpr detail::Constant X{ "Key", "X" };
    inline constexpr detail::Constant Y{ "Key", "Y" };
    inline constexpr detail::Constant Z{ "Key", "Z" };
    inline constexpr detail::Constant _0{ "Key", "0" };
    inline constexpr detail::Constant _1{ "Key", "1" };
    inline constexpr detail::Constant _2{ "Key", "2" };
    inline constexpr detail::Constant _3{ "Key", "3" };
    inline constexpr detail::Constant _4{ "Key", "4" };
    inline constexpr detail::Constant _5{ "Key", "5" };
    inline constexpr detail::Constant _6{ "Key", "6" };
    inline constexpr detail::Constant _7{ "Key", "7" };
    inline constexpr detail::Constant _8{ "Key", "8" };
    inline constexpr detail::Constant _9{ "Key", "9" };
}

// codes for Input.AddAction and Input.Rebind; keys are Key.W as they are
namespace Bind {
    inline constexpr detail::Constant MOUSE_LEFT{ "Bind", "MOUSE_LEFT" };
    inline constexpr detail::Constant MOUSE_RIGHT{ "Bind", "MOUSE_RIGHT" };
    inline constexpr detail::Constant MOUSE_MIDDLE{ "Bind", "MOUSE_MIDDLE" };
    inline constexpr detail::Constant PAD_UP{ "Bind", "PAD_UP" };
    inline constexpr detail::Constant PAD_RIGHT{ "Bind", "PAD_RIGHT" };
    inline constexpr detail::Constant PAD_DOWN{ "Bind", "PAD_DOWN" };
    inline constexpr detail::Constant PAD_LEFT{ "Bind", "PAD_LEFT" };
    inline constexpr detail::Constant PAD_Y{ "Bind", "PAD_Y" };
    inline constexpr detail::Constant PAD_B{ "Bind", "PAD_B" };
    inline constexpr detail::Constant PAD_A{ "Bind", "PAD_A" };
    inline constexpr detail::Constant PAD_X{ "Bind", "PAD_X" };
    inline constexpr detail::Constant PAD_LB{ "Bind", "PAD_LB" };
    inline constexpr detail::Constant PAD_LT{ "Bind", "PAD_LT" };
    inline constexpr detail::Constant PAD_RB{ "Bind", "PAD_RB" };
    inline constexpr detail::Constant PAD_RT{ "Bind", "PAD_RT" };
    inline constexpr detail::Constant PAD_BACK{ "Bind", "PAD_BACK" };
    inline constexpr detail::Constant PAD_GUIDE{ "Bind", "PAD_GUIDE" };
    inline constexpr detail::Constant PAD_START{ "Bind", "PAD_START" };
    inline constexpr detail::Constant PAD_LSTICK{ "Bind", "PAD_LSTICK" };
    inline constexpr detail::Constant PAD_RSTICK{ "Bind", "PAD_RSTICK" };
    inline constexpr detail::Constant LEFT_STICK_LEFT{ "Bind", "LEFT_STICK_LEFT" };
    inline constexpr detail::Constant LEFT_STICK_RIGHT{ "Bind", "LEFT_STICK_RIGHT" };
    inline constexpr detail::Constant LEFT_STICK_UP{ "Bind", "LEFT_STICK_UP" };
    inline constexpr detail::Constant LEFT_STICK_DOWN{ "Bind", "LEFT_STICK_DOWN" };
    inline constexpr detail::Constant RIGHT_STICK_LEFT{ "Bind", "RIGHT_STICK_LEFT" };
    inline constexpr detail::Constant RIGHT_STICK_RIGHT{ "Bind", "RIGHT_STICK_RIGHT" };
    inline constexpr detail::Constant RIGHT_STICK_UP{ "Bind", "RIGHT_STICK_UP" };
    inline constexpr detail::Constant RIGHT_STICK_DOWN{ "Bind", "RIGHT_STICK_DOWN" };
}

class State;
// The script of an entity: a class that extends this. The engine calls the functions it has.
struct EntityScript {
    EntityScript() : entity(detail::being_made) {}
    virtual ~EntityScript() = default;
    EntityScript(const EntityScript &) = delete;

    const Entity entity;                      // the one the script is on

    // the host set or changed a named value of this entity
    virtual void on_network_changed(std::string_view /*name*/, const Value &/*value*/, const Value &/*old*/) { detail::missing = true; }
    // once, before the first update
    virtual void start() { detail::missing = true; }
    // every frame; dt is in seconds
    virtual void update(double /*dt*/) { detail::missing = true; }
    // the entity went, or its script was removed or turned off
    virtual void stop() { detail::missing = true; }
    // the file was edited while the game runs
    virtual void reload() { detail::missing = true; }
    // its body starts touching something; nothing: the terrain
    virtual void on_collision(Entity /*other*/) { detail::missing = true; }
    // on the trigger's script and on the script of what entered it
    virtual void on_trigger_enter(Entity /*other*/) { detail::missing = true; }
    virtual void on_trigger_exit(Entity /*other*/) { detail::missing = true; }
    // its SpriteAnimator's clip reached an event
    virtual void on_animation_event(std::string_view /*name*/) { detail::missing = true; }
    // a clip that does not loop finished
    virtual void on_animation_end(std::string_view /*clip*/) { detail::missing = true; }
    // its Timeline passed an event key
    virtual void on_timeline_event(std::string_view /*name*/) { detail::missing = true; }
    // its Timeline reached its end (one that loops never does)
    virtual void on_timeline_end() { detail::missing = true; }
    // its level is about to be parked (Level.load's park option); nothing is called until it is resumed
    virtual void on_parked() { detail::missing = true; }
    // it comes from a saved game (Save.game) with its variables; called instead of start. Add its functions to Events and the Clock again
    virtual void on_loaded() { detail::missing = true; }
    // its level is back: every variable and entity is as it was
    virtual void on_resumed() { detail::missing = true; }
    // its NavAgent arrived
    virtual void on_nav_arrived() { detail::missing = true; }
    // its NavAgent found no way
    virtual void on_nav_failed() { detail::missing = true; }
    // UI: a button was pressed
    virtual void on_pressed() { detail::missing = true; }
    virtual void on_toggled(bool /*on*/) { detail::missing = true; }
    virtual void on_text_changed(std::string_view /*text*/) { detail::missing = true; }
    virtual void on_text_submitted(std::string_view /*text*/) { detail::missing = true; }
    virtual void on_value_changed(double /*value*/) { detail::missing = true; }
    virtual void on_mouse_entered() { detail::missing = true; }
    virtual void on_mouse_exited() { detail::missing = true; }
    // a ListBox, Dropdown or Tabs; from 0. A DataTable: the row; a NodeView: the node's id
    virtual void on_selected(int64_t /*index*/) { detail::missing = true; }
    // a DataTable's title was clicked: sort your data, then give the rows again
    virtual void on_sort(int64_t /*column*/) { detail::missing = true; }
    // a DataTable shows rows you have not given (UI.view for the count): UI.set_cells them
    virtual void on_view(int64_t /*first*/) { detail::missing = true; }
    // a Minimap was clicked (0 left, 1 right): world:get(self, "Minimap").click_x and click_z are the place
    virtual void on_map_clicked(int64_t /*button*/) { detail::missing = true; }
    virtual void on_tween_finished(double /*value*/) { detail::missing = true; }
    virtual void on_focus_entered() { detail::missing = true; }
    virtual void on_focus_exited() { detail::missing = true; }
    virtual void keep_state(State &) {}       // EB_KEEP writes it
};

} // namespace eb
