"""Exports Unreal Editor assets for import_unreal.py.

Runs INSIDE the Unreal Editor (Python Editor Script Plugin on), never in EndBullet:

    UnrealEditor-Cmd <Project>.uproject -ExecutePythonScript="export_from_unreal.py --out /path/export --pack Name --root /Game/Pack"

or paste it into the editor's Output Log (Cmd: Python) after setting sys.argv. Arguments:
    --out DIR     where the export goes (a new folder; never the pack's own)
    --pack NAME   name for the output (default: the last part of --root)
    --root PATH   the content folder to export, e.g. /Game/ModularMedieval (default /Game)
    --levels      also export the levels (.umap) found under --root: placed meshes, instances, lights
    --no-textures skip texture files (a re-run for layout only)
    --far-list F  text file of mesh asset paths (one per line): for each, a simpler copy (a lower level of detail the
                  editor has already made) is exported as meshes/<name>_far.fbx, and the manifest mesh gets "far": {...}
    --far-ratio R the simpler copy is the first level of detail with at most this share of the full mesh's vertices
                  (default 0.1), else the last one
    --skip-file F assets listed in F are not exported (some HDR/mask textures crash Unreal's PNG exporter)
    --current-file F  the asset being exported is written to F, so a restart loop can add a crasher to the skip file
Files that already exist are not exported again, so a stopped run can be resumed.

Writes DIR/manifest.json, DIR/meshes/*.fbx, DIR/textures/*.png. It only reads the project.
Written without an editor at hand: it asks Unreal for everything through documented
Python calls, and records what fails in manifest["warnings"] instead of stopping.
"""
import argparse
import json
import os
import sys

import unreal

warnings = []


def warn(msg):
    warnings.append(msg)
    unreal.log_warning("[export] " + msg)


def safe_name(asset_path):
    return asset_path.strip("/").replace("/", "__").replace(".", "_")


def get(obj, name, default=None):
    try:
        return obj.get_editor_property(name)
    except Exception:
        return default


SKIP = set()          # assets that crash Unreal's own exporter (an assertion a script cannot catch)
CURRENT_FILE = None   # a wrapper that restarts after a crash reads this to learn which asset was in progress


def export_object(obj, filename, exporter_cls=None):
    if os.path.exists(filename) and os.path.getsize(filename) > 0:
        return True       # written by an earlier run: resume
    key = obj.get_path_name().split(".")[0]
    if CURRENT_FILE:
        with open(CURRENT_FILE, "w") as f:
            f.write(key)
    if key in SKIP:
        return False
    task = unreal.AssetExportTask()
    task.object = obj
    task.filename = filename
    task.automated = True
    task.prompt = False
    task.replace_identical = True
    task.options = None
    if exporter_cls is not None:
        try:
            task.exporter = exporter_cls()
        except Exception:
            pass
    ok = unreal.Exporter.run_asset_export_task(task)
    return bool(ok) and os.path.exists(filename)


def vec(v):
    return [v.x, v.y, v.z]


def axes_of(t):
    """The three world-space images of the unit axes (Unreal units, scale included)."""
    return [vec(t.transform_direction(unreal.Vector(1, 0, 0))),
            vec(t.transform_direction(unreal.Vector(0, 1, 0))),
            vec(t.transform_direction(unreal.Vector(0, 0, 1)))]


def scaled_axes(t):
    s = t.scale3d
    r = t.rotation  # quaternion
    out = []
    for a in (unreal.Vector(s.x, 0, 0), unreal.Vector(0, s.y, 0), unreal.Vector(0, 0, s.z)):
        out.append(vec(r.rotate_vector(a)))
    return out


def xform(t):
    return {"pos": vec(t.translation), "axes": scaled_axes(t)}


