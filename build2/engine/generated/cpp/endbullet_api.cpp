// Generated from the engine's script API: do not edit.
#include "endbullet.hpp"

namespace eb {

namespace detail {
template <class T> static void read(T &to, const EbValue &from) { to = take<T>(from); }
void put(Row &r, const PathOptions &v) {
    r.add(EB_TABLE);
    put_field(r, "floor", v.floor);
    put_field(r, "diagonals", v.diagonals);
    put_field(r, "walkable", v.walkable);
    put_field(r, "cost", v.cost);
    put_field(r, "blocked", v.blocked);
    put_field(r, "adjacent", v.adjacent);
    put_field(r, "max_cost", v.max_cost);
    put_field(r, "max_nodes", v.max_nodes);
    r.add(EB_END);
}
PathOptions Take<PathOptions>::take(const EbValue &v) {
    PathOptions record;
    each_in(v, [&](const EbValue &key, const EbValue &item) {
        if (key.kind != EB_STRING) return;
        std::string_view name(key.as.string, key.length);
        if (name == "floor") read(record.floor, item);
        else if (name == "diagonals") read(record.diagonals, item);
        else if (name == "walkable") read(record.walkable, item);
        else if (name == "cost") read(record.cost, item);
        else if (name == "blocked") read(record.blocked, item);
        else if (name == "adjacent") read(record.adjacent, item);
        else if (name == "max_cost") read(record.max_cost, item);
        else if (name == "max_nodes") read(record.max_nodes, item);
    });
    return record;
}
void put(Row &r, const ContentKind &v) {
    r.add(EB_TABLE);
    put_field(r, "defaults", v.defaults);
    put_field(r, "required", v.required);
    r.add(EB_END);
}
ContentKind Take<ContentKind>::take(const EbValue &v) {
    ContentKind record;
    each_in(v, [&](const EbValue &key, const EbValue &item) {
        if (key.kind != EB_STRING) return;
        std::string_view name(key.as.string, key.length);
        if (name == "defaults") read(record.defaults, item);
        else if (name == "required") read(record.required, item);
    });
    return record;
}
void put(Row &r, const StatDefinition &v) {
    r.add(EB_TABLE);
    put_field(r, "base", v.base);
    put_field(r, "min", v.min);
    put_field(r, "max", v.max);
    put_field(r, "max_stat", v.max_stat);
    r.add(EB_END);
}
StatDefinition Take<StatDefinition>::take(const EbValue &v) {
    StatDefinition record;
    each_in(v, [&](const EbValue &key, const EbValue &item) {
        if (key.kind != EB_STRING) return;
        std::string_view name(key.as.string, key.length);
        if (name == "base") read(record.base, item);
        else if (name == "min") read(record.min, item);
        else if (name == "max") read(record.max, item);
        else if (name == "max_stat") read(record.max_stat, item);
    });
    return record;
}
void put(Row &r, const ModifierOptions &v) {
    r.add(EB_TABLE);
    put_field(r, "source", v.source);
    put_field(r, "duration", v.duration);
    r.add(EB_END);
}
ModifierOptions Take<ModifierOptions>::take(const EbValue &v) {
    ModifierOptions record;
    each_in(v, [&](const EbValue &key, const EbValue &item) {
        if (key.kind != EB_STRING) return;
        std::string_view name(key.as.string, key.length);
        if (name == "source") read(record.source, item);
        else if (name == "duration") read(record.duration, item);
    });
    return record;
}
void put(Row &r, const StatModifier &v) {
    r.add(EB_TABLE);
    put_field(r, "id", v.id);
    put_field(r, "stat", v.stat);
    put_field(r, "kind", v.kind);
    put_field(r, "value", v.value);
    put_field(r, "source", v.source);
    put_field(r, "expires", v.expires);
    r.add(EB_END);
}
StatModifier Take<StatModifier>::take(const EbValue &v) {
    StatModifier record;
    each_in(v, [&](const EbValue &key, const EbValue &item) {
        if (key.kind != EB_STRING) return;
        std::string_view name(key.as.string, key.length);
        if (name == "id") read(record.id, item);
        else if (name == "stat") read(record.stat, item);
        else if (name == "kind") read(record.kind, item);
        else if (name == "value") read(record.value, item);
        else if (name == "source") read(record.source, item);
        else if (name == "expires") read(record.expires, item);
    });
    return record;
}
void put(Row &r, const GridOptions &v) {
    r.add(EB_TABLE);
    put_field(r, "cell", v.cell);
    put_field(r, "floor_height", v.floor_height);
    put_field(r, "origin", v.origin);
    put_field(r, "kind", v.kind);
    r.add(EB_END);
}
GridOptions Take<GridOptions>::take(const EbValue &v) {
    GridOptions record;
    each_in(v, [&](const EbValue &key, const EbValue &item) {
        if (key.kind != EB_STRING) return;
        std::string_view name(key.as.string, key.length);
        if (name == "cell") read(record.cell, item);
        else if (name == "floor_height") read(record.floor_height, item);
        else if (name == "origin") read(record.origin, item);
        else if (name == "kind") read(record.kind, item);
    });
    return record;
}
void put(Row &r, const TileOptions &v) {
    r.add(EB_TABLE);
    put_field(r, "floor", v.floor);
    put_field(r, "rot", v.rot);
    r.add(EB_END);
}
TileOptions Take<TileOptions>::take(const EbValue &v) {
    TileOptions record;
    each_in(v, [&](const EbValue &key, const EbValue &item) {
        if (key.kind != EB_STRING) return;
        std::string_view name(key.as.string, key.length);
        if (name == "floor") read(record.floor, item);
        else if (name == "rot") read(record.rot, item);
    });
    return record;
}
void put(Row &r, const GridCell &v) {
    r.add(EB_TABLE);
    put_field(r, "x", v.x);
    put_field(r, "y", v.y);
    put_field(r, "floor", v.floor);
    put_field(r, "tile", v.tile);
    put_field(r, "entity", OfEntity{ v.entity });
    r.add(EB_END);
}
GridCell Take<GridCell>::take(const EbValue &v) {
    GridCell record;
    each_in(v, [&](const EbValue &key, const EbValue &item) {
        if (key.kind != EB_STRING) return;
        std::string_view name(key.as.string, key.length);
        if (name == "x") read(record.x, item);
        else if (name == "y") read(record.y, item);
        else if (name == "floor") read(record.floor, item);
        else if (name == "tile") read(record.tile, item);
        else if (name == "entity") read(record.entity, item);
    });
    return record;
}
void put(Row &r, const InventoryOptions &v) {
    r.add(EB_TABLE);
    put_field(r, "accept", v.accept);
    put_field(r, "name", v.name);
    r.add(EB_END);
}
InventoryOptions Take<InventoryOptions>::take(const EbValue &v) {
    InventoryOptions record;
    each_in(v, [&](const EbValue &key, const EbValue &item) {
        if (key.kind != EB_STRING) return;
        std::string_view name(key.as.string, key.length);
        if (name == "accept") read(record.accept, item);
        else if (name == "name") read(record.name, item);
    });
    return record;
}
void put(Row &r, const ItemStack &v) {
    r.add(EB_TABLE);
    put_field(r, "item", v.item);
    put_field(r, "n", v.n);
    r.add(EB_END);
}
ItemStack Take<ItemStack>::take(const EbValue &v) {
    ItemStack record;
    each_in(v, [&](const EbValue &key, const EbValue &item) {
        if (key.kind != EB_STRING) return;
        std::string_view name(key.as.string, key.length);
        if (name == "item") read(record.item, item);
        else if (name == "n") read(record.n, item);
    });
    return record;
}
void put(Row &r, const DialogueChoice &v) {
    r.add(EB_TABLE);
    put_field(r, "text", v.text);
    put_field(r, "index", v.index);
    r.add(EB_END);
}
DialogueChoice Take<DialogueChoice>::take(const EbValue &v) {
    DialogueChoice record;
    each_in(v, [&](const EbValue &key, const EbValue &item) {
        if (key.kind != EB_STRING) return;
        std::string_view name(key.as.string, key.length);
        if (name == "text") read(record.text, item);
        else if (name == "index") read(record.index, item);
    });
    return record;
}
void put(Row &r, const ShopOptions &v) {
    r.add(EB_TABLE);
    put_field(r, "stock", v.stock);
    put_field(r, "buy_rate", v.buy_rate);
    put_field(r, "sell_rate", v.sell_rate);
    r.add(EB_END);
}
ShopOptions Take<ShopOptions>::take(const EbValue &v) {
    ShopOptions record;
    each_in(v, [&](const EbValue &key, const EbValue &item) {
        if (key.kind != EB_STRING) return;
        std::string_view name(key.as.string, key.length);
        if (name == "stock") read(record.stock, item);
        else if (name == "buy_rate") read(record.buy_rate, item);
        else if (name == "sell_rate") read(record.sell_rate, item);
    });
    return record;
}
void put(Row &r, const LevelOptions &v) {
    r.add(EB_TABLE);
    put_field(r, "keep", v.keep);
    put_field(r, "park", v.park);
    put_field(r, "build", v.build);
    r.add(EB_END);
}
LevelOptions Take<LevelOptions>::take(const EbValue &v) {
    LevelOptions record;
    each_in(v, [&](const EbValue &key, const EbValue &item) {
        if (key.kind != EB_STRING) return;
        std::string_view name(key.as.string, key.length);
        if (name == "keep") read(record.keep, item);
        else if (name == "park") read(record.park, item);
        else if (name == "build") read(record.build, item);
    });
    return record;
}
void put(Row &r, const MeshBrush &v) {
    r.add(EB_TABLE);
    put_field(r, "mode", v.mode);
    put_field(r, "center", v.center);
    put_field(r, "normal", v.normal);
    put_field(r, "radius", v.radius);
    put_field(r, "strength", v.strength);
    put_field(r, "hardness", v.hardness);
    put_field(r, "color", v.color);
    r.add(EB_END);
}
MeshBrush Take<MeshBrush>::take(const EbValue &v) {
    MeshBrush record;
    each_in(v, [&](const EbValue &key, const EbValue &item) {
        if (key.kind != EB_STRING) return;
        std::string_view name(key.as.string, key.length);
        if (name == "mode") read(record.mode, item);
        else if (name == "center") read(record.center, item);
        else if (name == "normal") read(record.normal, item);
        else if (name == "radius") read(record.radius, item);
        else if (name == "strength") read(record.strength, item);
        else if (name == "hardness") read(record.hardness, item);
        else if (name == "color") read(record.color, item);
    });
    return record;
}
void put(Row &r, const NetworkSpawnOptions &v) {
    r.add(EB_TABLE);
    put_field(r, "owner", v.owner);
    put_field(r, "rotation", v.rotation);
    put_field(r, "parent", OfEntity{ v.parent });
    put_field(r, "values", v.values);
    r.add(EB_END);
}
NetworkSpawnOptions Take<NetworkSpawnOptions>::take(const EbValue &v) {
    NetworkSpawnOptions record;
    each_in(v, [&](const EbValue &key, const EbValue &item) {
        if (key.kind != EB_STRING) return;
        std::string_view name(key.as.string, key.length);
        if (name == "owner") read(record.owner, item);
        else if (name == "rotation") read(record.rotation, item);
        else if (name == "parent") read(record.parent, item);
        else if (name == "values") read(record.values, item);
    });
    return record;
}
void put(Row &r, const NetworkPlayer &v) {
    r.add(EB_TABLE);
    put_field(r, "id", v.id);
    put_field(r, "name", v.name);
    put_field(r, "ping", v.ping);
    r.add(EB_END);
}
NetworkPlayer Take<NetworkPlayer>::take(const EbValue &v) {
    NetworkPlayer record;
    each_in(v, [&](const EbValue &key, const EbValue &item) {
        if (key.kind != EB_STRING) return;
        std::string_view name(key.as.string, key.length);
        if (name == "id") read(record.id, item);
        else if (name == "name") read(record.name, item);
        else if (name == "ping") read(record.ping, item);
    });
    return record;
}
void put(Row &r, const NetworkFound &v) {
    r.add(EB_TABLE);
    put_field(r, "address", v.address);
    put_field(r, "port", v.port);
    put_field(r, "title", v.title);
    put_field(r, "players", v.players);
    put_field(r, "max_players", v.max_players);
    put_field(r, "password", v.password);
    r.add(EB_END);
}
NetworkFound Take<NetworkFound>::take(const EbValue &v) {
    NetworkFound record;
    each_in(v, [&](const EbValue &key, const EbValue &item) {
        if (key.kind != EB_STRING) return;
        std::string_view name(key.as.string, key.length);
        if (name == "address") read(record.address, item);
        else if (name == "port") read(record.port, item);
        else if (name == "title") read(record.title, item);
        else if (name == "players") read(record.players, item);
        else if (name == "max_players") read(record.max_players, item);
        else if (name == "password") read(record.password, item);
    });
    return record;
}
void put(Row &r, const QueryOptions &v) {
    r.add(EB_TABLE);
    put_field(r, "mask", v.mask);
    put_field(r, "ignore", OfEntity{ v.ignore });
    put_field(r, "triggers", v.triggers);
    put_field(r, "terrain", v.terrain);
    put_field(r, "max_distance", v.max_distance);
    put_field(r, "models", v.models);
    r.add(EB_END);
}
QueryOptions Take<QueryOptions>::take(const EbValue &v) {
    QueryOptions record;
    each_in(v, [&](const EbValue &key, const EbValue &item) {
        if (key.kind != EB_STRING) return;
        std::string_view name(key.as.string, key.length);
        if (name == "mask") read(record.mask, item);
        else if (name == "ignore") read(record.ignore, item);
        else if (name == "triggers") read(record.triggers, item);
        else if (name == "terrain") read(record.terrain, item);
        else if (name == "max_distance") read(record.max_distance, item);
        else if (name == "models") read(record.models, item);
    });
    return record;
}
void put(Row &r, const Shape &v) {
    r.add(EB_TABLE);
    put_field(r, "type", v.type);
    put_field(r, "center", v.center);
    put_field(r, "radius", v.radius);
    put_field(r, "a", v.a);
    put_field(r, "b", v.b);
    put_field(r, "half", v.half);
    put_field(r, "rotation", v.rotation);
    r.add(EB_END);
}
Shape Take<Shape>::take(const EbValue &v) {
    Shape record;
    each_in(v, [&](const EbValue &key, const EbValue &item) {
        if (key.kind != EB_STRING) return;
        std::string_view name(key.as.string, key.length);
        if (name == "type") read(record.type, item);
        else if (name == "center") read(record.center, item);
        else if (name == "radius") read(record.radius, item);
        else if (name == "a") read(record.a, item);
        else if (name == "b") read(record.b, item);
        else if (name == "half") read(record.half, item);
        else if (name == "rotation") read(record.rotation, item);
    });
    return record;
}
void put(Row &r, const RayHit &v) {
    r.add(EB_TABLE);
    put_field(r, "entity", OfEntity{ v.entity });
    put_field(r, "point", v.point);
    put_field(r, "normal", v.normal);
    put_field(r, "distance", v.distance);
    put_field(r, "fraction", v.fraction);
    put_field(r, "terrain", v.terrain);
    r.add(EB_END);
}
RayHit Take<RayHit>::take(const EbValue &v) {
    RayHit record;
    each_in(v, [&](const EbValue &key, const EbValue &item) {
        if (key.kind != EB_STRING) return;
        std::string_view name(key.as.string, key.length);
        if (name == "entity") read(record.entity, item);
        else if (name == "point") read(record.point, item);
        else if (name == "normal") read(record.normal, item);
        else if (name == "distance") read(record.distance, item);
        else if (name == "fraction") read(record.fraction, item);
        else if (name == "terrain") read(record.terrain, item);
    });
    return record;
}
void put(Row &r, const SaveOptions &v) {
    r.add(EB_TABLE);
    put_field(r, "whole", v.whole);
    r.add(EB_END);
}
SaveOptions Take<SaveOptions>::take(const EbValue &v) {
    SaveOptions record;
    each_in(v, [&](const EbValue &key, const EbValue &item) {
        if (key.kind != EB_STRING) return;
        std::string_view name(key.as.string, key.length);
        if (name == "whole") read(record.whole, item);
    });
    return record;
}
void put(Row &r, const SaveInfo &v) {
    r.add(EB_TABLE);
    put_field(r, "meta", v.meta);
    put_field(r, "saved_at", v.saved_at);
    put_field(r, "level", v.level);
    r.add(EB_END);
}
SaveInfo Take<SaveInfo>::take(const EbValue &v) {
    SaveInfo record;
    each_in(v, [&](const EbValue &key, const EbValue &item) {
        if (key.kind != EB_STRING) return;
        std::string_view name(key.as.string, key.length);
        if (name == "meta") read(record.meta, item);
        else if (name == "saved_at") read(record.saved_at, item);
        else if (name == "level") read(record.level, item);
    });
    return record;
}
void put(Row &r, const SaveSection &v) {
    r.add(EB_TABLE);
    put_field(r, "save", v.save);
    put_field(r, "load", v.load);
    r.add(EB_END);
}
SaveSection Take<SaveSection>::take(const EbValue &v) {
    SaveSection record;
    each_in(v, [&](const EbValue &key, const EbValue &item) {
        if (key.kind != EB_STRING) return;
        std::string_view name(key.as.string, key.length);
        if (name == "save") read(record.save, item);
        else if (name == "load") read(record.load, item);
    });
    return record;
}
void put(Row &r, const UIRect &v) {
    r.add(EB_TABLE);
    put_field(r, "x", v.x);
    put_field(r, "y", v.y);
    put_field(r, "w", v.w);
    put_field(r, "h", v.h);
    r.add(EB_END);
}
UIRect Take<UIRect>::take(const EbValue &v) {
    UIRect record;
    each_in(v, [&](const EbValue &key, const EbValue &item) {
        if (key.kind != EB_STRING) return;
        std::string_view name(key.as.string, key.length);
        if (name == "x") read(record.x, item);
        else if (name == "y") read(record.y, item);
        else if (name == "w") read(record.w, item);
        else if (name == "h") read(record.h, item);
    });
    return record;
}
void put(Row &r, const WidgetWindow &v) {
    r.add(EB_TABLE);
    put_field(r, "root", OfEntity{ v.root });
    put_field(r, "body", OfEntity{ v.body });
    put_field(r, "close", OfEntity{ v.close });
    put_field(r, "title", OfEntity{ v.title });
    r.add(EB_END);
}
WidgetWindow Take<WidgetWindow>::take(const EbValue &v) {
    WidgetWindow record;
    each_in(v, [&](const EbValue &key, const EbValue &item) {
        if (key.kind != EB_STRING) return;
        std::string_view name(key.as.string, key.length);
        if (name == "root") read(record.root, item);
        else if (name == "body") read(record.body, item);
        else if (name == "close") read(record.close, item);
        else if (name == "title") read(record.title, item);
    });
    return record;
}
} // namespace detail

double Accessibility::TextScale() {
    static detail::EngineFunction engine_{ "Accessibility", "TextScale" };
    return engine_.call<double>();
}
void Accessibility::SetTextScale(double scale) {
    static detail::EngineFunction engine_{ "Accessibility", "SetTextScale" };
    return engine_.call<void>(scale);
}
bool Accessibility::HighContrast() {
    static detail::EngineFunction engine_{ "Accessibility", "HighContrast" };
    return engine_.call<bool>();
}
void Accessibility::SetHighContrast(bool on) {
    static detail::EngineFunction engine_{ "Accessibility", "SetHighContrast" };
    return engine_.call<void>(on);
}
bool Accessibility::ReduceMotion() {
    static detail::EngineFunction engine_{ "Accessibility", "ReduceMotion" };
    return engine_.call<bool>();
}
void Accessibility::SetReduceMotion(bool on) {
    static detail::EngineFunction engine_{ "Accessibility", "SetReduceMotion" };
    return engine_.call<void>(on);
}
void Accessibility::Reset() {
    static detail::EngineFunction engine_{ "Accessibility", "Reset" };
    return engine_.call<void>();
}
bool AnimationGraph::SetFloat(Entity entity, std::string_view name, double value) {
    static detail::EngineFunction engine_{ "AnimationGraph", "SetFloat" };
    return engine_.call<bool>(detail::OfEntity{ entity }, name, value);
}
bool AnimationGraph::SetBool(Entity entity, std::string_view name, bool value) {
    static detail::EngineFunction engine_{ "AnimationGraph", "SetBool" };
    return engine_.call<bool>(detail::OfEntity{ entity }, name, value);
}
bool AnimationGraph::Trigger(Entity entity, std::string_view name) {
    static detail::EngineFunction engine_{ "AnimationGraph", "Trigger" };
    return engine_.call<bool>(detail::OfEntity{ entity }, name);
}
double AnimationGraph::GetFloat(Entity entity, std::string_view name) {
    static detail::EngineFunction engine_{ "AnimationGraph", "GetFloat" };
    return engine_.call<double>(detail::OfEntity{ entity }, name);
}
std::string AnimationGraph::State(Entity entity) {
    static detail::EngineFunction engine_{ "AnimationGraph", "State" };
    return engine_.call<std::string>(detail::OfEntity{ entity });
}
double Audio::BusVolume(std::string_view bus) {
    static detail::EngineFunction engine_{ "Audio", "BusVolume" };
    return engine_.call<double>(bus);
}
void Audio::SetBusVolume(std::string_view bus, double volume) {
    static detail::EngineFunction engine_{ "Audio", "SetBusVolume" };
    return engine_.call<void>(bus, volume);
}
void Audio::SetBusMuted(std::string_view bus, bool muted) {
    static detail::EngineFunction engine_{ "Audio", "SetBusMuted" };
    return engine_.call<void>(bus, muted);
}
bool Audio::BusMuted(std::string_view bus) {
    static detail::EngineFunction engine_{ "Audio", "BusMuted" };
    return engine_.call<bool>(bus);
}
bool Audio::LoadSettings() {
    static detail::EngineFunction engine_{ "Audio", "LoadSettings" };
    return engine_.call<bool>();
}
bool Audio::SaveSettings() {
    static detail::EngineFunction engine_{ "Audio", "SaveSettings" };
    return engine_.call<bool>();
}
void Audio::ResetBuses() {
    static detail::EngineFunction engine_{ "Audio", "ResetBuses" };
    return engine_.call<void>();
}
int64_t Audio::Play(std::string_view sound, std::string_view bus, double volume) {
    static detail::EngineFunction engine_{ "Audio", "Play" };
    return engine_.call<int64_t>(sound, bus, volume);
}
int64_t Audio::PlayAt(std::string_view sound, Vector3 position, std::string_view bus, double volume, double min_distance, double max_distance) {
    static detail::EngineFunction engine_{ "Audio", "PlayAt" };
    return engine_.call<int64_t>(sound, position, bus, volume, min_distance, max_distance);
}
int64_t Audio::PlayLoop(std::string_view sound, Vector3 position, std::string_view bus, double volume, double min_distance, double max_distance) {
    static detail::EngineFunction engine_{ "Audio", "PlayLoop" };
    return engine_.call<int64_t>(sound, position, bus, volume, min_distance, max_distance);
}
void Audio::Stop(int64_t handle) {
    static detail::EngineFunction engine_{ "Audio", "Stop" };
    return engine_.call<void>(handle);
}
bool Audio::IsPlaying(int64_t handle) {
    static detail::EngineFunction engine_{ "Audio", "IsPlaying" };
    return engine_.call<bool>(handle);
}
void Audio::SetPosition(int64_t handle, Vector3 position) {
    static detail::EngineFunction engine_{ "Audio", "SetPosition" };
    return engine_.call<void>(handle, position);
}
void Audio::SetVolume(int64_t handle, double volume) {
    static detail::EngineFunction engine_{ "Audio", "SetVolume" };
    return engine_.call<void>(handle, volume);
}
int64_t Audio::VoiceCount() {
    static detail::EngineFunction engine_{ "Audio", "VoiceCount" };
    return engine_.call<int64_t>();
}
void Audio::PlayMusic(std::string_view sound, double fade_seconds) {
    static detail::EngineFunction engine_{ "Audio", "PlayMusic" };
    return engine_.call<void>(sound, fade_seconds);
}
void Audio::StopMusic(double fade_seconds) {
    static detail::EngineFunction engine_{ "Audio", "StopMusic" };
    return engine_.call<void>(fade_seconds);
}
bool Audio::MusicPlaying() {
    static detail::EngineFunction engine_{ "Audio", "MusicPlaying" };
    return engine_.call<bool>();
}
void Audio::PlaySource(Entity entity) {
    static detail::EngineFunction engine_{ "Audio", "PlaySource" };
    return engine_.call<void>(detail::OfEntity{ entity });
}
void Audio::StopSource(Entity entity) {
    static detail::EngineFunction engine_{ "Audio", "StopSource" };
    return engine_.call<void>(detail::OfEntity{ entity });
}
Entity Decal::Place(std::string_view material, Vector3 at, Vector3 normal, double size, double turn, double seconds) {
    static detail::EngineFunction engine_{ "Decal", "Place" };
    return engine_.call<Entity>(material, at, normal, size, turn, seconds);
}
void Input::Bind(int64_t action, int64_t key) {
    static detail::EngineFunction engine_{ "Input", "Bind" };
    return engine_.call<void>(action, key);
}
bool Input::Down(int64_t action) {
    static detail::EngineFunction engine_{ "Input", "Down" };
    return engine_.call<bool>(action);
}
bool Input::Pressed(int64_t action) {
    static detail::EngineFunction engine_{ "Input", "Pressed" };
    return engine_.call<bool>(action);
}
std::tuple<double, double> Input::MouseDelta() {
    static detail::EngineFunction engine_{ "Input", "MouseDelta" };
    return engine_.call<std::tuple<double, double>>();
}
void Input::SetMouseLocked(bool locked) {
    static detail::EngineFunction engine_{ "Input", "SetMouseLocked" };
    return engine_.call<void>(locked);
}
bool Input::MouseLocked() {
    static detail::EngineFunction engine_{ "Input", "MouseLocked" };
    return engine_.call<bool>();
}
bool Input::KeyDown(int64_t key) {
    static detail::EngineFunction engine_{ "Input", "KeyDown" };
    return engine_.call<bool>(key);
}
bool Input::KeyPressed(int64_t key) {
    static detail::EngineFunction engine_{ "Input", "KeyPressed" };
    return engine_.call<bool>(key);
}
bool Input::KeyReleased(int64_t key) {
    static detail::EngineFunction engine_{ "Input", "KeyReleased" };
    return engine_.call<bool>(key);
}
bool Input::MouseDown(int64_t button) {
    static detail::EngineFunction engine_{ "Input", "MouseDown" };
    return engine_.call<bool>(button);
}
bool Input::MousePressed(int64_t button) {
    static detail::EngineFunction engine_{ "Input", "MousePressed" };
    return engine_.call<bool>(button);
}
void Input::AddAction(std::string_view action, int64_t key, int64_t other_key, int64_t pad) {
    static detail::EngineFunction engine_{ "Input", "AddAction" };
    return engine_.call<void>(action, key, other_key, pad);
}
bool Input::ActionDown(std::string_view action) {
    static detail::EngineFunction engine_{ "Input", "ActionDown" };
    return engine_.call<bool>(action);
}
bool Input::ActionPressed(std::string_view action) {
    static detail::EngineFunction engine_{ "Input", "ActionPressed" };
    return engine_.call<bool>(action);
}
double Input::ActionValue(std::string_view action) {
    static detail::EngineFunction engine_{ "Input", "ActionValue" };
    return engine_.call<double>(action);
}
int64_t Input::ActionCount() {
    static detail::EngineFunction engine_{ "Input", "ActionCount" };
    return engine_.call<int64_t>();
}
std::string Input::ActionName(int64_t index) {
    static detail::EngineFunction engine_{ "Input", "ActionName" };
    return engine_.call<std::string>(index);
}
int64_t Input::Binding(std::string_view action, int64_t slot) {
    static detail::EngineFunction engine_{ "Input", "Binding" };
    return engine_.call<int64_t>(action, slot);
}
void Input::Rebind(std::string_view action, int64_t slot, int64_t code) {
    static detail::EngineFunction engine_{ "Input", "Rebind" };
    return engine_.call<void>(action, slot, code);
}
void Input::ResetBindings() {
    static detail::EngineFunction engine_{ "Input", "ResetBindings" };
    return engine_.call<void>();
}
std::string Input::CodeName(int64_t code) {
    static detail::EngineFunction engine_{ "Input", "CodeName" };
    return engine_.call<std::string>(code);
}
std::string Input::Conflict(std::string_view action, int64_t code) {
    static detail::EngineFunction engine_{ "Input", "Conflict" };
    return engine_.call<std::string>(action, code);
}
void Input::StartRebind(std::string_view action, int64_t slot) {
    static detail::EngineFunction engine_{ "Input", "StartRebind" };
    return engine_.call<void>(action, slot);
}
bool Input::Rebinding() {
    static detail::EngineFunction engine_{ "Input", "Rebinding" };
    return engine_.call<bool>();
}
void Input::CancelRebind() {
    static detail::EngineFunction engine_{ "Input", "CancelRebind" };
    return engine_.call<void>();
}
void Input::SetToggle(std::string_view action, bool toggle) {
    static detail::EngineFunction engine_{ "Input", "SetToggle" };
    return engine_.call<void>(action, toggle);
}
bool Input::Toggle(std::string_view action) {
    static detail::EngineFunction engine_{ "Input", "Toggle" };
    return engine_.call<bool>(action);
}
double Input::LookSensitivity() {
    static detail::EngineFunction engine_{ "Input", "LookSensitivity" };
    return engine_.call<double>();
}
void Input::SetLookSensitivity(double multiplier) {
    static detail::EngineFunction engine_{ "Input", "SetLookSensitivity" };
    return engine_.call<void>(multiplier);
}
bool Input::LookInvertY() {
    static detail::EngineFunction engine_{ "Input", "LookInvertY" };
    return engine_.call<bool>();
}
void Input::SetLookInvertY(bool invert) {
    static detail::EngineFunction engine_{ "Input", "SetLookInvertY" };
    return engine_.call<void>(invert);
}
void Log::Print(std::string_view text) {
    static detail::EngineFunction engine_{ "Log", "Print" };
    return engine_.call<void>(text);
}
void Log::PrintWarning(std::string_view text) {
    static detail::EngineFunction engine_{ "Log", "PrintWarning" };
    return engine_.call<void>(text);
}
void Log::PrintError(std::string_view text) {
    static detail::EngineFunction engine_{ "Log", "PrintError" };
    return engine_.call<void>(text);
}
int64_t Material::PicturesLeft() {
    static detail::EngineFunction engine_{ "Material", "PicturesLeft" };
    return engine_.call<int64_t>();
}
void Material::WaitForPictures() {
    static detail::EngineFunction engine_{ "Material", "WaitForPictures" };
    return engine_.call<void>();
}
bool Navigation::SetTarget(Entity entity, Vector3 target) {
    static detail::EngineFunction engine_{ "Navigation", "SetTarget" };
    return engine_.call<bool>(detail::OfEntity{ entity }, target);
}
void Navigation::Stop(Entity entity) {
    static detail::EngineFunction engine_{ "Navigation", "Stop" };
    return engine_.call<void>(detail::OfEntity{ entity });
}
std::string Navigation::State(Entity entity) {
    static detail::EngineFunction engine_{ "Navigation", "State" };
    return engine_.call<std::string>(detail::OfEntity{ entity });
}
int64_t Navigation::SetGroupTarget(int64_t group, Vector3 target) {
    static detail::EngineFunction engine_{ "Navigation", "SetGroupTarget" };
    return engine_.call<int64_t>(group, target);
}
bool Navigation::SetObstacle(Entity entity, bool enabled) {
    static detail::EngineFunction engine_{ "Navigation", "SetObstacle" };
    return engine_.call<bool>(detail::OfEntity{ entity }, enabled);
}
void Navigation::SetPathBudget(int64_t spans) {
    static detail::EngineFunction engine_{ "Navigation", "SetPathBudget" };
    return engine_.call<void>(spans);
}
std::optional<std::vector<Vector3>> Navigation::find(Vector3 from, Vector3 to, std::optional<bool> partial) {
    static detail::EngineFunction engine_{ "Navigation", "find" };
    return engine_.call<std::optional<std::vector<Vector3>>>(from, to, partial);
}
std::optional<Vector3> Navigation::nearest(Vector3 point, std::optional<double> max_distance) {
    static detail::EngineFunction engine_{ "Navigation", "nearest" };
    return engine_.call<std::optional<Vector3>>(point, max_distance);
}
bool Navigation::walkable(Vector3 from, Vector3 to) {
    static detail::EngineFunction engine_{ "Navigation", "walkable" };
    return engine_.call<bool>(from, to);
}
bool Navigation::blocked(Vector3 point) {
    static detail::EngineFunction engine_{ "Navigation", "blocked" };
    return engine_.call<bool>(point);
}
bool Navigation::ready() {
    static detail::EngineFunction engine_{ "Navigation", "ready" };
    return engine_.call<bool>();
}
std::tuple<bool, std::optional<int64_t>> Navigation::bake() {
    static detail::EngineFunction engine_{ "Navigation", "bake" };
    return engine_.call<std::tuple<bool, std::optional<int64_t>>>();
}
std::optional<int64_t> Navigation::bake_cells(std::optional<bool> overwrite) {
    static detail::EngineFunction engine_{ "Navigation", "bake_cells" };
    return engine_.call<std::optional<int64_t>>(overwrite);
}
bool Navigation::load(std::string_view path) {
    static detail::EngineFunction engine_{ "Navigation", "load" };
    return engine_.call<bool>(path);
}
bool Navigation::save(std::string_view path) {
    static detail::EngineFunction engine_{ "Navigation", "save" };
    return engine_.call<bool>(path);
}
bool Network::Host(int64_t port, int64_t max_players) {
    static detail::EngineFunction engine_{ "Network", "Host" };
    return engine_.call<bool>(port, max_players);
}
bool Network::Join(std::string_view address, int64_t port) {
    static detail::EngineFunction engine_{ "Network", "Join" };
    return engine_.call<bool>(address, port);
}
void Network::Leave() {
    static detail::EngineFunction engine_{ "Network", "Leave" };
    return engine_.call<void>();
}
bool Network::IsHost() {
    static detail::EngineFunction engine_{ "Network", "IsHost" };
    return engine_.call<bool>();
}
bool Network::IsOnline() {
    static detail::EngineFunction engine_{ "Network", "IsOnline" };
    return engine_.call<bool>();
}
std::string Network::Status() {
    static detail::EngineFunction engine_{ "Network", "Status" };
    return engine_.call<std::string>();
}
bool Network::IsDedicated() {
    static detail::EngineFunction engine_{ "Network", "IsDedicated" };
    return engine_.call<bool>();
}
int64_t Network::Port() {
    static detail::EngineFunction engine_{ "Network", "Port" };
    return engine_.call<int64_t>();
}
void Network::SetPlayerName(std::string_view name) {
    static detail::EngineFunction engine_{ "Network", "SetPlayerName" };
    return engine_.call<void>(name);
}
void Network::SetPassword(std::string_view password) {
    static detail::EngineFunction engine_{ "Network", "SetPassword" };
    return engine_.call<void>(password);
}
void Network::SetGameTitle(std::string_view title) {
    static detail::EngineFunction engine_{ "Network", "SetGameTitle" };
    return engine_.call<void>(title);
}
int64_t Network::LocalPlayer() {
    static detail::EngineFunction engine_{ "Network", "LocalPlayer" };
    return engine_.call<int64_t>();
}
int64_t Network::PlayerCount() {
    static detail::EngineFunction engine_{ "Network", "PlayerCount" };
    return engine_.call<int64_t>();
}
bool Network::HasPlayer(int64_t player) {
    static detail::EngineFunction engine_{ "Network", "HasPlayer" };
    return engine_.call<bool>(player);
}
std::string Network::PlayerName(int64_t player) {
    static detail::EngineFunction engine_{ "Network", "PlayerName" };
    return engine_.call<std::string>(player);
}
double Network::Ping(int64_t player) {
    static detail::EngineFunction engine_{ "Network", "Ping" };
    return engine_.call<double>(player);
}
void Network::Kick(int64_t player, std::string_view reason) {
    static detail::EngineFunction engine_{ "Network", "Kick" };
    return engine_.call<void>(player, reason);
}
void Network::Search(int64_t port) {
    static detail::EngineFunction engine_{ "Network", "Search" };
    return engine_.call<void>(port);
}
int64_t Network::EntityId(Entity entity) {
    static detail::EngineFunction engine_{ "Network", "EntityId" };
    return engine_.call<int64_t>(detail::OfEntity{ entity });
}
Entity Network::EntityFromId(int64_t id) {
    static detail::EngineFunction engine_{ "Network", "EntityFromId" };
    return engine_.call<Entity>(id);
}
int64_t Network::Owner(Entity entity) {
    static detail::EngineFunction engine_{ "Network", "Owner" };
    return engine_.call<int64_t>(detail::OfEntity{ entity });
}
bool Network::IsMine(Entity entity) {
    static detail::EngineFunction engine_{ "Network", "IsMine" };
    return engine_.call<bool>(detail::OfEntity{ entity });
}
void Network::SetOwner(Entity entity, int64_t player) {
    static detail::EngineFunction engine_{ "Network", "SetOwner" };
    return engine_.call<void>(detail::OfEntity{ entity }, player);
}
void Network::Teleport(Entity entity, Vector3 position) {
    static detail::EngineFunction engine_{ "Network", "Teleport" };
    return engine_.call<void>(detail::OfEntity{ entity }, position);
}
double Network::Time() {
    static detail::EngineFunction engine_{ "Network", "Time" };
    return engine_.call<double>();
}
void Network::SetTickRate(int64_t per_second) {
    static detail::EngineFunction engine_{ "Network", "SetTickRate" };
    return engine_.call<void>(per_second);
}
void Network::Simulate(double latency_ms, double jitter_ms, double loss_percent) {
    static detail::EngineFunction engine_{ "Network", "Simulate" };
    return engine_.call<void>(latency_ms, jitter_ms, loss_percent);
}
int64_t Network::BytesPerSecond() {
    static detail::EngineFunction engine_{ "Network", "BytesPerSecond" };
    return engine_.call<int64_t>();
}
bool Network::RemoveData(std::string_view name) {
    static detail::EngineFunction engine_{ "Network", "RemoveData" };
    return engine_.call<bool>(name);
}
int64_t Network::DataVersion(std::string_view name) {
    static detail::EngineFunction engine_{ "Network", "DataVersion" };
    return engine_.call<int64_t>(name);
}
bool Network::DataReady() {
    static detail::EngineFunction engine_{ "Network", "DataReady" };
    return engine_.call<bool>();
}
void Network::VerifyData() {
    static detail::EngineFunction engine_{ "Network", "VerifyData" };
    return engine_.call<void>();
}
void Network::SetDataRate(int64_t bytes_per_second) {
    static detail::EngineFunction engine_{ "Network", "SetDataRate" };
    return engine_.call<void>(bytes_per_second);
}
Entity Network::Spawn(std::string_view prefab, std::optional<Vector3> position, const NetworkSpawnOptions &options) {
    static detail::EngineFunction engine_{ "Network", "Spawn" };
    return engine_.call<Entity>(prefab, position, detail::OrNil{ options });
}
std::vector<NetworkPlayer> Network::Players() {
    static detail::EngineFunction engine_{ "Network", "Players" };
    return engine_.call<std::vector<NetworkPlayer>>();
}
void Network::Set(Entity entity, std::string_view name, const Value &value) {
    static detail::EngineFunction engine_{ "Network", "Set" };
    return engine_.call<void>(detail::OfEntity{ entity }, name, value);
}
bool Network::SetData(std::string_view name, std::string_view bytes) {
    static detail::EngineFunction engine_{ "Network", "SetData" };
    return engine_.call<bool>(name, bytes);
}
bool Network::PatchData(std::string_view name, int64_t offset, std::string_view bytes) {
    static detail::EngineFunction engine_{ "Network", "PatchData" };
    return engine_.call<bool>(name, offset, bytes);
}
std::optional<std::string> Network::GetData(std::string_view name) {
    static detail::EngineFunction engine_{ "Network", "GetData" };
    return engine_.call<std::optional<std::string>>(name);
}
Value Network::Get(Entity entity, std::string_view name, const Value &default_) {
    static detail::EngineFunction engine_{ "Network", "Get" };
    return engine_.call<Value>(detail::OfEntity{ entity }, name, default_);
}
void Network::On(std::string_view name, const Function &handler) {
    static detail::EngineFunction engine_{ "Network", "On" };
    return engine_.call<void>(name, handler);
}
bool Network::SendHost_list(std::string_view name, const std::vector<Value> &values) {
    static detail::EngineFunction engine_{ "Network", "SendHost" };
    return engine_.call<bool>(name, detail::Spread{ values });
}
bool Network::SendAll_list(std::string_view name, const std::vector<Value> &values) {
    static detail::EngineFunction engine_{ "Network", "SendAll" };
    return engine_.call<bool>(name, detail::Spread{ values });
}
bool Network::SendTo_list(int64_t player, std::string_view name, const std::vector<Value> &values) {
    static detail::EngineFunction engine_{ "Network", "SendTo" };
    return engine_.call<bool>(player, name, detail::Spread{ values });
}
bool Network::CallHost_list(Entity entity, std::string_view name, const std::vector<Value> &values) {
    static detail::EngineFunction engine_{ "Network", "CallHost" };
    return engine_.call<bool>(detail::OfEntity{ entity }, name, detail::Spread{ values });
}
bool Network::CallAll_list(Entity entity, std::string_view name, const std::vector<Value> &values) {
    static detail::EngineFunction engine_{ "Network", "CallAll" };
    return engine_.call<bool>(detail::OfEntity{ entity }, name, detail::Spread{ values });
}
bool Network::CallOwner_list(Entity entity, std::string_view name, const std::vector<Value> &values) {
    static detail::EngineFunction engine_{ "Network", "CallOwner" };
    return engine_.call<bool>(detail::OfEntity{ entity }, name, detail::Spread{ values });
}
void Noise::SetSeed(int64_t seed) {
    static detail::EngineFunction engine_{ "Noise", "SetSeed" };
    return engine_.call<void>(seed);
}
int64_t Noise::Seed() {
    static detail::EngineFunction engine_{ "Noise", "Seed" };
    return engine_.call<int64_t>();
}
double Noise::Value3(double x, double y, double z) {
    static detail::EngineFunction engine_{ "Noise", "Value3" };
    return engine_.call<double>(x, y, z);
}
double Noise::Fractal3(double x, double y, double z, int64_t octaves) {
    static detail::EngineFunction engine_{ "Noise", "Fractal3" };
    return engine_.call<double>(x, y, z, octaves);
}
void Physics2D::SetGravity(Vector2 gravity) {
    static detail::EngineFunction engine_{ "Physics2D", "SetGravity" };
    return engine_.call<void>(gravity);
}
Vector2 Physics2D::MoveAndSlide(Entity entity, Vector2 velocity, double dt) {
    static detail::EngineFunction engine_{ "Physics2D", "MoveAndSlide" };
    return engine_.call<Vector2>(detail::OfEntity{ entity }, velocity, dt);
}
bool Physics2D::OnFloor(Entity entity) {
    static detail::EngineFunction engine_{ "Physics2D", "OnFloor" };
    return engine_.call<bool>(detail::OfEntity{ entity });
}
bool Physics2D::OnWall(Entity entity) {
    static detail::EngineFunction engine_{ "Physics2D", "OnWall" };
    return engine_.call<bool>(detail::OfEntity{ entity });
}
bool Physics2D::OnCeiling(Entity entity) {
    static detail::EngineFunction engine_{ "Physics2D", "OnCeiling" };
    return engine_.call<bool>(detail::OfEntity{ entity });
}
Entity Physics2D::Raycast(Vector2 from, Vector2 to) {
    static detail::EngineFunction engine_{ "Physics2D", "Raycast" };
    return engine_.call<Entity>(from, to);
}
Vector2 Physics2D::RaycastPoint(Vector2 from, Vector2 to) {
    static detail::EngineFunction engine_{ "Physics2D", "RaycastPoint" };
    return engine_.call<Vector2>(from, to);
}
Entity Physics2D::OverlapBox(Vector2 centre, Vector2 size) {
    static detail::EngineFunction engine_{ "Physics2D", "OverlapBox" };
    return engine_.call<Entity>(centre, size);
}
Entity Physics2D::OverlapCircle(Vector2 centre, double radius) {
    static detail::EngineFunction engine_{ "Physics2D", "OverlapCircle" };
    return engine_.call<Entity>(centre, radius);
}
std::string Quality::Level() {
    static detail::EngineFunction engine_{ "Quality", "Level" };
    return engine_.call<std::string>();
}
bool Quality::SetLevel(std::string_view name) {
    static detail::EngineFunction engine_{ "Quality", "SetLevel" };
    return engine_.call<bool>(name);
}
double Quality::Get(std::string_view name) {
    static detail::EngineFunction engine_{ "Quality", "Get" };
    return engine_.call<double>(name);
}
bool Quality::Set(std::string_view name, double value) {
    static detail::EngineFunction engine_{ "Quality", "Set" };
    return engine_.call<bool>(name, value);
}
void Quality::Reset() {
    static detail::EngineFunction engine_{ "Quality", "Reset" };
    return engine_.call<void>();
}
void ReflectionProbe::Capture(Entity entity) {
    static detail::EngineFunction engine_{ "ReflectionProbe", "Capture" };
    return engine_.call<void>(detail::OfEntity{ entity });
}
int64_t ScatterFunctions::Count(Entity entity) {
    static detail::EngineFunction engine_{ "Scatter", "Count" };
    return engine_.call<int64_t>(detail::OfEntity{ entity });
}
void ScatterFunctions::Add(Entity entity, Vector3 position, double yaw, double scale) {
    static detail::EngineFunction engine_{ "Scatter", "Add" };
    return engine_.call<void>(detail::OfEntity{ entity }, position, yaw, scale);
}
void ScatterFunctions::Clear(Entity entity) {
    static detail::EngineFunction engine_{ "Scatter", "Clear" };
    return engine_.call<void>(detail::OfEntity{ entity });
}
int64_t ScatterFunctions::Erase(Entity entity, Vector3 centre, double radius) {
    static detail::EngineFunction engine_{ "Scatter", "Erase" };
    return engine_.call<int64_t>(detail::OfEntity{ entity }, centre, radius);
}
bool ScatterFunctions::Save(Entity entity) {
    static detail::EngineFunction engine_{ "Scatter", "Save" };
    return engine_.call<bool>(detail::OfEntity{ entity });
}
int64_t ScatterFunctions::Fill(Entity entity, double x1, double z1, double x2, double z2, double density, double min_scale, double max_scale, double max_slope, double min_h, double max_h, double spacing, int64_t seed) {
    static detail::EngineFunction engine_{ "Scatter", "Fill" };
    return engine_.call<int64_t>(detail::OfEntity{ entity }, x1, z1, x2, z2, density, min_scale, max_scale, max_slope, min_h, max_h, spacing, seed);
}
int64_t ScatterFunctions::FillCircle2(Entity entity, Vector3 centre, double radius, double density, double min_scale, double max_scale, double max_slope, double min_h, double max_h, double spacing, int64_t seed) {
    static detail::EngineFunction engine_{ "Scatter", "FillCircle2" };
    return engine_.call<int64_t>(detail::OfEntity{ entity }, centre, radius, density, min_scale, max_scale, max_slope, min_h, max_h, spacing, seed);
}
std::tuple<bool, Vector2> Scene::WorldToScreen(Vector3 point, int64_t width, int64_t height) {
    static detail::EngineFunction engine_{ "Scene", "WorldToScreen" };
    return engine_.call<std::tuple<bool, Vector2>>(point, width, height);
}
void Scene::DestroyTree(Entity root) {
    static detail::EngineFunction engine_{ "Scene", "DestroyTree" };
    return engine_.call<void>(detail::OfEntity{ root });
}
Entity Scene::Parent(Entity entity) {
    static detail::EngineFunction engine_{ "Scene", "Parent" };
    return engine_.call<Entity>(detail::OfEntity{ entity });
}
Entity Scene::FirstChild(Entity entity) {
    static detail::EngineFunction engine_{ "Scene", "FirstChild" };
    return engine_.call<Entity>(detail::OfEntity{ entity });
}
Entity Scene::NextSibling(Entity entity) {
    static detail::EngineFunction engine_{ "Scene", "NextSibling" };
    return engine_.call<Entity>(detail::OfEntity{ entity });
}
bool Scene::IsAncestor(Entity ancestor, Entity entity) {
    static detail::EngineFunction engine_{ "Scene", "IsAncestor" };
    return engine_.call<bool>(detail::OfEntity{ ancestor }, detail::OfEntity{ entity });
}
Entity Scene::FirstRoot() {
    static detail::EngineFunction engine_{ "Scene", "FirstRoot" };
    return engine_.call<Entity>();
}
std::string Scene::Name(Entity entity) {
    static detail::EngineFunction engine_{ "Scene", "Name" };
    return engine_.call<std::string>(detail::OfEntity{ entity });
}
void Scene::SetName(Entity entity, std::string_view name) {
    static detail::EngineFunction engine_{ "Scene", "SetName" };
    return engine_.call<void>(detail::OfEntity{ entity }, name);
}
void Scene::UpdateTransforms() {
    static detail::EngineFunction engine_{ "Scene", "UpdateTransforms" };
    return engine_.call<void>();
}
void Scene::Animate(double dt) {
    static detail::EngineFunction engine_{ "Scene", "Animate" };
    return engine_.call<void>(dt);
}
Vector3 Scene::WorldPosition(Entity entity) {
    static detail::EngineFunction engine_{ "Scene", "WorldPosition" };
    return engine_.call<Vector3>(detail::OfEntity{ entity });
}
void Scene::SetWorldPosition(Entity entity, Vector3 p) {
    static detail::EngineFunction engine_{ "Scene", "SetWorldPosition" };
    return engine_.call<void>(detail::OfEntity{ entity }, p);
}
void Scene::SetHiding(bool on) {
    static detail::EngineFunction engine_{ "Scene", "SetHiding" };
    return engine_.call<void>(on);
}
bool Scene::Hiding() {
    static detail::EngineFunction engine_{ "Scene", "Hiding" };
    return engine_.call<bool>();
}
void Scene::SetDrawDistance(double metres) {
    static detail::EngineFunction engine_{ "Scene", "SetDrawDistance" };
    return engine_.call<void>(metres);
}
double Scene::DrawDistance() {
    static detail::EngineFunction engine_{ "Scene", "DrawDistance" };
    return engine_.call<double>();
}
bool AnimatorFunctions::Play(Entity entity, std::string_view clip, double fade) {
    static detail::EngineFunction engine_{ "Animator", "Play" };
    return engine_.call<bool>(detail::OfEntity{ entity }, clip, fade);
}
std::string AnimatorFunctions::Clip(Entity entity) {
    static detail::EngineFunction engine_{ "Animator", "Clip" };
    return engine_.call<std::string>(detail::OfEntity{ entity });
}
bool AnimatorFunctions::Fading(Entity entity) {
    static detail::EngineFunction engine_{ "Animator", "Fading" };
    return engine_.call<bool>(detail::OfEntity{ entity });
}
int64_t Spline::PointCount(Entity entity) {
    static detail::EngineFunction engine_{ "Spline", "PointCount" };
    return engine_.call<int64_t>(detail::OfEntity{ entity });
}
bool Spline::IsClosed(Entity entity) {
    static detail::EngineFunction engine_{ "Spline", "IsClosed" };
    return engine_.call<bool>(detail::OfEntity{ entity });
}
double Spline::Length(Entity entity) {
    static detail::EngineFunction engine_{ "Spline", "Length" };
    return engine_.call<double>(detail::OfEntity{ entity });
}
std::tuple<bool, Vector3, Vector3> Spline::PointAt(Entity entity, double distance) {
    static detail::EngineFunction engine_{ "Spline", "PointAt" };
    return engine_.call<std::tuple<bool, Vector3, Vector3>>(detail::OfEntity{ entity }, distance);
}
std::tuple<bool, double, Vector3> Spline::Closest(Entity entity, Vector3 point) {
    static detail::EngineFunction engine_{ "Spline", "Closest" };
    return engine_.call<std::tuple<bool, double, Vector3>>(detail::OfEntity{ entity }, point);
}
Vector3 Spline::Point(Entity entity, int64_t number) {
    static detail::EngineFunction engine_{ "Spline", "Point" };
    return engine_.call<Vector3>(detail::OfEntity{ entity }, number);
}
bool Spline::SetPoint(Entity entity, int64_t number, Vector3 position) {
    static detail::EngineFunction engine_{ "Spline", "SetPoint" };
    return engine_.call<bool>(detail::OfEntity{ entity }, number, position);
}
bool Spline::AddPoint(Entity entity, Vector3 position) {
    static detail::EngineFunction engine_{ "Spline", "AddPoint" };
    return engine_.call<bool>(detail::OfEntity{ entity }, position);
}
bool Spline::RemovePoint(Entity entity, int64_t number) {
    static detail::EngineFunction engine_{ "Spline", "RemovePoint" };
    return engine_.call<bool>(detail::OfEntity{ entity }, number);
}
void Camera2DFunctions::Shake(Entity camera, double strength, double seconds) {
    static detail::EngineFunction engine_{ "Camera2D", "Shake" };
    return engine_.call<void>(detail::OfEntity{ camera }, strength, seconds);
}
bool SpriteAnimatorFunctions::Play(Entity entity, std::string_view clip) {
    static detail::EngineFunction engine_{ "SpriteAnimator", "Play" };
    return engine_.call<bool>(detail::OfEntity{ entity }, clip);
}
bool SpriteAnimatorFunctions::Finished(Entity entity) {
    static detail::EngineFunction engine_{ "SpriteAnimator", "Finished" };
    return engine_.call<bool>(detail::OfEntity{ entity });
}
std::tuple<bool, Vector3> OverheadCamera::GroundAt(double x, double y, double view_w, double view_h) {
    static detail::EngineFunction engine_{ "OverheadCamera", "GroundAt" };
    return engine_.call<std::tuple<bool, Vector3>>(x, y, view_w, view_h);
}
std::tuple<bool, Vector3> OverheadCamera::CursorGround() {
    static detail::EngineFunction engine_{ "OverheadCamera", "CursorGround" };
    return engine_.call<std::tuple<bool, Vector3>>();
}
bool OverheadCamera::LookAt(double x, double z) {
    static detail::EngineFunction engine_{ "OverheadCamera", "LookAt" };
    return engine_.call<bool>(x, z);
}
bool Fog::Setup(int64_t width, int64_t height, double x, double z, double size_x, double size_z, int64_t teams) {
    static detail::EngineFunction engine_{ "Fog", "Setup" };
    return engine_.call<bool>(width, height, x, z, size_x, size_z, teams);
}
void Fog::Clear() {
    static detail::EngineFunction engine_{ "Fog", "Clear" };
    return engine_.call<void>();
}
bool Fog::Active() {
    static detail::EngineFunction engine_{ "Fog", "Active" };
    return engine_.call<bool>();
}
void Fog::RefreshHeights() {
    static detail::EngineFunction engine_{ "Fog", "RefreshHeights" };
    return engine_.call<void>();
}
void Fog::SetInterval(double seconds) {
    static detail::EngineFunction engine_{ "Fog", "SetInterval" };
    return engine_.call<void>(seconds);
}
void Fog::Update() {
    static detail::EngineFunction engine_{ "Fog", "Update" };
    return engine_.call<void>();
}
void Fog::Reveal(int64_t team, double x, double z, double radius, double eye_height) {
    static detail::EngineFunction engine_{ "Fog", "Reveal" };
    return engine_.call<void>(team, x, z, radius, eye_height);
}
int64_t Fog::StateAt(int64_t team, double x, double z) {
    static detail::EngineFunction engine_{ "Fog", "StateAt" };
    return engine_.call<int64_t>(team, x, z);
}
bool Fog::Visible(int64_t team, double x, double z) {
    static detail::EngineFunction engine_{ "Fog", "Visible" };
    return engine_.call<bool>(team, x, z);
}
bool Fog::Explored(int64_t team, double x, double z) {
    static detail::EngineFunction engine_{ "Fog", "Explored" };
    return engine_.call<bool>(team, x, z);
}
void Fog::ExploreAll(int64_t team, bool explored) {
    static detail::EngineFunction engine_{ "Fog", "ExploreAll" };
    return engine_.call<void>(team, explored);
}
void Fog::SetViewer(int64_t team) {
    static detail::EngineFunction engine_{ "Fog", "SetViewer" };
    return engine_.call<void>(team);
}
int64_t Fog::Viewer() {
    static detail::EngineFunction engine_{ "Fog", "Viewer" };
    return engine_.call<int64_t>();
}
bool Fog::Show(int64_t slot) {
    static detail::EngineFunction engine_{ "Fog", "Show" };
    return engine_.call<bool>(slot);
}
std::string Fog::Dump(int64_t team) {
    static detail::EngineFunction engine_{ "Fog", "Dump" };
    return engine_.call<std::string>(team);
}
bool Fog::Restore(int64_t team, std::string_view text) {
    static detail::EngineFunction engine_{ "Fog", "Restore" };
    return engine_.call<bool>(team, text);
}
bool Minimap::Bake(int64_t size, double x, double z, double size_x, double size_z) {
    static detail::EngineFunction engine_{ "Minimap", "Bake" };
    return engine_.call<bool>(size, x, z, size_x, size_z);
}
void Minimap::Clear() {
    static detail::EngineFunction engine_{ "Minimap", "Clear" };
    return engine_.call<void>();
}
void Minimap::orders(Entity element, const Value &options) {
    static detail::EngineFunction engine_{ "Minimap", "orders" };
    return engine_.call<void>(detail::OfEntity{ element }, options);
}
std::tuple<double, double> Strategy::ViewSize() {
    static detail::EngineFunction engine_{ "Strategy", "ViewSize" };
    return engine_.call<std::tuple<double, double>>();
}
void Strategy::add_markers(std::string_view name, const Function &fn) {
    static detail::EngineFunction engine_{ "Strategy", "add_markers" };
    return engine_.call<void>(name, fn);
}
void Strategy::remove_markers(std::string_view name) {
    static detail::EngineFunction engine_{ "Strategy", "remove_markers" };
    return engine_.call<void>(name);
}
void GameSpeed::Set(double speed) {
    static detail::EngineFunction engine_{ "GameSpeed", "Set" };
    return engine_.call<void>(speed);
}
double GameSpeed::Get() {
    static detail::EngineFunction engine_{ "GameSpeed", "Get" };
    return engine_.call<double>();
}
void GameSpeed::Pause(bool paused) {
    static detail::EngineFunction engine_{ "GameSpeed", "Pause" };
    return engine_.call<void>(paused);
}
bool GameSpeed::Paused() {
    static detail::EngineFunction engine_{ "GameSpeed", "Paused" };
    return engine_.call<bool>();
}
double GameSpeed::Scale() {
    static detail::EngineFunction engine_{ "GameSpeed", "Scale" };
    return engine_.call<double>();
}
double GameSpeed::RealTime() {
    static detail::EngineFunction engine_{ "GameSpeed", "RealTime" };
    return engine_.call<double>();
}
void GameSpeed::Step() {
    static detail::EngineFunction engine_{ "GameSpeed", "Step" };
    return engine_.call<void>();
}
int64_t TerrainFunctions::Cells() {
    static detail::EngineFunction engine_{ "Terrain", "Cells" };
    return engine_.call<int64_t>();
}
double TerrainFunctions::Spacing() {
    static detail::EngineFunction engine_{ "Terrain", "Spacing" };
    return engine_.call<double>();
}
double TerrainFunctions::Size() {
    static detail::EngineFunction engine_{ "Terrain", "Size" };
    return engine_.call<double>();
}
Vector3 TerrainFunctions::Center() {
    static detail::EngineFunction engine_{ "Terrain", "Center" };
    return engine_.call<Vector3>();
}
double TerrainFunctions::HeightAt(double x, double z) {
    static detail::EngineFunction engine_{ "Terrain", "HeightAt" };
    return engine_.call<double>(x, z);
}
Vector3 TerrainFunctions::NormalAt(double x, double z) {
    static detail::EngineFunction engine_{ "Terrain", "NormalAt" };
    return engine_.call<Vector3>(x, z);
}
bool TerrainFunctions::Contains(double x, double z) {
    static detail::EngineFunction engine_{ "Terrain", "Contains" };
    return engine_.call<bool>(x, z);
}
std::tuple<bool, Vector3> TerrainFunctions::Raycast(const Ray &ray, double max_dist) {
    static detail::EngineFunction engine_{ "Terrain", "Raycast" };
    return engine_.call<std::tuple<bool, Vector3>>(ray, max_dist);
}
double TerrainFunctions::GetSample(int64_t ix, int64_t iz) {
    static detail::EngineFunction engine_{ "Terrain", "GetSample" };
    return engine_.call<double>(ix, iz);
}
void TerrainFunctions::SetSample(int64_t ix, int64_t iz, double h) {
    static detail::EngineFunction engine_{ "Terrain", "SetSample" };
    return engine_.call<void>(ix, iz, h);
}
int64_t TerrainFunctions::GetWeight(int64_t ix, int64_t iz, int64_t layer) {
    static detail::EngineFunction engine_{ "Terrain", "GetWeight" };
    return engine_.call<int64_t>(ix, iz, layer);
}
Color TerrainFunctions::GetSplat(int64_t ix, int64_t iz) {
    static detail::EngineFunction engine_{ "Terrain", "GetSplat" };
    return engine_.call<Color>(ix, iz);
}
std::string TerrainFunctions::SurfaceAt(double x, double z) {
    static detail::EngineFunction engine_{ "Terrain", "SurfaceAt" };
    return engine_.call<std::string>(x, z);
}
int64_t TerrainFunctions::LayerAt(double x, double z) {
    static detail::EngineFunction engine_{ "Terrain", "LayerAt" };
    return engine_.call<int64_t>(x, z);
}
std::string TerrainFunctions::LayerSurface(int64_t layer) {
    static detail::EngineFunction engine_{ "Terrain", "LayerSurface" };
    return engine_.call<std::string>(layer);
}
bool TerrainFunctions::IsHole(double x, double z) {
    static detail::EngineFunction engine_{ "Terrain", "IsHole" };
    return engine_.call<bool>(x, z);
}
void TerrainFunctions::SetHole(int64_t ix, int64_t iz, bool hole) {
    static detail::EngineFunction engine_{ "Terrain", "SetHole" };
    return engine_.call<void>(ix, iz, hole);
}
int64_t TerrainFunctions::HoleCount() {
    static detail::EngineFunction engine_{ "Terrain", "HoleCount" };
    return engine_.call<int64_t>();
}
void TerrainFunctions::Raise(double x, double z, double radius, double metres) {
    static detail::EngineFunction engine_{ "Terrain", "Raise" };
    return engine_.call<void>(x, z, radius, metres);
}
void TerrainFunctions::Flatten(double x, double z, double radius, double height) {
    static detail::EngineFunction engine_{ "Terrain", "Flatten" };
    return engine_.call<void>(x, z, radius, height);
}
void TerrainFunctions::Paint(double x, double z, double radius, int64_t layer, double amount) {
    static detail::EngineFunction engine_{ "Terrain", "Paint" };
    return engine_.call<void>(x, z, radius, layer, amount);
}
void TerrainFunctions::CutHole(double x, double z, double radius, bool open) {
    static detail::EngineFunction engine_{ "Terrain", "CutHole" };
    return engine_.call<void>(x, z, radius, open);
}
Color TerrainFunctions::LayerTint(int64_t layer) {
    static detail::EngineFunction engine_{ "Terrain", "LayerTint" };
    return engine_.call<Color>(layer);
}
void TerrainFunctions::SetLayerTint(int64_t layer, Color tint) {
    static detail::EngineFunction engine_{ "Terrain", "SetLayerTint" };
    return engine_.call<void>(layer, tint);
}
bool TerrainFunctions::SetOverlay(int64_t slot, int64_t width, int64_t height, double x, double z, double size_x, double size_z) {
    static detail::EngineFunction engine_{ "Terrain", "SetOverlay" };
    return engine_.call<bool>(slot, width, height, x, z, size_x, size_z);
}
double TerrainFunctions::OverlayAt(int64_t slot, double x, double z) {
    static detail::EngineFunction engine_{ "Terrain", "OverlayAt" };
    return engine_.call<double>(slot, x, z);
}
void TerrainFunctions::SetOverlayColors(int64_t slot, Color low, Color mid, Color high, double lo, double hi) {
    static detail::EngineFunction engine_{ "Terrain", "SetOverlayColors" };
    return engine_.call<void>(slot, low, mid, high, lo, hi);
}
void TerrainFunctions::FillOverlay(int64_t slot, double value) {
    static detail::EngineFunction engine_{ "Terrain", "FillOverlay" };
    return engine_.call<void>(slot, value);
}
void TerrainFunctions::PaintOverlay(int64_t slot, double x, double z, double radius, double value) {
    static detail::EngineFunction engine_{ "Terrain", "PaintOverlay" };
    return engine_.call<void>(slot, x, z, radius, value);
}
void TerrainFunctions::SetDecal(int64_t index, Vector2 center, Vector2 size, double angle, int64_t shape, Color color, double thickness) {
    static detail::EngineFunction engine_{ "Terrain", "SetDecal" };
    return engine_.call<void>(index, center, size, angle, shape, color, thickness);
}
void TerrainFunctions::ClearDecals() {
    static detail::EngineFunction engine_{ "Terrain", "ClearDecals" };
    return engine_.call<void>();
}
bool TerrainFunctions::IsLoadedAt(double x, double z) {
    static detail::EngineFunction engine_{ "Terrain", "IsLoadedAt" };
    return engine_.call<bool>(x, z);
}
int64_t TerrainFunctions::Regions() {
    static detail::EngineFunction engine_{ "Terrain", "Regions" };
    return engine_.call<int64_t>();
}
int64_t TerrainFunctions::RegionCells() {
    static detail::EngineFunction engine_{ "Terrain", "RegionCells" };
    return engine_.call<int64_t>();
}
int64_t TileMapFunctions::Get(Entity entity, int64_t x, int64_t y) {
    static detail::EngineFunction engine_{ "TileMap", "Get" };
    return engine_.call<int64_t>(detail::OfEntity{ entity }, x, y);
}
bool TileMapFunctions::Set(Entity entity, int64_t x, int64_t y, int64_t tile) {
    static detail::EngineFunction engine_{ "TileMap", "Set" };
    return engine_.call<bool>(detail::OfEntity{ entity }, x, y, tile);
}
void TileMapFunctions::Fill(Entity entity, int64_t x, int64_t y, int64_t width, int64_t height, int64_t tile) {
    static detail::EngineFunction engine_{ "TileMap", "Fill" };
    return engine_.call<void>(detail::OfEntity{ entity }, x, y, width, height, tile);
}
Vector2 TileMapFunctions::Cell(Entity entity, Vector3 point) {
    static detail::EngineFunction engine_{ "TileMap", "Cell" };
    return engine_.call<Vector2>(detail::OfEntity{ entity }, point);
}
bool TileMapFunctions::Solid(Entity entity, int64_t x, int64_t y) {
    static detail::EngineFunction engine_{ "TileMap", "Solid" };
    return engine_.call<bool>(detail::OfEntity{ entity }, x, y);
}
bool TimelineFunctions::Play(Entity entity, bool restart) {
    static detail::EngineFunction engine_{ "Timeline", "Play" };
    return engine_.call<bool>(detail::OfEntity{ entity }, restart);
}
bool TimelineFunctions::Pause(Entity entity) {
    static detail::EngineFunction engine_{ "Timeline", "Pause" };
    return engine_.call<bool>(detail::OfEntity{ entity });
}
bool TimelineFunctions::Stop(Entity entity) {
    static detail::EngineFunction engine_{ "Timeline", "Stop" };
    return engine_.call<bool>(detail::OfEntity{ entity });
}
bool TimelineFunctions::Seek(Entity entity, double seconds) {
    static detail::EngineFunction engine_{ "Timeline", "Seek" };
    return engine_.call<bool>(detail::OfEntity{ entity }, seconds);
}
bool TimelineFunctions::IsPlaying(Entity entity) {
    static detail::EngineFunction engine_{ "Timeline", "IsPlaying" };
    return engine_.call<bool>(detail::OfEntity{ entity });
}
bool TimelineFunctions::Finished(Entity entity) {
    static detail::EngineFunction engine_{ "Timeline", "Finished" };
    return engine_.call<bool>(detail::OfEntity{ entity });
}
double TimelineFunctions::Time(Entity entity) {
    static detail::EngineFunction engine_{ "Timeline", "Time" };
    return engine_.call<double>(detail::OfEntity{ entity });
}
double VoxelWorld::GetDensity(Entity entity, double x, double y, double z) {
    static detail::EngineFunction engine_{ "VoxelWorld", "GetDensity" };
    return engine_.call<double>(detail::OfEntity{ entity }, x, y, z);
}
int64_t VoxelWorld::GetMaterial(Entity entity, double x, double y, double z) {
    static detail::EngineFunction engine_{ "VoxelWorld", "GetMaterial" };
    return engine_.call<int64_t>(detail::OfEntity{ entity }, x, y, z);
}
bool VoxelWorld::IsSolid(Entity entity, double x, double y, double z) {
    static detail::EngineFunction engine_{ "VoxelWorld", "IsSolid" };
    return engine_.call<bool>(detail::OfEntity{ entity }, x, y, z);
}
bool VoxelWorld::SetVoxel(Entity entity, int64_t x, int64_t y, int64_t z, double density, int64_t material) {
    static detail::EngineFunction engine_{ "VoxelWorld", "SetVoxel" };
    return engine_.call<bool>(detail::OfEntity{ entity }, x, y, z, density, material);
}
int64_t VoxelWorld::Dig(Entity entity, double x, double y, double z, double radius) {
    static detail::EngineFunction engine_{ "VoxelWorld", "Dig" };
    return engine_.call<int64_t>(detail::OfEntity{ entity }, x, y, z, radius);
}
int64_t VoxelWorld::Build(Entity entity, double x, double y, double z, double radius, int64_t material) {
    static detail::EngineFunction engine_{ "VoxelWorld", "Build" };
    return engine_.call<int64_t>(detail::OfEntity{ entity }, x, y, z, radius, material);
}
std::tuple<bool, Vector3> VoxelWorld::Raycast(Entity entity, Vector3 origin, Vector3 direction, double max_distance) {
    static detail::EngineFunction engine_{ "VoxelWorld", "Raycast" };
    return engine_.call<std::tuple<bool, Vector3>>(detail::OfEntity{ entity }, origin, direction, max_distance);
}
bool VoxelWorld::SaveEdits(Entity entity) {
    static detail::EngineFunction engine_{ "VoxelWorld", "SaveEdits" };
    return engine_.call<bool>(detail::OfEntity{ entity });
}
double WaterFunctions::LevelAt(double x, double z) {
    static detail::EngineFunction engine_{ "Water", "LevelAt" };
    return engine_.call<double>(x, z);
}
bool WaterFunctions::Contains(Vector3 p) {
    static detail::EngineFunction engine_{ "Water", "Contains" };
    return engine_.call<bool>(p);
}
double WaterFunctions::WaveAt(double x, double z) {
    static detail::EngineFunction engine_{ "Water", "WaveAt" };
    return engine_.call<double>(x, z);
}
double WaterFunctions::Depth(Vector3 p) {
    static detail::EngineFunction engine_{ "Water", "Depth" };
    return engine_.call<double>(p);
}
Vector3 Wind::At(Vector3 position) {
    static detail::EngineFunction engine_{ "Wind", "At" };
    return engine_.call<Vector3>(position);
}
void WorldCells::LoadNow() {
    static detail::EngineFunction engine_{ "WorldCells", "LoadNow" };
    return engine_.call<void>();
}
bool WorldCells::IsLoaded(double a, double b) {
    static detail::EngineFunction engine_{ "WorldCells", "IsLoaded" };
    return engine_.call<bool>(a, b);
}
int64_t WorldCells::Loaded() {
    static detail::EngineFunction engine_{ "WorldCells", "Loaded" };
    return engine_.call<int64_t>();
}
int64_t WorldCells::Pending() {
    static detail::EngineFunction engine_{ "WorldCells", "Pending" };
    return engine_.call<int64_t>();
}
Entity WorldCells::RootAt(double a, double b) {
    static detail::EngineFunction engine_{ "WorldCells", "RootAt" };
    return engine_.call<Entity>(a, b);
}
std::string WorldCells::State() {
    static detail::EngineFunction engine_{ "WorldCells", "State" };
    return engine_.call<std::string>();
}
bool WorldCells::Restore(std::string_view state) {
    static detail::EngineFunction engine_{ "WorldCells", "Restore" };
    return engine_.call<bool>(state);
}
void WorldCells::Forget() {
    static detail::EngineFunction engine_{ "WorldCells", "Forget" };
    return engine_.call<void>();
}
int64_t WorldCells::Split(std::string_view scene, std::string_view folder, double cell_size, int64_t axis) {
    static detail::EngineFunction engine_{ "WorldCells", "Split" };
    return engine_.call<int64_t>(scene, folder, cell_size, axis);
}
std::tuple<std::optional<std::vector<Value>>, std::optional<double>> Path::find(int64_t from_x, int64_t from_y, int64_t to_x, int64_t to_y, const PathOptions &options) {
    static detail::EngineFunction engine_{ "Path", "find" };
    return engine_.call<std::tuple<std::optional<std::vector<Value>>, std::optional<double>>>(from_x, from_y, to_x, to_y, detail::OrNil{ options });
}
std::vector<Value> Path::reachable(int64_t x, int64_t y, double budget, const PathOptions &options) {
    static detail::EngineFunction engine_{ "Path", "reachable" };
    return engine_.call<std::vector<Value>>(x, y, budget, detail::OrNil{ options });
}
std::optional<double> Path::distance(int64_t from_x, int64_t from_y, int64_t to_x, int64_t to_y, const PathOptions &options) {
    static detail::EngineFunction engine_{ "Path", "distance" };
    return engine_.call<std::optional<double>>(from_x, from_y, to_x, to_y, detail::OrNil{ options });
}
void AI::define(std::string_view name, const Value &behaviour) {
    static detail::EngineFunction engine_{ "AI", "define" };
    return engine_.call<void>(name, behaviour);
}
Brain AI::attach(Entity entity, const Value &behaviour, const Value &settings) {
    static detail::EngineFunction engine_{ "AI", "attach" };
    return engine_.call<Brain>(detail::OfEntity{ entity }, behaviour, settings);
}
void AI::detach(Entity entity) {
    static detail::EngineFunction engine_{ "AI", "detach" };
    return engine_.call<void>(detail::OfEntity{ entity });
}
Brain AI::brain(Entity entity) {
    static detail::EngineFunction engine_{ "AI", "brain" };
    return engine_.call<Brain>(detail::OfEntity{ entity });
}
Value AI::occupied(int64_t x, int64_t y) {
    static detail::EngineFunction engine_{ "AI", "occupied" };
    return engine_.call<Value>(x, y);
}
void AI::take_turns() {
    static detail::EngineFunction engine_{ "AI", "take_turns" };
    return engine_.call<void>();
}
Entity Brain::entity() const { return detail::get_field<Entity>(*this, "entity"); }
void Brain::set_entity(const Entity &value) const { detail::set_field(*this, "entity", detail::OfEntity{ value }); }
std::string Brain::state() const { return detail::get_field<std::string>(*this, "state"); }
Value Brain::cfg() const { return detail::get_field<Value>(*this, "cfg"); }
void Brain::set_cfg(const Value &value) const { detail::set_field(*this, "cfg", value); }
Value Brain::mem() const { return detail::get_field<Value>(*this, "mem"); }
void Brain::set_mem(const Value &value) const { detail::set_field(*this, "mem", value); }
std::tuple<int64_t, int64_t, int64_t> Brain::cell() const {
    static detail::EngineFunction engine_{ "Brain", "cell" };
    return engine_.call_on<std::tuple<int64_t, int64_t, int64_t>>(*this);
}
void Brain::set_state(std::string_view name) const {
    static detail::EngineFunction engine_{ "Brain", "set_state" };
    return engine_.call_on<void>(*this, name);
}
bool Brain::sees(Entity other, std::optional<double> range) const {
    static detail::EngineFunction engine_{ "Brain", "sees" };
    return engine_.call_on<bool>(*this, detail::OfEntity{ other }, range);
}
double Brain::distance_to(Entity other) const {
    static detail::EngineFunction engine_{ "Brain", "distance_to" };
    return engine_.call_on<double>(*this, detail::OfEntity{ other });
}
std::tuple<std::optional<std::vector<Value>>, std::optional<double>> Brain::path_to(int64_t x, int64_t y, const PathOptions &options) const {
    static detail::EngineFunction engine_{ "Brain", "path_to" };
    return engine_.call_on<std::tuple<std::optional<std::vector<Value>>, std::optional<double>>>(*this, x, y, detail::OrNil{ options });
}
bool Brain::move(const Value &path) const {
    static detail::EngineFunction engine_{ "Brain", "move" };
    return engine_.call_on<bool>(*this, path);
}
bool Brain::walking() const {
    static detail::EngineFunction engine_{ "Brain", "walking" };
    return engine_.call_on<bool>(*this);
}
bool Brain::wander(std::optional<int64_t> radius) const {
    static detail::EngineFunction engine_{ "Brain", "wander" };
    return engine_.call_on<bool>(*this, radius);
}
void Content::kind(std::string_view kind, const ContentKind &spec) {
    static detail::EngineFunction engine_{ "Content", "kind" };
    return engine_.call<void>(kind, spec);
}
bool Content::define(std::string_view kind, std::string_view id, const Value &definition) {
    static detail::EngineFunction engine_{ "Content", "define" };
    return engine_.call<bool>(kind, id, definition);
}
std::optional<int64_t> Content::load(std::string_view path) {
    static detail::EngineFunction engine_{ "Content", "load" };
    return engine_.call<std::optional<int64_t>>(path);
}
void Content::reload() {
    static detail::EngineFunction engine_{ "Content", "reload" };
    return engine_.call<void>();
}
bool Content::has(std::string_view kind, std::string_view id) {
    static detail::EngineFunction engine_{ "Content", "has" };
    return engine_.call<bool>(kind, id);
}
Value Content::get(std::string_view kind, std::string_view id) {
    static detail::EngineFunction engine_{ "Content", "get" };
    return engine_.call<Value>(kind, id);
}
Value Content::copy(std::string_view kind, std::string_view id) {
    static detail::EngineFunction engine_{ "Content", "copy" };
    return engine_.call<Value>(kind, id);
}
std::vector<std::string> Content::ids(std::string_view kind) {
    static detail::EngineFunction engine_{ "Content", "ids" };
    return engine_.call<std::vector<std::string>>(kind);
}
std::vector<std::string> Content::kinds() {
    static detail::EngineFunction engine_{ "Content", "kinds" };
    return engine_.call<std::vector<std::string>>();
}
Entity Content::spawn(std::string_view kind, std::string_view id, std::optional<Vector3> position, Entity parent) {
    static detail::EngineFunction engine_{ "Content", "spawn" };
    return engine_.call<Entity>(kind, id, position, detail::OfEntity{ parent });
}
std::tuple<std::optional<std::string>, std::optional<std::string>, Value> Content::of(Entity entity) {
    static detail::EngineFunction engine_{ "Content", "of" };
    return engine_.call<std::tuple<std::optional<std::string>, std::optional<std::string>, Value>>(detail::OfEntity{ entity });
}
std::vector<Entity> Content::entities(std::optional<std::string_view> kind, std::optional<std::string_view> id) {
    static detail::EngineFunction engine_{ "Content", "entities" };
    return engine_.call<std::vector<Entity>>(kind, id);
}
Entity Content::find(std::optional<std::string_view> kind, std::optional<std::string_view> id) {
    static detail::EngineFunction engine_{ "Content", "find" };
    return engine_.call<Entity>(kind, id);
}
Object Content::data(Entity entity) {
    static detail::EngineFunction engine_{ "Content", "data", true };
    return engine_.call<Object>(detail::OfEntity{ entity });
}
void Content::apply_pending() {
    static detail::EngineFunction engine_{ "Content", "apply_pending" };
    return engine_.call<void>();
}
void Content::forget(std::optional<std::string_view> level) {
    static detail::EngineFunction engine_{ "Content", "forget" };
    return engine_.call<void>(level);
}
int64_t Random::seed(std::optional<int64_t> seed) {
    static detail::EngineFunction engine_{ "Random", "seed" };
    return engine_.call<int64_t>(seed);
}
int64_t Random::int_(int64_t low, std::optional<int64_t> high) {
    static detail::EngineFunction engine_{ "Random", "int" };
    return engine_.call<int64_t>(low, high);
}
double Random::float_(std::optional<double> low, std::optional<double> high) {
    static detail::EngineFunction engine_{ "Random", "float" };
    return engine_.call<double>(low, high);
}
bool Random::chance(double probability) {
    static detail::EngineFunction engine_{ "Random", "chance" };
    return engine_.call<bool>(probability);
}
int64_t Random::roll(int64_t count, int64_t sides, std::optional<int64_t> bonus) {
    static detail::EngineFunction engine_{ "Random", "roll" };
    return engine_.call<int64_t>(count, sides, bonus);
}
Value Random::pick(const std::vector<Value> &list) {
    static detail::EngineFunction engine_{ "Random", "pick" };
    return engine_.call<Value>(list);
}
std::vector<Value> Random::shuffle(const std::vector<Value> &list) {
    static detail::EngineFunction engine_{ "Random", "shuffle" };
    return engine_.call<std::vector<Value>>(list);
}
std::vector<int64_t> Random::state() {
    static detail::EngineFunction engine_{ "Random", "state" };
    return engine_.call<std::vector<int64_t>>();
}
void Random::set_state(const std::vector<int64_t> &state) {
    static detail::EngineFunction engine_{ "Random", "set_state" };
    return engine_.call<void>(state);
}
RandomStream Random::new_(std::optional<int64_t> seed) {
    static detail::EngineFunction engine_{ "Random", "new" };
    return engine_.call<RandomStream>(seed);
}
int64_t RandomStream::seed(std::optional<int64_t> seed) const {
    static detail::EngineFunction engine_{ "RandomStream", "seed" };
    return engine_.call_on<int64_t>(*this, seed);
}
int64_t RandomStream::int_(int64_t low, std::optional<int64_t> high) const {
    static detail::EngineFunction engine_{ "RandomStream", "int" };
    return engine_.call_on<int64_t>(*this, low, high);
}
double RandomStream::float_(std::optional<double> low, std::optional<double> high) const {
    static detail::EngineFunction engine_{ "RandomStream", "float" };
    return engine_.call_on<double>(*this, low, high);
}
bool RandomStream::chance(double probability) const {
    static detail::EngineFunction engine_{ "RandomStream", "chance" };
    return engine_.call_on<bool>(*this, probability);
}
int64_t RandomStream::roll(int64_t count, int64_t sides, std::optional<int64_t> bonus) const {
    static detail::EngineFunction engine_{ "RandomStream", "roll" };
    return engine_.call_on<int64_t>(*this, count, sides, bonus);
}
Value RandomStream::pick(const std::vector<Value> &list) const {
    static detail::EngineFunction engine_{ "RandomStream", "pick" };
    return engine_.call_on<Value>(*this, list);
}
std::vector<Value> RandomStream::shuffle(const std::vector<Value> &list) const {
    static detail::EngineFunction engine_{ "RandomStream", "shuffle" };
    return engine_.call_on<std::vector<Value>>(*this, list);
}
std::vector<int64_t> RandomStream::state() const {
    static detail::EngineFunction engine_{ "RandomStream", "state" };
    return engine_.call_on<std::vector<int64_t>>(*this);
}
void RandomStream::set_state(const std::vector<int64_t> &state) const {
    static detail::EngineFunction engine_{ "RandomStream", "set_state" };
    return engine_.call_on<void>(*this, state);
}
int64_t Events::on(std::string_view name, const Function &handler, Entity owner) {
    static detail::EngineFunction engine_{ "Events", "on" };
    return engine_.call<int64_t>(name, handler, detail::OfEntity{ owner });
}
int64_t Events::once(std::string_view name, const Function &handler, Entity owner) {
    static detail::EngineFunction engine_{ "Events", "once" };
    return engine_.call<int64_t>(name, handler, detail::OfEntity{ owner });
}
bool Events::off(int64_t handle) {
    static detail::EngineFunction engine_{ "Events", "off" };
    return engine_.call<bool>(handle);
}
int64_t Events::emit_list(std::string_view name, const std::vector<Value> &values) {
    static detail::EngineFunction engine_{ "Events", "emit" };
    return engine_.call<int64_t>(name, detail::Spread{ values });
}
void Events::post_list(std::string_view name, const std::vector<Value> &values) {
    static detail::EngineFunction engine_{ "Events", "post" };
    return engine_.call<void>(name, detail::Spread{ values });
}
int64_t Events::count(std::optional<std::string_view> name) {
    static detail::EngineFunction engine_{ "Events", "count" };
    return engine_.call<int64_t>(name);
}
void Events::clear(std::optional<std::string_view> name) {
    static detail::EngineFunction engine_{ "Events", "clear" };
    return engine_.call<void>(name);
}
double StatsFunctions::define(Entity entity, std::string_view name, const Value &base) {
    static detail::EngineFunction engine_{ "Stats", "define" };
    return engine_.call<double>(detail::OfEntity{ entity }, name, base);
}
std::optional<double> StatsFunctions::get(Entity entity, std::string_view name, std::optional<double> default_) {
    static detail::EngineFunction engine_{ "Stats", "get" };
    return engine_.call<std::optional<double>>(detail::OfEntity{ entity }, name, default_);
}
double StatsFunctions::base(Entity entity, std::string_view name) {
    static detail::EngineFunction engine_{ "Stats", "base" };
    return engine_.call<double>(detail::OfEntity{ entity }, name);
}
bool StatsFunctions::has(Entity entity, std::string_view name) {
    static detail::EngineFunction engine_{ "Stats", "has" };
    return engine_.call<bool>(detail::OfEntity{ entity }, name);
}
std::vector<std::string> StatsFunctions::list(Entity entity) {
    static detail::EngineFunction engine_{ "Stats", "list" };
    return engine_.call<std::vector<std::string>>(detail::OfEntity{ entity });
}
double StatsFunctions::set_base(Entity entity, std::string_view name, double value) {
    static detail::EngineFunction engine_{ "Stats", "set_base" };
    return engine_.call<double>(detail::OfEntity{ entity }, name, value);
}
double StatsFunctions::change(Entity entity, std::string_view name, double delta) {
    static detail::EngineFunction engine_{ "Stats", "change" };
    return engine_.call<double>(detail::OfEntity{ entity }, name, delta);
}
int64_t StatsFunctions::add_modifier(Entity entity, std::string_view name, std::string_view kind, double value, const ModifierOptions &options) {
    static detail::EngineFunction engine_{ "Stats", "add_modifier" };
    return engine_.call<int64_t>(detail::OfEntity{ entity }, name, kind, value, detail::OrNil{ options });
}
bool StatsFunctions::remove_modifier(Entity entity, int64_t id) {
    static detail::EngineFunction engine_{ "Stats", "remove_modifier" };
    return engine_.call<bool>(detail::OfEntity{ entity }, id);
}
int64_t StatsFunctions::remove_source(Entity entity, std::string_view source) {
    static detail::EngineFunction engine_{ "Stats", "remove_source" };
    return engine_.call<int64_t>(detail::OfEntity{ entity }, source);
}
std::vector<StatModifier> StatsFunctions::modifiers(Entity entity, std::optional<std::string_view> name) {
    static detail::EngineFunction engine_{ "Stats", "modifiers" };
    return engine_.call<std::vector<StatModifier>>(detail::OfEntity{ entity }, name);
}
Value StatsFunctions::dump(Entity entity) {
    static detail::EngineFunction engine_{ "Stats", "dump" };
    return engine_.call<Value>(detail::OfEntity{ entity });
}
void StatsFunctions::restore(Entity entity, const Value &data) {
    static detail::EngineFunction engine_{ "Stats", "restore" };
    return engine_.call<void>(detail::OfEntity{ entity }, data);
}
int64_t Clock::now() {
    static detail::EngineFunction engine_{ "Clock", "now" };
    return engine_.call<int64_t>();
}
double Clock::time() {
    static detail::EngineFunction engine_{ "Clock", "time" };
    return engine_.call<double>();
}
int64_t Clock::ticks(double seconds) {
    static detail::EngineFunction engine_{ "Clock", "ticks" };
    return engine_.call<int64_t>(seconds);
}
std::string Clock::mode() {
    static detail::EngineFunction engine_{ "Clock", "mode" };
    return engine_.call<std::string>();
}
void Clock::set_mode(std::string_view mode) {
    static detail::EngineFunction engine_{ "Clock", "set_mode" };
    return engine_.call<void>(mode);
}
int64_t Clock::advance(int64_t ticks) {
    static detail::EngineFunction engine_{ "Clock", "advance" };
    return engine_.call<int64_t>(ticks);
}
double Clock::rate() {
    static detail::EngineFunction engine_{ "Clock", "rate" };
    return engine_.call<double>();
}
void Clock::set_rate(double rate) {
    static detail::EngineFunction engine_{ "Clock", "set_rate" };
    return engine_.call<void>(rate);
}
double Clock::scale() {
    static detail::EngineFunction engine_{ "Clock", "scale" };
    return engine_.call<double>();
}
void Clock::set_scale(double scale) {
    static detail::EngineFunction engine_{ "Clock", "set_scale" };
    return engine_.call<void>(scale);
}
void Clock::pause(std::optional<bool> on) {
    static detail::EngineFunction engine_{ "Clock", "pause" };
    return engine_.call<void>(on);
}
bool Clock::paused() {
    static detail::EngineFunction engine_{ "Clock", "paused" };
    return engine_.call<bool>();
}
int64_t Clock::pending() {
    static detail::EngineFunction engine_{ "Clock", "pending" };
    return engine_.call<int64_t>();
}
int64_t Clock::schedule(int64_t delay, const Value &job, const Value &data) {
    static detail::EngineFunction engine_{ "Clock", "schedule" };
    return engine_.call<int64_t>(delay, job, data);
}
int64_t Clock::every(int64_t period, const Value &job, const Value &data) {
    static detail::EngineFunction engine_{ "Clock", "every" };
    return engine_.call<int64_t>(period, job, data);
}
bool Clock::cancel(int64_t id) {
    static detail::EngineFunction engine_{ "Clock", "cancel" };
    return engine_.call<bool>(id);
}
Value Clock::state() {
    static detail::EngineFunction engine_{ "Clock", "state" };
    return engine_.call<Value>();
}
void Clock::restore(const Value &state) {
    static detail::EngineFunction engine_{ "Clock", "restore" };
    return engine_.call<void>(state);
}
void Grid::setup(const GridOptions &options) {
    static detail::EngineFunction engine_{ "Grid", "setup" };
    return engine_.call<void>(options);
}
GridOptions Grid::config() {
    static detail::EngineFunction engine_{ "Grid", "config" };
    return engine_.call<GridOptions>();
}
Vector3 Grid::to_world(int64_t x, int64_t y, std::optional<int64_t> floor) {
    static detail::EngineFunction engine_{ "Grid", "to_world" };
    return engine_.call<Vector3>(x, y, floor);
}
std::tuple<int64_t, int64_t, int64_t> Grid::to_cell(Vector3 position) {
    static detail::EngineFunction engine_{ "Grid", "to_cell" };
    return engine_.call<std::tuple<int64_t, int64_t, int64_t>>(position);
}
Entity Grid::set(int64_t x, int64_t y, std::string_view tile, const TileOptions &options) {
    static detail::EngineFunction engine_{ "Grid", "set" };
    return engine_.call<Entity>(x, y, tile, detail::OrNil{ options });
}
std::optional<std::string> Grid::get(int64_t x, int64_t y, std::optional<int64_t> floor) {
    static detail::EngineFunction engine_{ "Grid", "get" };
    return engine_.call<std::optional<std::string>>(x, y, floor);
}
Entity Grid::entity(int64_t x, int64_t y, std::optional<int64_t> floor) {
    static detail::EngineFunction engine_{ "Grid", "entity" };
    return engine_.call<Entity>(x, y, floor);
}
Value Grid::definition(int64_t x, int64_t y, std::optional<int64_t> floor) {
    static detail::EngineFunction engine_{ "Grid", "definition" };
    return engine_.call<Value>(x, y, floor);
}
bool Grid::clear(int64_t x, int64_t y, std::optional<int64_t> floor) {
    static detail::EngineFunction engine_{ "Grid", "clear" };
    return engine_.call<bool>(x, y, floor);
}
void Grid::clear_all() {
    static detail::EngineFunction engine_{ "Grid", "clear_all" };
    return engine_.call<void>();
}
std::vector<GridCell> Grid::cells() {
    static detail::EngineFunction engine_{ "Grid", "cells" };
    return engine_.call<std::vector<GridCell>>();
}
std::tuple<std::optional<int64_t>, std::optional<int64_t>, std::optional<int64_t>, std::optional<int64_t>> Grid::bounds() {
    static detail::EngineFunction engine_{ "Grid", "bounds" };
    return engine_.call<std::tuple<std::optional<int64_t>, std::optional<int64_t>, std::optional<int64_t>, std::optional<int64_t>>>();
}
void Grid::fill(int64_t x1, int64_t y1, int64_t x2, int64_t y2, std::string_view tile, const TileOptions &options) {
    static detail::EngineFunction engine_{ "Grid", "fill" };
    return engine_.call<void>(x1, y1, x2, y2, tile, detail::OrNil{ options });
}
void Grid::box(int64_t x1, int64_t y1, int64_t x2, int64_t y2, std::string_view tile, const TileOptions &options) {
    static detail::EngineFunction engine_{ "Grid", "box" };
    return engine_.call<void>(x1, y1, x2, y2, tile, detail::OrNil{ options });
}
bool Grid::walkable(int64_t x, int64_t y, std::optional<int64_t> floor) {
    static detail::EngineFunction engine_{ "Grid", "walkable" };
    return engine_.call<bool>(x, y, floor);
}
bool Grid::opaque(int64_t x, int64_t y, std::optional<int64_t> floor) {
    static detail::EngineFunction engine_{ "Grid", "opaque" };
    return engine_.call<bool>(x, y, floor);
}
std::optional<double> Grid::cost(int64_t x, int64_t y, std::optional<int64_t> floor) {
    static detail::EngineFunction engine_{ "Grid", "cost" };
    return engine_.call<std::optional<double>>(x, y, floor);
}
std::vector<Value> Grid::neighbors(int64_t x, int64_t y, std::optional<bool> diagonals, std::optional<bool> only_walkable, std::optional<int64_t> floor) {
    static detail::EngineFunction engine_{ "Grid", "neighbors" };
    return engine_.call<std::vector<Value>>(x, y, diagonals, only_walkable, floor);
}
bool Grid::line_of_sight(int64_t x0, int64_t y0, int64_t x1, int64_t y1, std::optional<int64_t> floor) {
    static detail::EngineFunction engine_{ "Grid", "line_of_sight" };
    return engine_.call<bool>(x0, y0, x1, y1, floor);
}
Value Grid::load_map(std::string_view source, const Value &legend, const TileOptions &options) {
    static detail::EngineFunction engine_{ "Grid", "load_map" };
    return engine_.call<Value>(source, legend, detail::OrNil{ options });
}
Value Grid::generate(const Value &options) {
    static detail::EngineFunction engine_{ "Grid", "generate" };
    return engine_.call<Value>(options);
}
int64_t Grid::build(const Value &layout, const Value &tiles, const TileOptions &options) {
    static detail::EngineFunction engine_{ "Grid", "build" };
    return engine_.call<int64_t>(layout, tiles, detail::OrNil{ options });
}
Value Grid::stamp(const Value &piece, int64_t x, int64_t y, std::optional<int64_t> rotation, const TileOptions &options) {
    static detail::EngineFunction engine_{ "Grid", "stamp" };
    return engine_.call<Value>(piece, x, y, rotation, detail::OrNil{ options });
}
std::optional<std::string> Pieces::load(std::string_view path, std::optional<std::string_view> id) {
    static detail::EngineFunction engine_{ "Pieces", "load" };
    return engine_.call<std::optional<std::string>>(path, id);
}
std::tuple<bool, std::optional<std::string>> Pieces::define(std::string_view id, const Value &definition) {
    static detail::EngineFunction engine_{ "Pieces", "define" };
    return engine_.call<std::tuple<bool, std::optional<std::string>>>(id, definition);
}
Value Pieces::get(std::string_view id) {
    static detail::EngineFunction engine_{ "Pieces", "get" };
    return engine_.call<Value>(id);
}
bool Pieces::has(std::string_view id) {
    static detail::EngineFunction engine_{ "Pieces", "has" };
    return engine_.call<bool>(id);
}
std::vector<std::string> Pieces::ids(std::optional<std::string_view> tag) {
    static detail::EngineFunction engine_{ "Pieces", "ids" };
    return engine_.call<std::vector<std::string>>(tag);
}
void Pieces::clear() {
    static detail::EngineFunction engine_{ "Pieces", "clear" };
    return engine_.call<void>();
}
Value Pieces::turned(const Value &piece, int64_t rotation) {
    static detail::EngineFunction engine_{ "Pieces", "turned" };
    return engine_.call<Value>(piece, rotation);
}
Value Pieces::generate(const Value &options) {
    static detail::EngineFunction engine_{ "Pieces", "generate" };
    return engine_.call<Value>(options);
}
InventoryObject Inventory::new_(int64_t size, const InventoryOptions &options) {
    static detail::EngineFunction engine_{ "Inventory", "new" };
    return engine_.call<InventoryObject>(size, detail::OrNil{ options });
}
bool Inventory::transfer(const InventoryObject &from, int64_t from_slot, const InventoryObject &to, int64_t to_slot, std::optional<int64_t> count) {
    static detail::EngineFunction engine_{ "Inventory", "transfer" };
    return engine_.call<bool>(from, from_slot, to, to_slot, count);
}
int64_t InventoryObject::size() const { return detail::get_field<int64_t>(*this, "size"); }
void InventoryObject::set_size(const int64_t &value) const { detail::set_field(*this, "size", value); }
double InventoryObject::money() const { return detail::get_field<double>(*this, "money"); }
void InventoryObject::set_money(const double &value) const { detail::set_field(*this, "money", value); }
std::string InventoryObject::name() const { return detail::get_field<std::string>(*this, "name"); }
void InventoryObject::set_name(const std::string &value) const { detail::set_field(*this, "name", value); }
std::optional<ItemStack> InventoryObject::get(int64_t slot) const {
    static detail::EngineFunction engine_{ "InventoryObject", "get" };
    return engine_.call_on<std::optional<ItemStack>>(*this, slot);
}
void InventoryObject::set(int64_t slot, std::optional<std::string_view> item, std::optional<int64_t> count) const {
    static detail::EngineFunction engine_{ "InventoryObject", "set" };
    return engine_.call_on<void>(*this, slot, item, count);
}
int64_t InventoryObject::add(std::string_view item, std::optional<int64_t> count) const {
    static detail::EngineFunction engine_{ "InventoryObject", "add" };
    return engine_.call_on<int64_t>(*this, item, count);
}
int64_t InventoryObject::remove(std::string_view item, std::optional<int64_t> count) const {
    static detail::EngineFunction engine_{ "InventoryObject", "remove" };
    return engine_.call_on<int64_t>(*this, item, count);
}
int64_t InventoryObject::count(std::string_view item) const {
    static detail::EngineFunction engine_{ "InventoryObject", "count" };
    return engine_.call_on<int64_t>(*this, item);
}
bool InventoryObject::has(std::string_view item, std::optional<int64_t> count) const {
    static detail::EngineFunction engine_{ "InventoryObject", "has" };
    return engine_.call_on<bool>(*this, item, count);
}
int64_t InventoryObject::free() const {
    static detail::EngineFunction engine_{ "InventoryObject", "free" };
    return engine_.call_on<int64_t>(*this);
}
bool InventoryObject::room_for(std::string_view item, std::optional<int64_t> count) const {
    static detail::EngineFunction engine_{ "InventoryObject", "room_for" };
    return engine_.call_on<bool>(*this, item, count);
}
bool InventoryObject::can_hold(int64_t slot, std::string_view item) const {
    static detail::EngineFunction engine_{ "InventoryObject", "can_hold" };
    return engine_.call_on<bool>(*this, slot, item);
}
Value InventoryObject::to_table() const {
    static detail::EngineFunction engine_{ "InventoryObject", "to_table" };
    return engine_.call_on<Value>(*this);
}
void InventoryObject::load_table(const Value &data) const {
    static detail::EngineFunction engine_{ "InventoryObject", "load_table" };
    return engine_.call_on<void>(*this, data);
}
void Dialogue::define(std::string_view id, const Value &tree) {
    static detail::EngineFunction engine_{ "Dialogue", "define" };
    return engine_.call<void>(id, tree);
}
void Dialogue::condition(std::string_view name, const Function &test) {
    static detail::EngineFunction engine_{ "Dialogue", "condition" };
    return engine_.call<void>(name, test);
}
void Dialogue::action(std::string_view name, const Function &run) {
    static detail::EngineFunction engine_{ "Dialogue", "action" };
    return engine_.call<void>(name, run);
}
DialogueRunner Dialogue::start(const Value &dialogue, const Value &context) {
    static detail::EngineFunction engine_{ "Dialogue", "start" };
    return engine_.call<DialogueRunner>(dialogue, context);
}
void Dialogue::set_flag(std::string_view name, const Value &value) {
    static detail::EngineFunction engine_{ "Dialogue", "set_flag" };
    return engine_.call<void>(name, value);
}
Value Dialogue::flag(std::string_view name) {
    static detail::EngineFunction engine_{ "Dialogue", "flag" };
    return engine_.call<Value>(name);
}
std::optional<std::string> DialogueRunner::speaker() const { return detail::get_field<std::optional<std::string>>(*this, "speaker"); }
void DialogueRunner::set_speaker(const std::optional<std::string> &value) const { detail::set_field(*this, "speaker", value); }
std::optional<std::string> DialogueRunner::text() const { return detail::get_field<std::optional<std::string>>(*this, "text"); }
void DialogueRunner::set_text(const std::optional<std::string> &value) const { detail::set_field(*this, "text", value); }
std::vector<DialogueChoice> DialogueRunner::choices() const { return detail::get_field<std::vector<DialogueChoice>>(*this, "choices"); }
void DialogueRunner::set_choices(const std::vector<DialogueChoice> &value) const { detail::set_field(*this, "choices", value); }
bool DialogueRunner::done() const { return detail::get_field<bool>(*this, "done"); }
void DialogueRunner::set_done(const bool &value) const { detail::set_field(*this, "done", value); }
Value DialogueRunner::choose(int64_t index) const {
    static detail::EngineFunction engine_{ "DialogueRunner", "choose" };
    return engine_.call_on<Value>(*this, index);
}
Value DialogueRunner::advance() const {
    static detail::EngineFunction engine_{ "DialogueRunner", "advance" };
    return engine_.call_on<Value>(*this);
}
void DialogueRunner::enter(std::string_view node) const {
    static detail::EngineFunction engine_{ "DialogueRunner", "enter" };
    return engine_.call_on<void>(*this, node);
}
void DialogueRunner::finish() const {
    static detail::EngineFunction engine_{ "DialogueRunner", "finish" };
    return engine_.call_on<void>(*this);
}
ShopObject Shop::new_(const ShopOptions &options) {
    static detail::EngineFunction engine_{ "Shop", "new" };
    return engine_.call<ShopObject>(options);
}
std::optional<double> ShopObject::price(std::string_view item) const {
    static detail::EngineFunction engine_{ "ShopObject", "price" };
    return engine_.call_on<std::optional<double>>(*this, item);
}
std::optional<double> ShopObject::sell_price(std::string_view item) const {
    static detail::EngineFunction engine_{ "ShopObject", "sell_price" };
    return engine_.call_on<std::optional<double>>(*this, item);
}
std::tuple<bool, std::optional<std::string>> ShopObject::buy(const InventoryObject &inventory, std::string_view item, std::optional<int64_t> count) const {
    static detail::EngineFunction engine_{ "ShopObject", "buy" };
    return engine_.call_on<std::tuple<bool, std::optional<std::string>>>(*this, inventory, item, count);
}
std::tuple<bool, std::optional<std::string>> ShopObject::sell(const InventoryObject &inventory, int64_t slot, std::optional<int64_t> count) const {
    static detail::EngineFunction engine_{ "ShopObject", "sell" };
    return engine_.call_on<std::tuple<bool, std::optional<std::string>>>(*this, inventory, slot, count);
}
Value ShopObject::entry(std::string_view item) const {
    static detail::EngineFunction engine_{ "ShopObject", "entry" };
    return engine_.call_on<Value>(*this, item);
}
Value ShopObject::to_table() const {
    static detail::EngineFunction engine_{ "ShopObject", "to_table" };
    return engine_.call_on<Value>(*this);
}
void ShopObject::load_table(const Value &data) const {
    static detail::EngineFunction engine_{ "ShopObject", "load_table" };
    return engine_.call_on<void>(*this, data);
}
Entity PrefabFunctions::spawn(std::string_view path, std::optional<Vector3> position, Entity parent) {
    static detail::EngineFunction engine_{ "Prefab", "spawn" };
    return engine_.call<Entity>(path, position, detail::OfEntity{ parent });
}
void Level::load(std::string_view path, const LevelOptions &options) {
    static detail::EngineFunction engine_{ "Level", "load" };
    return engine_.call<void>(path, detail::OrNil{ options });
}
std::vector<Entity> Level::add(std::string_view path) {
    static detail::EngineFunction engine_{ "Level", "add" };
    return engine_.call<std::vector<Entity>>(path);
}
void Level::resume(std::string_view key, const LevelOptions &options) {
    static detail::EngineFunction engine_{ "Level", "resume" };
    return engine_.call<void>(key, detail::OrNil{ options });
}
std::vector<std::string> Level::parked() {
    static detail::EngineFunction engine_{ "Level", "parked" };
    return engine_.call<std::vector<std::string>>();
}
bool Level::discard(std::string_view key) {
    static detail::EngineFunction engine_{ "Level", "discard" };
    return engine_.call<bool>(key);
}
std::string Level::current() {
    static detail::EngineFunction engine_{ "Level", "current" };
    return engine_.call<std::string>();
}
EditableMesh Mesh::New() {
    static detail::EngineFunction engine_{ "Mesh", "New" };
    return engine_.call<EditableMesh>();
}
EditableMesh Mesh::Shape(std::string_view name, const Value &parameters) {
    static detail::EngineFunction engine_{ "Mesh", "Shape" };
    return engine_.call<EditableMesh>(name, parameters);
}
std::vector<std::string> Mesh::Shapes() {
    static detail::EngineFunction engine_{ "Mesh", "Shapes" };
    return engine_.call<std::vector<std::string>>();
}
EditableMesh Mesh::FromOutline(const std::vector<Vector2> &points, std::optional<double> height) {
    static detail::EngineFunction engine_{ "Mesh", "FromOutline" };
    return engine_.call<EditableMesh>(points, height);
}
std::tuple<EditableMesh, std::optional<std::string>> Mesh::Load(std::string_view path) {
    static detail::EngineFunction engine_{ "Mesh", "Load" };
    return engine_.call<std::tuple<EditableMesh, std::optional<std::string>>>(path);
}
int64_t EditableMesh::VertexCount() const {
    static detail::EngineFunction engine_{ "EditableMesh", "VertexCount" };
    return engine_.call_on<int64_t>(*this);
}
int64_t EditableMesh::FaceCount() const {
    static detail::EngineFunction engine_{ "EditableMesh", "FaceCount" };
    return engine_.call_on<int64_t>(*this);
}
int64_t EditableMesh::AddVertex(Vector3 position) const {
    static detail::EngineFunction engine_{ "EditableMesh", "AddVertex" };
    return engine_.call_on<int64_t>(*this, position);
}
Vector3 EditableMesh::Vertex(int64_t index) const {
    static detail::EngineFunction engine_{ "EditableMesh", "Vertex" };
    return engine_.call_on<Vector3>(*this, index);
}
void EditableMesh::SetVertex(int64_t index, Vector3 position) const {
    static detail::EngineFunction engine_{ "EditableMesh", "SetVertex" };
    return engine_.call_on<void>(*this, index, position);
}
std::optional<int64_t> EditableMesh::AddFace(const std::vector<int64_t> &vertices) const {
    static detail::EngineFunction engine_{ "EditableMesh", "AddFace" };
    return engine_.call_on<std::optional<int64_t>>(*this, vertices);
}
std::vector<int64_t> EditableMesh::Face(int64_t face) const {
    static detail::EngineFunction engine_{ "EditableMesh", "Face" };
    return engine_.call_on<std::vector<int64_t>>(*this, face);
}
Vector3 EditableMesh::FaceNormal(int64_t face) const {
    static detail::EngineFunction engine_{ "EditableMesh", "FaceNormal" };
    return engine_.call_on<Vector3>(*this, face);
}
Vector3 EditableMesh::FaceCenter(int64_t face) const {
    static detail::EngineFunction engine_{ "EditableMesh", "FaceCenter" };
    return engine_.call_on<Vector3>(*this, face);
}
std::tuple<Vector3, Vector3> EditableMesh::Bounds() const {
    static detail::EngineFunction engine_{ "EditableMesh", "Bounds" };
    return engine_.call_on<std::tuple<Vector3, Vector3>>(*this);
}
EditableMesh EditableMesh::Copy() const {
    static detail::EngineFunction engine_{ "EditableMesh", "Copy" };
    return engine_.call_on<EditableMesh>(*this);
}
void EditableMesh::SetColor(const Value &faces, Color color) const {
    static detail::EngineFunction engine_{ "EditableMesh", "SetColor" };
    return engine_.call_on<void>(*this, faces, color);
}
void EditableMesh::SetMaterial(const Value &faces, int64_t slot) const {
    static detail::EngineFunction engine_{ "EditableMesh", "SetMaterial" };
    return engine_.call_on<void>(*this, faces, slot);
}
void EditableMesh::SetSmooth(const Value &faces, std::optional<int64_t> group) const {
    static detail::EngineFunction engine_{ "EditableMesh", "SetSmooth" };
    return engine_.call_on<void>(*this, faces, group);
}
void EditableMesh::SetVertexColor(int64_t index, Color color) const {
    static detail::EngineFunction engine_{ "EditableMesh", "SetVertexColor" };
    return engine_.call_on<void>(*this, index, color);
}
Color EditableMesh::VertexColor(int64_t index) const {
    static detail::EngineFunction engine_{ "EditableMesh", "VertexColor" };
    return engine_.call_on<Color>(*this, index);
}
void EditableMesh::Unwrap(const Value &faces, std::optional<std::string_view> mode) const {
    static detail::EngineFunction engine_{ "EditableMesh", "Unwrap" };
    return engine_.call_on<void>(*this, faces, mode);
}
Vector2 EditableMesh::UV(int64_t face, int64_t corner) const {
    static detail::EngineFunction engine_{ "EditableMesh", "UV" };
    return engine_.call_on<Vector2>(*this, face, corner);
}
void EditableMesh::SetUV(int64_t face, int64_t corner, Vector2 uv) const {
    static detail::EngineFunction engine_{ "EditableMesh", "SetUV" };
    return engine_.call_on<void>(*this, face, corner, uv);
}
bool EditableMesh::Extrude(const Value &faces, std::optional<double> distance) const {
    static detail::EngineFunction engine_{ "EditableMesh", "Extrude" };
    return engine_.call_on<bool>(*this, faces, distance);
}
bool EditableMesh::Inset(const Value &faces, std::optional<double> distance) const {
    static detail::EngineFunction engine_{ "EditableMesh", "Inset" };
    return engine_.call_on<bool>(*this, faces, distance);
}
bool EditableMesh::Subdivide(const Value &faces) const {
    static detail::EngineFunction engine_{ "EditableMesh", "Subdivide" };
    return engine_.call_on<bool>(*this, faces);
}
bool EditableMesh::Flip(const Value &faces) const {
    static detail::EngineFunction engine_{ "EditableMesh", "Flip" };
    return engine_.call_on<bool>(*this, faces);
}
bool EditableMesh::DeleteFaces(const Value &faces) const {
    static detail::EngineFunction engine_{ "EditableMesh", "DeleteFaces" };
    return engine_.call_on<bool>(*this, faces);
}
bool EditableMesh::Detach(const Value &faces) const {
    static detail::EngineFunction engine_{ "EditableMesh", "Detach" };
    return engine_.call_on<bool>(*this, faces);
}
bool EditableMesh::Bevel(const std::vector<std::vector<int64_t>> &edges, std::optional<double> distance) const {
    static detail::EngineFunction engine_{ "EditableMesh", "Bevel" };
    return engine_.call_on<bool>(*this, edges, distance);
}
int64_t EditableMesh::Weld(std::optional<double> distance) const {
    static detail::EngineFunction engine_{ "EditableMesh", "Weld" };
    return engine_.call_on<int64_t>(*this, distance);
}
EditableMesh EditableMesh::Move(Vector3 offset) const {
    static detail::EngineFunction engine_{ "EditableMesh", "Move" };
    return engine_.call_on<EditableMesh>(*this, offset);
}
EditableMesh EditableMesh::Scale(const Value &scale) const {
    static detail::EngineFunction engine_{ "EditableMesh", "Scale" };
    return engine_.call_on<EditableMesh>(*this, scale);
}
EditableMesh EditableMesh::Rotate(Vector3 axis, double degrees) const {
    static detail::EngineFunction engine_{ "EditableMesh", "Rotate" };
    return engine_.call_on<EditableMesh>(*this, axis, degrees);
}
EditableMesh EditableMesh::Union(const EditableMesh &other, std::optional<Vector3> offset) const {
    static detail::EngineFunction engine_{ "EditableMesh", "Union" };
    return engine_.call_on<EditableMesh>(*this, other, offset);
}
EditableMesh EditableMesh::Subtract(const EditableMesh &other, std::optional<Vector3> offset) const {
    static detail::EngineFunction engine_{ "EditableMesh", "Subtract" };
    return engine_.call_on<EditableMesh>(*this, other, offset);
}
EditableMesh EditableMesh::Intersect(const EditableMesh &other, std::optional<Vector3> offset) const {
    static detail::EngineFunction engine_{ "EditableMesh", "Intersect" };
    return engine_.call_on<EditableMesh>(*this, other, offset);
}
EditableMesh EditableMesh::Append(const EditableMesh &other, std::optional<Vector3> offset) const {
    static detail::EngineFunction engine_{ "EditableMesh", "Append" };
    return engine_.call_on<EditableMesh>(*this, other, offset);
}
int64_t EditableMesh::Brush(const MeshBrush &brush) const {
    static detail::EngineFunction engine_{ "EditableMesh", "Brush" };
    return engine_.call_on<int64_t>(*this, brush);
}
std::tuple<std::optional<int64_t>, std::optional<double>, std::optional<Vector3>> EditableMesh::Raycast(const Ray &ray) const {
    static detail::EngineFunction engine_{ "EditableMesh", "Raycast" };
    return engine_.call_on<std::tuple<std::optional<int64_t>, std::optional<double>, std::optional<Vector3>>>(*this, ray);
}
bool EditableMesh::Save(std::string_view path) const {
    static detail::EngineFunction engine_{ "EditableMesh", "Save" };
    return engine_.call_on<bool>(*this, path);
}
void EditableMesh::Show(Entity entity) const {
    static detail::EngineFunction engine_{ "EditableMesh", "Show" };
    return engine_.call_on<void>(*this, detail::OfEntity{ entity });
}
std::optional<RayHit> Physics::raycast(Vector3 origin, Vector3 direction, std::optional<double> max_distance, const QueryOptions &options) {
    static detail::EngineFunction engine_{ "Physics", "raycast" };
    return engine_.call<std::optional<RayHit>>(origin, direction, max_distance, detail::OrNil{ options });
}
std::tuple<std::optional<Vector3>, std::optional<Vector3>> Physics::screen_ray(std::optional<double> x, std::optional<double> y) {
    static detail::EngineFunction engine_{ "Physics", "screen_ray" };
    return engine_.call<std::tuple<std::optional<Vector3>, std::optional<Vector3>>>(x, y);
}
std::optional<RayHit> Physics::pick(std::optional<double> x, std::optional<double> y, const QueryOptions &options) {
    static detail::EngineFunction engine_{ "Physics", "pick" };
    return engine_.call<std::optional<RayHit>>(x, y, detail::OrNil{ options });
}
std::optional<RayHit> Physics::sweep(const Shape &shape, Vector3 motion, const QueryOptions &options) {
    static detail::EngineFunction engine_{ "Physics", "sweep" };
    return engine_.call<std::optional<RayHit>>(shape, motion, detail::OrNil{ options });
}
std::tuple<std::vector<Entity>, std::optional<bool>> Physics::overlap(const Shape &shape, const QueryOptions &options) {
    static detail::EngineFunction engine_{ "Physics", "overlap" };
    return engine_.call<std::tuple<std::vector<Entity>, std::optional<bool>>>(shape, detail::OrNil{ options });
}
std::vector<Entity> Physics::inside(Entity trigger) {
    static detail::EngineFunction engine_{ "Physics", "inside" };
    return engine_.call<std::vector<Entity>>(detail::OfEntity{ trigger });
}
void Physics::impulse(Entity entity, Vector3 impulse) {
    static detail::EngineFunction engine_{ "Physics", "impulse" };
    return engine_.call<void>(detail::OfEntity{ entity }, impulse);
}
void Physics::wake(Entity entity) {
    static detail::EngineFunction engine_{ "Physics", "wake" };
    return engine_.call<void>(detail::OfEntity{ entity });
}
Vector3 Physics::gravity() {
    static detail::EngineFunction engine_{ "Physics", "gravity" };
    return engine_.call<Vector3>();
}
void Physics::set_gravity(Vector3 gravity) {
    static detail::EngineFunction engine_{ "Physics", "set_gravity" };
    return engine_.call<void>(gravity);
}
std::tuple<bool, std::optional<std::string>> Save::write(std::string_view slot, const Value &data) {
    static detail::EngineFunction engine_{ "Save", "write" };
    return engine_.call<std::tuple<bool, std::optional<std::string>>>(slot, data);
}
Value Save::read(std::string_view slot) {
    static detail::EngineFunction engine_{ "Save", "read" };
    return engine_.call<Value>(slot);
}
bool Save::exists(std::string_view slot) {
    static detail::EngineFunction engine_{ "Save", "exists" };
    return engine_.call<bool>(slot);
}
bool Save::delete_(std::string_view slot) {
    static detail::EngineFunction engine_{ "Save", "delete" };
    return engine_.call<bool>(slot);
}
std::vector<std::string> Save::list() {
    static detail::EngineFunction engine_{ "Save", "list" };
    return engine_.call<std::vector<std::string>>();
}
std::string Save::folder() {
    static detail::EngineFunction engine_{ "Save", "folder" };
    return engine_.call<std::string>();
}
std::tuple<bool, std::optional<std::string>> Save::game(std::string_view slot, const Value &meta, const SaveOptions &options) {
    static detail::EngineFunction engine_{ "Save", "game" };
    return engine_.call<std::tuple<bool, std::optional<std::string>>>(slot, meta, detail::OrNil{ options });
}
bool Save::load_game(std::string_view slot, const LevelOptions &options) {
    static detail::EngineFunction engine_{ "Save", "load_game" };
    return engine_.call<bool>(slot, detail::OrNil{ options });
}
std::optional<SaveInfo> Save::info(std::string_view slot) {
    static detail::EngineFunction engine_{ "Save", "info" };
    return engine_.call<std::optional<SaveInfo>>(slot);
}
void Save::register_(std::string_view name, const SaveSection &section) {
    static detail::EngineFunction engine_{ "Save", "register" };
    return engine_.call<void>(name, section);
}
std::vector<Entity> Selection::get() {
    static detail::EngineFunction engine_{ "Selection", "get" };
    return engine_.call<std::vector<Entity>>();
}
int64_t Selection::count() {
    static detail::EngineFunction engine_{ "Selection", "count" };
    return engine_.call<int64_t>();
}
bool Selection::contains(Entity unit) {
    static detail::EngineFunction engine_{ "Selection", "contains" };
    return engine_.call<bool>(detail::OfEntity{ unit });
}
void Selection::set(const Value &units) {
    static detail::EngineFunction engine_{ "Selection", "set" };
    return engine_.call<void>(units);
}
void Selection::clear() {
    static detail::EngineFunction engine_{ "Selection", "clear" };
    return engine_.call<void>();
}
void Selection::add(const Value &units) {
    static detail::EngineFunction engine_{ "Selection", "add" };
    return engine_.call<void>(units);
}
void Selection::remove(const Value &units) {
    static detail::EngineFunction engine_{ "Selection", "remove" };
    return engine_.call<void>(units);
}
void Selection::toggle(Entity unit) {
    static detail::EngineFunction engine_{ "Selection", "toggle" };
    return engine_.call<void>(detail::OfEntity{ unit });
}
std::string Selection::type_of(Entity unit) {
    static detail::EngineFunction engine_{ "Selection", "type_of" };
    return engine_.call<std::string>(detail::OfEntity{ unit });
}
Entity Selection::unit_at(std::optional<double> x, std::optional<double> y) {
    static detail::EngineFunction engine_{ "Selection", "unit_at" };
    return engine_.call<Entity>(x, y);
}
std::vector<Entity> Selection::units_in_rect(double x0, double y0, double x1, double y1) {
    static detail::EngineFunction engine_{ "Selection", "units_in_rect" };
    return engine_.call<std::vector<Entity>>(x0, y0, x1, y1);
}
Entity Selection::select_at(std::optional<double> x, std::optional<double> y, std::optional<bool> additive) {
    static detail::EngineFunction engine_{ "Selection", "select_at" };
    return engine_.call<Entity>(x, y, additive);
}
std::vector<Entity> Selection::select_rect(double x0, double y0, double x1, double y1, std::optional<bool> additive) {
    static detail::EngineFunction engine_{ "Selection", "select_rect" };
    return engine_.call<std::vector<Entity>>(x0, y0, x1, y1, additive);
}
std::vector<Entity> Selection::select_same_type(Entity unit, std::optional<bool> on_screen, std::optional<bool> additive) {
    static detail::EngineFunction engine_{ "Selection", "select_same_type" };
    return engine_.call<std::vector<Entity>>(detail::OfEntity{ unit }, on_screen, additive);
}
void Selection::assign_group(int64_t n) {
    static detail::EngineFunction engine_{ "Selection", "assign_group" };
    return engine_.call<void>(n);
}
void Selection::add_to_group(int64_t n) {
    static detail::EngineFunction engine_{ "Selection", "add_to_group" };
    return engine_.call<void>(n);
}
std::vector<Entity> Selection::group(int64_t n) {
    static detail::EngineFunction engine_{ "Selection", "group" };
    return engine_.call<std::vector<Entity>>(n);
}
bool Selection::recall_group(int64_t n, std::optional<bool> focus_camera) {
    static detail::EngineFunction engine_{ "Selection", "recall_group" };
    return engine_.call<bool>(n, focus_camera);
}
std::tuple<std::optional<double>, std::optional<double>> Selection::center(const std::optional<std::vector<Entity>> &units) {
    static detail::EngineFunction engine_{ "Selection", "center" };
    return engine_.call<std::tuple<std::optional<double>, std::optional<double>>>(units);
}
void Selection::configure(const Value &options) {
    static detail::EngineFunction engine_{ "Selection", "configure" };
    return engine_.call<void>(options);
}
void Selection::enable(const Value &options) {
    static detail::EngineFunction engine_{ "Selection", "enable" };
    return engine_.call<void>(options);
}
void Selection::disable() {
    static detail::EngineFunction engine_{ "Selection", "disable" };
    return engine_.call<void>();
}
void Orders::configure(const Value &options) {
    static detail::EngineFunction engine_{ "Orders", "configure" };
    return engine_.call<void>(options);
}
std::vector<Value> Orders::formation(int64_t n, std::optional<double> spacing) {
    static detail::EngineFunction engine_{ "Orders", "formation" };
    return engine_.call<std::vector<Value>>(n, spacing);
}
void Orders::give(const Value &units, const Value &order, std::optional<bool> queued) {
    static detail::EngineFunction engine_{ "Orders", "give" };
    return engine_.call<void>(units, order, queued);
}
void Orders::move(const Value &units, Vector3 point, std::optional<bool> queued, const Value &options) {
    static detail::EngineFunction engine_{ "Orders", "move" };
    return engine_.call<void>(units, point, queued, options);
}
void Orders::attack(const Value &units, Entity target, std::optional<bool> queued, const Value &options) {
    static detail::EngineFunction engine_{ "Orders", "attack" };
    return engine_.call<void>(units, detail::OfEntity{ target }, queued, options);
}
void Orders::patrol(const Value &units, const std::vector<Vector3> &points, std::optional<bool> queued) {
    static detail::EngineFunction engine_{ "Orders", "patrol" };
    return engine_.call<void>(units, points, queued);
}
void Orders::hold(const Value &units, std::optional<bool> queued) {
    static detail::EngineFunction engine_{ "Orders", "hold" };
    return engine_.call<void>(units, queued);
}
void Orders::stop(const Value &units) {
    static detail::EngineFunction engine_{ "Orders", "stop" };
    return engine_.call<void>(units);
}
Value Orders::current(Entity unit) {
    static detail::EngineFunction engine_{ "Orders", "current" };
    return engine_.call<Value>(detail::OfEntity{ unit });
}
std::vector<Value> Orders::queued(Entity unit) {
    static detail::EngineFunction engine_{ "Orders", "queued" };
    return engine_.call<std::vector<Value>>(detail::OfEntity{ unit });
}
int64_t Orders::count(Entity unit) {
    static detail::EngineFunction engine_{ "Orders", "count" };
    return engine_.call<int64_t>(detail::OfEntity{ unit });
}
std::vector<Value> Orders::waypoints(Entity unit) {
    static detail::EngineFunction engine_{ "Orders", "waypoints" };
    return engine_.call<std::vector<Value>>(detail::OfEntity{ unit });
}
void Orders::enable(const Value &options) {
    static detail::EngineFunction engine_{ "Orders", "enable" };
    return engine_.call<void>(options);
}
void Orders::disable() {
    static detail::EngineFunction engine_{ "Orders", "disable" };
    return engine_.call<void>();
}
void Orders::show_markers(std::optional<bool> on) {
    static detail::EngineFunction engine_{ "Orders", "show_markers" };
    return engine_.call<void>(on);
}
Value Placement::setup(const Value &options) {
    static detail::EngineFunction engine_{ "Placement", "setup" };
    return engine_.call<Value>(options);
}
std::tuple<int64_t, int64_t> Placement::snap(Vector3 point) {
    static detail::EngineFunction engine_{ "Placement", "snap" };
    return engine_.call<std::tuple<int64_t, int64_t>>(point);
}
std::tuple<int64_t, int64_t> Placement::cell_for(const Value &def, Vector3 point, std::optional<int64_t> rotation) {
    static detail::EngineFunction engine_{ "Placement", "cell_for" };
    return engine_.call<std::tuple<int64_t, int64_t>>(def, point, rotation);
}
Vector3 Placement::center(const Value &def, int64_t x, int64_t y, std::optional<int64_t> rotation) {
    static detail::EngineFunction engine_{ "Placement", "center" };
    return engine_.call<Vector3>(def, x, y, rotation);
}
std::vector<Value> Placement::cells(const Value &def, int64_t x, int64_t y, std::optional<int64_t> rotation) {
    static detail::EngineFunction engine_{ "Placement", "cells" };
    return engine_.call<std::vector<Value>>(def, x, y, rotation);
}
Entity Placement::occupant(int64_t x, int64_t y) {
    static detail::EngineFunction engine_{ "Placement", "occupant" };
    return engine_.call<Entity>(x, y);
}
void Placement::occupy(Entity building, int64_t x, int64_t y, std::optional<int64_t> w, std::optional<int64_t> h) {
    static detail::EngineFunction engine_{ "Placement", "occupy" };
    return engine_.call<void>(detail::OfEntity{ building }, x, y, w, h);
}
void Placement::release(Entity building) {
    static detail::EngineFunction engine_{ "Placement", "release" };
    return engine_.call<void>(detail::OfEntity{ building });
}
void Placement::clear() {
    static detail::EngineFunction engine_{ "Placement", "clear" };
    return engine_.call<void>();
}
std::tuple<bool, std::optional<std::string>> Placement::can_place(const Value &def, int64_t x, int64_t y, std::optional<int64_t> rotation) {
    static detail::EngineFunction engine_{ "Placement", "can_place" };
    return engine_.call<std::tuple<bool, std::optional<std::string>>>(def, x, y, rotation);
}
Entity Placement::place(const Value &def, int64_t x, int64_t y, std::optional<int64_t> rotation) {
    static detail::EngineFunction engine_{ "Placement", "place" };
    return engine_.call<Entity>(def, x, y, rotation);
}
void Placement::start(const Value &def) {
    static detail::EngineFunction engine_{ "Placement", "start" };
    return engine_.call<void>(def);
}
void Placement::cancel() {
    static detail::EngineFunction engine_{ "Placement", "cancel" };
    return engine_.call<void>();
}
Value Placement::active() {
    static detail::EngineFunction engine_{ "Placement", "active" };
    return engine_.call<Value>();
}
void Placement::rotate(std::optional<int64_t> quarter_turns) {
    static detail::EngineFunction engine_{ "Placement", "rotate" };
    return engine_.call<void>(quarter_turns);
}
int64_t Placement::rotation() {
    static detail::EngineFunction engine_{ "Placement", "rotation" };
    return engine_.call<int64_t>();
}
std::tuple<bool, std::optional<std::string>> Placement::preview(int64_t x, int64_t y) {
    static detail::EngineFunction engine_{ "Placement", "preview" };
    return engine_.call<std::tuple<bool, std::optional<std::string>>>(x, y);
}
Entity Placement::confirm() {
    static detail::EngineFunction engine_{ "Placement", "confirm" };
    return engine_.call<Entity>();
}
Entity UI::find(std::string_view path) {
    static detail::EngineFunction engine_{ "UI", "find" };
    return engine_.call<Entity>(path);
}
std::string UI::text(Entity element) {
    static detail::EngineFunction engine_{ "UI", "text" };
    return engine_.call<std::string>(detail::OfEntity{ element });
}
void UI::set_text(Entity element, std::string_view text) {
    static detail::EngineFunction engine_{ "UI", "set_text" };
    return engine_.call<void>(detail::OfEntity{ element }, text);
}
void UI::show(Entity element, std::optional<bool> on) {
    static detail::EngineFunction engine_{ "UI", "show" };
    return engine_.call<void>(detail::OfEntity{ element }, on);
}
void UI::hide(Entity element) {
    static detail::EngineFunction engine_{ "UI", "hide" };
    return engine_.call<void>(detail::OfEntity{ element });
}
bool UI::visible(Entity element) {
    static detail::EngineFunction engine_{ "UI", "visible" };
    return engine_.call<bool>(detail::OfEntity{ element });
}
UIRect UI::rect(Entity element) {
    static detail::EngineFunction engine_{ "UI", "rect" };
    return engine_.call<UIRect>(detail::OfEntity{ element });
}
void UI::focus(Entity element) {
    static detail::EngineFunction engine_{ "UI", "focus" };
    return engine_.call<void>(detail::OfEntity{ element });
}
Entity UI::focused() {
    static detail::EngineFunction engine_{ "UI", "focused" };
    return engine_.call<Entity>();
}
bool UI::wants_mouse() {
    static detail::EngineFunction engine_{ "UI", "wants_mouse" };
    return engine_.call<bool>();
}
bool UI::wants_keyboard() {
    static detail::EngineFunction engine_{ "UI", "wants_keyboard" };
    return engine_.call<bool>();
}
bool UI::pressed(Entity element) {
    static detail::EngineFunction engine_{ "UI", "pressed" };
    return engine_.call<bool>(detail::OfEntity{ element });
}
Entity UI::create(std::string_view kind, std::optional<std::string_view> name, Entity parent) {
    static detail::EngineFunction engine_{ "UI", "create" };
    return engine_.call<Entity>(kind, name, detail::OfEntity{ parent });
}
void UI::connect(Entity element, std::string_view event, const Function &handler) {
    static detail::EngineFunction engine_{ "UI", "connect" };
    return engine_.call<void>(detail::OfEntity{ element }, event, handler);
}
std::tuple<std::optional<double>, std::optional<double>> UI::mouse(Entity element) {
    static detail::EngineFunction engine_{ "UI", "mouse" };
    return engine_.call<std::tuple<std::optional<double>, std::optional<double>>>(detail::OfEntity{ element });
}
Entity UI::pick() {
    static detail::EngineFunction engine_{ "UI", "pick" };
    return engine_.call<Entity>();
}
bool UI::mouse_down(std::optional<int64_t> button) {
    static detail::EngineFunction engine_{ "UI", "mouse_down" };
    return engine_.call<bool>(button);
}
double UI::wheel() {
    static detail::EngineFunction engine_{ "UI", "wheel" };
    return engine_.call<double>();
}
Entity UI::tween(Entity element, std::string_view property, double to, std::optional<double> seconds, std::optional<std::string_view> ease, std::optional<double> delay) {
    static detail::EngineFunction engine_{ "UI", "tween" };
    return engine_.call<Entity>(detail::OfEntity{ element }, property, to, seconds, ease, delay);
}
void UI::stop_tweens(Entity element) {
    static detail::EngineFunction engine_{ "UI", "stop_tweens" };
    return engine_.call<void>(detail::OfEntity{ element });
}
std::string UI::translate(std::string_view key) {
    static detail::EngineFunction engine_{ "UI", "translate" };
    return engine_.call<std::string>(key);
}
bool UI::set_language(std::string_view name) {
    static detail::EngineFunction engine_{ "UI", "set_language" };
    return engine_.call<bool>(name);
}
std::string UI::language() {
    static detail::EngineFunction engine_{ "UI", "language" };
    return engine_.call<std::string>();
}
std::vector<std::string> UI::languages() {
    static detail::EngineFunction engine_{ "UI", "languages" };
    return engine_.call<std::vector<std::string>>();
}
bool UI::load_strings(std::string_view path) {
    static detail::EngineFunction engine_{ "UI", "load_strings" };
    return engine_.call<bool>(path);
}
Entity UI::navigation_focus(Entity element) {
    static detail::EngineFunction engine_{ "UI", "navigation_focus" };
    return engine_.call<Entity>(detail::OfEntity{ element });
}
void UI::open(Entity dropdown, std::optional<bool> on) {
    static detail::EngineFunction engine_{ "UI", "open" };
    return engine_.call<void>(detail::OfEntity{ dropdown }, on);
}
int64_t UI::selected(Entity element) {
    static detail::EngineFunction engine_{ "UI", "selected" };
    return engine_.call<int64_t>(detail::OfEntity{ element });
}
void UI::select(Entity element, int64_t index) {
    static detail::EngineFunction engine_{ "UI", "select" };
    return engine_.call<void>(detail::OfEntity{ element }, index);
}
std::vector<std::string> UI::items(Entity element) {
    static detail::EngineFunction engine_{ "UI", "items" };
    return engine_.call<std::vector<std::string>>(detail::OfEntity{ element });
}
void UI::set_items(Entity element, const std::vector<std::string> &items) {
    static detail::EngineFunction engine_{ "UI", "set_items" };
    return engine_.call<void>(detail::OfEntity{ element }, items);
}
std::tuple<std::optional<double>, std::optional<double>> UI::mouse_position() {
    static detail::EngineFunction engine_{ "UI", "mouse_position" };
    return engine_.call<std::tuple<std::optional<double>, std::optional<double>>>();
}
std::vector<Entity> UI::entities_in_rect(double x, double y, double w, double h, std::optional<std::string_view> component) {
    static detail::EngineFunction engine_{ "UI", "entities_in_rect" };
    return engine_.call<std::vector<Entity>>(x, y, w, h, component);
}
void UI::set_row_count(Entity table, int64_t rows) {
    static detail::EngineFunction engine_{ "UI", "set_row_count" };
    return engine_.call<void>(detail::OfEntity{ table }, rows);
}
void UI::set_cells(Entity table, int64_t first, const std::vector<std::vector<Value>> &rows) {
    static detail::EngineFunction engine_{ "UI", "set_cells" };
    return engine_.call<void>(detail::OfEntity{ table }, first, rows);
}
std::tuple<int64_t, int64_t> UI::view(Entity table) {
    static detail::EngineFunction engine_{ "UI", "view" };
    return engine_.call<std::tuple<int64_t, int64_t>>(detail::OfEntity{ table });
}
std::tuple<int64_t, bool> UI::sort(Entity table) {
    static detail::EngineFunction engine_{ "UI", "sort" };
    return engine_.call<std::tuple<int64_t, bool>>(detail::OfEntity{ table });
}
void UI::set_nodes(Entity view, const std::vector<Value> &nodes, const std::optional<std::vector<Value>> &links) {
    static detail::EngineFunction engine_{ "UI", "set_nodes" };
    return engine_.call<void>(detail::OfEntity{ view }, nodes, links);
}
void UI::frame_nodes(Entity view) {
    static detail::EngineFunction engine_{ "UI", "frame_nodes" };
    return engine_.call<void>(detail::OfEntity{ view });
}
void UI::set_series(Entity chart, int64_t index, const std::vector<double> &values, std::optional<std::string_view> name, const std::optional<std::vector<int64_t>> &color) {
    static detail::EngineFunction engine_{ "UI", "set_series" };
    return engine_.call<void>(detail::OfEntity{ chart }, index, values, name, color);
}
Tooltip Widgets::tooltip(Entity canvas) {
    static detail::EngineFunction engine_{ "Widgets", "tooltip" };
    return engine_.call<Tooltip>(detail::OfEntity{ canvas });
}
WidgetWindow Widgets::window(Entity parent, std::string_view title, double x, double y, double w, double h) {
    static detail::EngineFunction engine_{ "Widgets", "window" };
    return engine_.call<WidgetWindow>(detail::OfEntity{ parent }, title, x, y, w, h);
}
Value Widgets::item_grid(Entity parent, const InventoryObject &inventory, const Value &options) {
    static detail::EngineFunction engine_{ "Widgets", "item_grid" };
    return engine_.call<Value>(detail::OfEntity{ parent }, inventory, options);
}
ScrollList Widgets::scroll_list(Entity parent, double x, double y, double w, double h, std::optional<double> row_height) {
    static detail::EngineFunction engine_{ "Widgets", "scroll_list" };
    return engine_.call<ScrollList>(detail::OfEntity{ parent }, x, y, w, h, row_height);
}
DialogueBox Widgets::dialogue_box(Entity parent, const Value &options) {
    static detail::EngineFunction engine_{ "Widgets", "dialogue_box" };
    return engine_.call<DialogueBox>(detail::OfEntity{ parent }, options);
}
Value Widgets::shop_screen(Entity parent, const ShopObject &shop, const InventoryObject &inventory, const Tooltip &tooltip) {
    static detail::EngineFunction engine_{ "Widgets", "shop_screen" };
    return engine_.call<Value>(detail::OfEntity{ parent }, shop, inventory, tooltip);
}
void Tooltip::show(std::string_view text, const std::optional<UIRect> &rect) const {
    static detail::EngineFunction engine_{ "Tooltip", "show" };
    return engine_.call_on<void>(*this, text, rect);
}
void Tooltip::hide() const {
    static detail::EngineFunction engine_{ "Tooltip", "hide" };
    return engine_.call_on<void>(*this);
}
Entity ScrollList::add(std::string_view text, const Function &on_press) const {
    static detail::EngineFunction engine_{ "ScrollList", "add" };
    return engine_.call_on<Entity>(*this, text, on_press);
}
void ScrollList::clear() const {
    static detail::EngineFunction engine_{ "ScrollList", "clear" };
    return engine_.call_on<void>(*this);
}
void ScrollList::scroll_to(int64_t row) const {
    static detail::EngineFunction engine_{ "ScrollList", "scroll_to" };
    return engine_.call_on<void>(*this, row);
}
void DialogueBox::show(const DialogueRunner &runner) const {
    static detail::EngineFunction engine_{ "DialogueBox", "show" };
    return engine_.call_on<void>(*this, runner);
}
Entity WorldFunctions::create() const {
    static detail::EngineFunction engine_{ "world", "create" };
    return engine_.call<Entity>();
}
Entity WorldFunctions::spawn(std::optional<std::string_view> name, Entity parent) const {
    static detail::EngineFunction engine_{ "world", "spawn" };
    return engine_.call<Entity>(name, detail::OfEntity{ parent });
}
void WorldFunctions::destroy(Entity entity) const {
    static detail::EngineFunction engine_{ "world", "destroy" };
    return engine_.call<void>(detail::OfEntity{ entity });
}
bool WorldFunctions::alive(Entity entity) const {
    static detail::EngineFunction engine_{ "world", "alive" };
    return engine_.call<bool>(detail::OfEntity{ entity });
}
bool WorldFunctions::has(Entity entity, std::string_view type) const {
    static detail::EngineFunction engine_{ "world", "has" };
    return engine_.call<bool>(detail::OfEntity{ entity }, type);
}
void WorldFunctions::remove(Entity entity, std::string_view type) const {
    static detail::EngineFunction engine_{ "world", "remove" };
    return engine_.call<void>(detail::OfEntity{ entity }, type);
}
int64_t WorldFunctions::count(std::string_view type) const {
    static detail::EngineFunction engine_{ "world", "count" };
    return engine_.call<int64_t>(type);
}
std::string WorldFunctions::name(Entity entity) const {
    static detail::EngineFunction engine_{ "world", "name" };
    return engine_.call<std::string>(detail::OfEntity{ entity });
}
void WorldFunctions::set_name(Entity entity, std::string_view name) const {
    static detail::EngineFunction engine_{ "world", "set_name" };
    return engine_.call<void>(detail::OfEntity{ entity }, name);
}
Entity WorldFunctions::parent(Entity entity) const {
    static detail::EngineFunction engine_{ "world", "parent" };
    return engine_.call<Entity>(detail::OfEntity{ entity });
}
std::vector<Entity> WorldFunctions::children(Entity entity) const {
    static detail::EngineFunction engine_{ "world", "children" };
    return engine_.call<std::vector<Entity>>(detail::OfEntity{ entity });
}
bool WorldFunctions::set_parent(Entity entity, Entity parent, std::optional<bool> keep_world_position) const {
    static detail::EngineFunction engine_{ "world", "set_parent" };
    return engine_.call<bool>(detail::OfEntity{ entity }, detail::OfEntity{ parent }, keep_world_position);
}
Vector3 WorldFunctions::position(Entity entity) const {
    static detail::EngineFunction engine_{ "world", "position" };
    return engine_.call<Vector3>(detail::OfEntity{ entity });
}
void WorldFunctions::set_position(Entity entity, Vector3 position) const {
    static detail::EngineFunction engine_{ "world", "set_position" };
    return engine_.call<void>(detail::OfEntity{ entity }, position);
}
int detail::call_hook(EntityScript &script, std::string_view name, const EbValue *args, int count) {
    [[maybe_unused]] auto arg = [&](int i) -> const EbValue & { return i < count ? args[i] : nothing; };
    missing = false;
    if (name == "on_network_changed") script.on_network_changed(take<std::string_view>(arg(0)), take<Value>(arg(1)), take<Value>(arg(2)));
    else if (name == "start") script.start();
    else if (name == "update") script.update(take<double>(arg(0)));
    else if (name == "stop") script.stop();
    else if (name == "reload") script.reload();
    else if (name == "on_collision") script.on_collision(take<Entity>(arg(0)));
    else if (name == "on_trigger_enter") script.on_trigger_enter(take<Entity>(arg(0)));
    else if (name == "on_trigger_exit") script.on_trigger_exit(take<Entity>(arg(0)));
    else if (name == "on_animation_event") script.on_animation_event(take<std::string_view>(arg(0)));
    else if (name == "on_animation_end") script.on_animation_end(take<std::string_view>(arg(0)));
    else if (name == "on_timeline_event") script.on_timeline_event(take<std::string_view>(arg(0)));
    else if (name == "on_timeline_end") script.on_timeline_end();
    else if (name == "on_parked") script.on_parked();
    else if (name == "on_loaded") script.on_loaded();
    else if (name == "on_resumed") script.on_resumed();
    else if (name == "on_nav_arrived") script.on_nav_arrived();
    else if (name == "on_nav_failed") script.on_nav_failed();
    else if (name == "on_pressed") script.on_pressed();
    else if (name == "on_toggled") script.on_toggled(take<bool>(arg(0)));
    else if (name == "on_text_changed") script.on_text_changed(take<std::string_view>(arg(0)));
    else if (name == "on_text_submitted") script.on_text_submitted(take<std::string_view>(arg(0)));
    else if (name == "on_value_changed") script.on_value_changed(take<double>(arg(0)));
    else if (name == "on_mouse_entered") script.on_mouse_entered();
    else if (name == "on_mouse_exited") script.on_mouse_exited();
    else if (name == "on_selected") script.on_selected(take<int64_t>(arg(0)));
    else if (name == "on_sort") script.on_sort(take<int64_t>(arg(0)));
    else if (name == "on_view") script.on_view(take<int64_t>(arg(0)));
    else if (name == "on_map_clicked") script.on_map_clicked(take<int64_t>(arg(0)));
    else if (name == "on_tween_finished") script.on_tween_finished(take<double>(arg(0)));
    else if (name == "on_focus_entered") script.on_focus_entered();
    else if (name == "on_focus_exited") script.on_focus_exited();
    else return EB_CALL_MISSING;
    return std::exchange(missing, false) ? EB_CALL_MISSING : EB_CALL_OK;
}

} // namespace eb