class Exporter:
    def __init__(self, out, pack, root, do_textures):
        self.out, self.pack, self.root, self.do_textures = out, pack, root, do_textures
        self.meshes, self.materials, self.textures, self.levels = {}, {}, {}, []
        os.makedirs(os.path.join(out, "meshes"), exist_ok=True)
        os.makedirs(os.path.join(out, "textures"), exist_ok=True)

    # ---- textures
    def texture(self, tex):
        if tex is None:
            return None
        key = tex.get_path_name().split(".")[0]
        if key in self.textures:
            return key
        entry = {"asset": key, "file": None,
                 "srgb": bool(get(tex, "srgb", True)),
                 "compression": str(get(tex, "compression_settings", ""))}
        self.textures[key] = entry
        if self.do_textures:
            rel = "textures/" + safe_name(key) + ".png"
            ok = False
            try:
                ok = export_object(tex, os.path.join(self.out, rel), getattr(unreal, "TextureExporterPNG", None))
            except Exception as e:
                warn("texture %s: %s" % (key, e))
            if ok:
                entry["file"] = rel
            else:
                warn("texture %s did not export" % key)
        return key

    # ---- materials
    def material(self, mat, depth=0):
        if mat is None:
            return None
        key = mat.get_path_name().split(".")[0]
        if key in self.materials:
            return key
        entry = {"asset": key, "name": mat.get_name(), "parent": None, "textures": {}, "scalars": {},
                 "vectors": {}, "used_textures": [], "two_sided": False, "blend": "Opaque"}
        self.materials[key] = entry
        base = mat
        if isinstance(mat, unreal.MaterialInstance):
            parent = get(mat, "parent")
            if parent is not None and depth < 8:
                entry["parent"] = self.material(parent, depth + 1)
            for p in get(mat, "texture_parameter_values", []) or []:
                name = str(p.parameter_info.name)
                entry["textures"][name] = self.texture(p.parameter_value)
            for p in get(mat, "scalar_parameter_values", []) or []:
                entry["scalars"][str(p.parameter_info.name)] = p.parameter_value
            for p in get(mat, "vector_parameter_values", []) or []:
                c = p.parameter_value
                entry["vectors"][str(p.parameter_info.name)] = [c.r, c.g, c.b, c.a]
            # The base material's own flags apply unless the instance overrides them
            override = get(mat, "base_property_overrides")
            two = get(override, "override_two_sided", False) and get(override, "two_sided", False)
            entry["two_sided"] = bool(two)
            if get(override, "override_blend_mode", False):
                entry["blend"] = str(get(override, "blend_mode"))
        else:
            entry["two_sided"] = bool(get(mat, "two_sided", False))
            entry["blend"] = str(get(mat, "blend_mode", "Opaque"))
            try:
                mel = unreal.MaterialEditingLibrary
                for n in mel.get_texture_parameter_names(mat):
                    entry["textures"][str(n)] = self.texture(mel.get_material_default_texture_parameter_value(mat, n))
                for n in mel.get_scalar_parameter_names(mat):
                    entry["scalars"][str(n)] = mel.get_material_default_scalar_parameter_value(mat, n)
                for n in mel.get_vector_parameter_names(mat):
                    c = mel.get_material_default_vector_parameter_value(mat, n)
                    entry["vectors"][str(n)] = [c.r, c.g, c.b, c.a]
            except Exception as e:
                warn("material %s: parameters unreadable (%s)" % (key, e))
        try:
            for t in unreal.MaterialEditingLibrary.get_used_textures(base) or []:
                entry["used_textures"].append(self.texture(t))
        except Exception:
            pass
        return key

    # ---- meshes
    def mesh(self, sm):
        if sm is None:
            return None
        key = sm.get_path_name().split(".")[0]
        if key in self.meshes:
            return key
        rel = "meshes/" + safe_name(key) + ".fbx"
        entry = {"asset": key, "file": None, "materials": [], "lod_count": 1}
        self.meshes[key] = entry
        for slot in get(sm, "static_materials", []) or []:
            entry["materials"].append(self.material(get(slot, "material_interface")))
        try:
            entry["lod_count"] = sm.get_num_lods()
        except Exception:
            pass
        ok = False
        try:
            ok = export_object(sm, os.path.join(self.out, rel))
        except Exception as e:
            warn("mesh %s: %s" % (key, e))
        if ok:
            entry["file"] = rel
        else:
            warn("mesh %s did not export" % key)
        return key

    # ---- simpler copies (a lower level of detail as the main mesh of a temporary copy)
    def far(self, key, ratio):
        entry = self.meshes.get(key)
        if not entry or not entry.get("file"):
            return
        sub = unreal.get_editor_subsystem(unreal.StaticMeshEditorSubsystem)
        src = unreal.load_asset(key)
        n = sub.get_lod_count(src)
        if n < 2:
            warn("far %s: only one level of detail" % key)
            return
        full = max(1, sub.get_number_verts(src, 0))
        lod = n - 1
        for i in range(1, n):
            if sub.get_number_verts(src, i) <= full * ratio:
                lod = i
                break
        rel = "meshes/" + safe_name(key) + "_far.fbx"
        path = os.path.join(self.out, rel)
        if os.path.exists(path) and os.path.getsize(path) > 0:
            entry["far"] = {"file": rel, "lod": lod, "verts": sub.get_number_verts(src, lod), "full_verts": full}
            return
        temp = "/Game/_FarTemp/" + key.split("/")[-1]
        try:
            unreal.EditorAssetLibrary.delete_asset(temp)
            copy = unreal.EditorAssetLibrary.duplicate_asset(key, temp)
            sub.set_lod_from_static_mesh(copy, 0, src, lod, True)
            sub.remove_lods(copy)
            ok = export_object(copy, path)
        except Exception as e:
            warn("far %s: %s" % (key, e))
            ok = False
        finally:
            try:
                unreal.EditorAssetLibrary.delete_asset(temp)
            except Exception:
                pass
        if ok:
            entry["far"] = {"file": rel, "lod": lod, "verts": sub.get_number_verts(src, lod), "full_verts": full}

    # ---- levels
    def level(self, level_path):
        unreal.EditorLoadingAndSavingUtils.load_map(level_path)
        actors = unreal.EditorLevelLibrary.get_all_level_actors()
        out = {"asset": level_path, "name": level_path.split("/")[-1], "actors": [], "lights": [], "sublevels": []}
        for a in actors:
            label = a.get_actor_label()
            cls = a.get_class().get_name()
            # Level instances and packed level actors point at another level
            world_asset = None
            for prop in ("world_asset", "world_asset_ptr"):
                w = get(a, prop)
                if w:
                    world_asset = str(w.get_path_name() if hasattr(w, "get_path_name") else w).split(".")[0]
                    break
            if world_asset:
                d = xform(a.get_actor_transform())
                d["asset"] = world_asset
                out["sublevels"].append(d)
                continue
            if isinstance(a, unreal.DirectionalLight) or isinstance(a, unreal.PointLight) or isinstance(a, unreal.SpotLight):
                comp = a.get_component_by_class(unreal.LightComponent)
                c = get(comp, "light_color")
                kind = "Directional" if isinstance(a, unreal.DirectionalLight) else (
                    "Spot" if isinstance(a, unreal.SpotLight) else "Point")
                d = xform(a.get_actor_transform())
                d.update({"label": label, "type": kind, "color": [c.r, c.g, c.b] if c else [255, 255, 255],
                          "intensity": get(comp, "intensity", 1.0),
                          "radius": get(comp, "attenuation_radius", 1000.0)})
                out["lights"].append(d)
                continue
            comps = a.get_components_by_class(unreal.StaticMeshComponent) or []
            for comp in comps:
                sm = get(comp, "static_mesh")
                if sm is None:
                    continue
                if not get(comp, "visible", True) or get(comp, "hidden_in_game", False):
                    continue
                key = self.mesh(sm)
                d = {"label": label, "class": cls, "mesh": key, "component": comp.get_name()}
                t = comp.get_world_transform() if hasattr(comp, "get_world_transform") else a.get_actor_transform()
                d.update(xform(t))
                override = []
                for m in comp.get_materials() or []:
                    override.append(self.material(m) if m else None)
                d["materials"] = override
                if isinstance(comp, unreal.InstancedStaticMeshComponent):
                    n = comp.get_instance_count()
                    inst = []
                    for i in range(n):
                        it = comp.get_instance_transform(i, True)
                        inst.append(xform(it))
                    d["instances"] = inst
                out["actors"].append(d)
        return out


def main(argv):
    p = argparse.ArgumentParser()
    p.add_argument("--out", required=True)
    p.add_argument("--pack")
    p.add_argument("--root", default="/Game")
    p.add_argument("--levels", action="store_true")
    p.add_argument("--no-textures", action="store_true")
    p.add_argument("--far-list")
    p.add_argument("--far-only", action="store_true",
                   help="only make the simpler copies of --far-list and write manifest_far.json (the full manifest is not touched)")
    p.add_argument("--far-ratio", type=float, default=0.1)
    p.add_argument("--skip-file", help="text file of asset paths to skip (one per line or space separated)")
    p.add_argument("--current-file", help="file that gets the path of the asset being exported (for a restart loop)")
    args = p.parse_args(argv)
    global CURRENT_FILE
    CURRENT_FILE = args.current_file
    if args.skip_file and os.path.exists(args.skip_file):
        SKIP.update(open(args.skip_file).read().split())
    pack = args.pack or args.root.rstrip("/").split("/")[-1]
    ex = Exporter(args.out, pack, args.root, not args.no_textures)
    if args.far_only:
        for line in open(args.far_list).read().split():
            key = line.strip()
            e = ex.meshes.setdefault(key, {"asset": key, "file": "meshes/" + safe_name(key) + ".fbx", "materials": [], "lod_count": 1})
            if not os.path.exists(os.path.join(args.out, e["file"])):
                warn("far %s: its full mesh is not exported yet" % key)
                continue
            ex.far(key, args.far_ratio)
        far = {k: v["far"] for k, v in ex.meshes.items() if "far" in v}
        with open(os.path.join(args.out, "manifest_far.json"), "w") as f:
            json.dump({"version": 1, "far": far, "warnings": warnings}, f, indent=1)
        unreal.log("[export] %d simpler copies, %d warnings" % (len(far), len(warnings)))
        return
    registry = unreal.AssetRegistryHelpers.get_asset_registry()
    try:
        registry.scan_paths_synchronous([args.root], True)    # copied content is not known until scanned
    except Exception as e:
        warn("scan_paths_synchronous: %s" % e)
    assets = registry.get_assets_by_path(args.root, recursive=True)
    unreal.log("[export] registry sees %d assets" % len(assets))
    levels = []
    for ad in assets:
        cls = str(ad.asset_class_path.asset_name) if hasattr(ad, "asset_class_path") else str(ad.asset_class)
        path = str(ad.package_name)
        if cls == "StaticMesh":
            ex.mesh(unreal.load_asset(path))
        elif cls in ("Material", "MaterialInstanceConstant"):
            ex.material(unreal.load_asset(path))
        elif cls == "Texture2D":
            ex.texture(unreal.load_asset(path))
        elif cls == "World":
            levels.append(path)
    if args.far_list and os.path.exists(args.far_list):
        for line in open(args.far_list).read().split():
            ex.far(line.strip(), args.far_ratio)
    if args.levels:
        for lv in sorted(levels):
            try:
                ex.levels.append(ex.level(lv))
            except Exception as e:
                warn("level %s: %s" % (lv, e))
    manifest = {"version": 1, "pack": pack, "root": args.root, "meshes": list(ex.meshes.values()),
                "materials": list(ex.materials.values()), "textures": list(ex.textures.values()),
                "levels": ex.levels, "warnings": warnings}
    with open(os.path.join(args.out, "manifest.json"), "w") as f:
        json.dump(manifest, f, indent=1)
    unreal.log("[export] %d meshes, %d materials, %d textures, %d levels, %d warnings"
               % (len(ex.meshes), len(ex.materials), len(ex.textures), len(ex.levels), len(warnings)))


main(sys.argv[1:])
