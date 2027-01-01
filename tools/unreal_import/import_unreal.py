#!/usr/bin/env python3
"""Turns an export made by export_from_unreal.py into an EndBullet project's assets.

    python3 -I import_unreal.py EXPORT_DIR PROJECT_DIR [--pack NAME] [--min-scatter 24]

EXPORT_DIR  the folder export_from_unreal.py wrote (manifest.json, meshes/, textures/)
PROJECT_DIR an EndBullet project folder (has project.json or scenes/). Files go under
            assets/<pack>/ and scenes/<pack>_<level>.scene.

Needs only the Python standard library. Normal maps from Unreal point their green channel down: the
.mat gets "normal_directx": true (--flip-normals field, the default), or with
--flip-normals pixels the importer flips the PNGs itself (needs Pillow: pip install pillow). Nothing is written outside PROJECT_DIR.
"""
import argparse
import array
import hashlib
import json
import math
import os
import re
import shutil
import struct
import sys
import zlib

try:
    from PIL import Image, ImageOps  # optional
except Exception:  # pragma: no cover
    Image = None

CM = 0.01
SCATTER_MIN = 24
opts = None          # the command line (set in main)


# ---------- coordinates: Unreal (left-handed, Z up, cm) -> EndBullet (right-handed, Y up, m)
def swap(v):
    return [v[0], v[2], v[1]]


def convert_transform(t):
    """t: {"pos": [x,y,z] cm, "axes": [colX, colY, colZ]} (images of the local axes, scale included).
    Returns position, quaternion (x,y,z,w) and scale for the Y-up frame."""
    p = [c * CM for c in swap(t["pos"])]
    cols = [swap(a) for a in t["axes"]]
    axes = [cols[0], cols[2], cols[1]]       # local axis k of the new frame is the image of the old axis P(k)
    scale = [max(1e-6, math.sqrt(sum(c * c for c in a))) for a in axes]
    r = [[a[i] / s for a, s in zip(axes, scale)] for i in range(3)]   # rotation matrix, row i, column j
    det = (r[0][0] * (r[1][1] * r[2][2] - r[1][2] * r[2][1])
           - r[0][1] * (r[1][0] * r[2][2] - r[1][2] * r[2][0])
           + r[0][2] * (r[1][0] * r[2][1] - r[1][1] * r[2][0]))
    if det < 0:                               # mirrored: keep the turn proper, flip one scale
        scale[0] = -scale[0]
        for i in range(3):
            r[i][0] = -r[i][0]
    return p, matrix_to_quat(r), scale


def matrix_to_quat(m):
    t = m[0][0] + m[1][1] + m[2][2]
    if t > 0:
        s = math.sqrt(t + 1) * 2
        q = [(m[2][1] - m[1][2]) / s, (m[0][2] - m[2][0]) / s, (m[1][0] - m[0][1]) / s, 0.25 * s]
    elif m[0][0] > m[1][1] and m[0][0] > m[2][2]:
        s = math.sqrt(1 + m[0][0] - m[1][1] - m[2][2]) * 2
        q = [0.25 * s, (m[0][1] + m[1][0]) / s, (m[0][2] + m[2][0]) / s, (m[2][1] - m[1][2]) / s]
    elif m[1][1] > m[2][2]:
        s = math.sqrt(1 + m[1][1] - m[0][0] - m[2][2]) * 2
        q = [(m[0][1] + m[1][0]) / s, 0.25 * s, (m[1][2] + m[2][1]) / s, (m[0][2] - m[2][0]) / s]
    else:
        s = math.sqrt(1 + m[2][2] - m[0][0] - m[1][1]) * 2
        q = [(m[0][2] + m[2][0]) / s, (m[1][2] + m[2][1]) / s, 0.25 * s, (m[1][0] - m[0][1]) / s]
    n = math.sqrt(sum(c * c for c in q)) or 1
    return [c / n for c in q]


# ---------- textures
ROLES = [   # (role, words in the parameter or texture name), first match wins
    ("normal", ("normal", "nrm", "_n", "norm")),
    ("packed", ("orm", "arm", "mrao", "rma", "occlusionroughnessmetallic")),
    ("ignore", ("ocg", "curvature", "grunge", "masks", "mask", "packed")),   # packs' own mask layouts: not occlusion/roughness/metallic
    ("height", ("height", "displacement", "disp", "parallax")),
    ("emission", ("emissive", "emission", "glow")),
    ("roughness", ("roughness", "rough", "_r")),
    ("metallic", ("metallic", "metalness", "metal", "_m")),
    ("occlusion", ("occlusion", "ambientocclusion", "_ao", "_o")),
    ("opacity", ("opacity", "alpha")),
    ("albedo", ("basecolor", "base_color", "albedo", "diffuse", "color", "_bc", "_d", "_c")),
]


def role_of(text):
    snake = re.sub(r"([a-z0-9])([A-Z])", r"\1_\2", text).lower()
    tokens = [t for t in re.split(r"[^a-z0-9]+", snake) if t]
    joined = "".join(tokens)
    for role, words in ROLES:
        for w in words:
            if w.startswith("_"):
                if w[1:] in tokens:
                    return role
            elif len(w) <= 3:
                if w in tokens:
                    return role
            elif w in joined:
                return role
    return None


def texture_role(tex, param=None):
    comp = tex.get("compression", "")
    if "Normalmap" in comp:
        return "normal"
    if param:
        r = role_of(param)
        if r:
            return r
    return role_of(tex["asset"].split("/")[-1])


def flip_green(path):
    if Image is None:
        return False
    im = Image.open(path)
    keep = im.mode
    if im.mode not in ("RGB", "RGBA"):
        im = im.convert("RGBA")
    ch = list(im.split())
    ch[1] = ImageOps.invert(ch[1])
    out = Image.merge(im.mode, ch)
    out.save(path)
    return True


# ---------- project layout
class Project:
    def __init__(self, root, pack):
        self.root, self.pack = root, pack
        self.base = "assets/" + pack
        self.written = []

    def full(self, rel):
        p = os.path.join(self.root, rel)
        os.makedirs(os.path.dirname(p), exist_ok=True)
        return p

    def write_json(self, rel, doc):
        with open(self.full(rel), "w") as f:
            json.dump(doc, f, indent="\t")
            f.write("\n")
        self.written.append(rel)

    def copy(self, src, rel):
        shutil.copyfile(src, self.full(rel))
        self.written.append(rel)

    def meta(self, rel, kind, settings=None):
        guid = hashlib.md5((self.pack + rel).encode()).hexdigest()
        self.write_json(rel + ".meta", {"guid": guid, "type": kind, "settings": settings or {}})


def clean(name):
    return re.sub(r"[^A-Za-z0-9_.-]+", "_", name)


# ---------- materials
def effective(manifest_materials, key):
    """The material with its parents' parameters under its own."""
    chain, seen = [], set()
    while key and key in manifest_materials and key not in seen:
        seen.add(key)
        chain.append(manifest_materials[key])
        key = manifest_materials[key].get("parent")
    out = {"textures": {}, "scalars": {}, "vectors": {}, "two_sided": False, "blend": "Opaque", "used": []}
    for m in reversed(chain):
        out["textures"].update({k: v for k, v in m["textures"].items() if v})
        out["scalars"].update(m["scalars"])
        out["vectors"].update(m["vectors"])
        out["two_sided"] = out["two_sided"] or m.get("two_sided", False)
        if m.get("blend", "Opaque") not in ("Opaque", "BLEND_Opaque"):
            out["blend"] = m["blend"]
        out["used"] += [u for u in m.get("used_textures", []) if u]
    return out


def make_material(eff, tex_files, textures, notes, normal_field=True):
    mat = {}
    roles = {}
    for param, tkey in eff["textures"].items():
        tex = textures.get(tkey)
        if not tex or tkey not in tex_files:
            continue
        r = texture_role(tex, param)
        if r and r not in roles:
            roles[r] = tex_files[tkey]
    if not roles:    # no usable parameters: the textures the graph samples
        for tkey in eff["used"]:
            tex = textures.get(tkey)
            if not tex or tkey not in tex_files:
                continue
            r = texture_role(tex)
            if r and r not in roles:
                roles[r] = tex_files[tkey]
    if "albedo" in roles:
        mat["albedo_map"] = roles["albedo"]
    if "packed" in roles:
        mat["packed_map"] = roles["packed"]
    else:
        for r in ("roughness", "metallic", "occlusion"):
            if r in roles:
                mat[r + "_map"] = roles[r]
    if "normal" in roles:
        mat["normal_map"] = roles["normal"]
        if normal_field:
            mat["normal_directx"] = True        # Unreal's green points down
    if "height" in roles:
        mat["height_map"] = roles["height"]
    if "emission" in roles:
        mat["emission_map"] = roles["emission"]
        mat["emission"] = [255, 255, 255, 255]
        mat["emission_strength"] = 1
    if "packed" in roles or "metallic" in roles:
        mat["metallic"] = 1       # the maps are multiplied by the number: 1 leaves them as painted
    if "roughness" in roles or "packed" in roles:
        mat["roughness"] = 1
    for name, v in eff["scalars"].items():
        n = name.lower()
        if "roughness" in n and "roughness_map" not in mat and "packed_map" not in mat and 0 <= v <= 1:
            mat["roughness"] = v
        elif "metal" in n and "metallic_map" not in mat and "packed_map" not in mat and 0 <= v <= 1:
            mat["metallic"] = v
    for name, c in eff["vectors"].items():
        n = name.lower()
        if ("color" in n or "tint" in n) and "albedo_map" not in mat and not any(
                w in n for w in ("emissive", "specular")):
            mat["albedo"] = [round(max(0, min(1, x)) ** (1 / 2.2) * 255) for x in c[:3]] + [255]
            break
    blend = eff["blend"]
    if "Masked" in blend:
        mat["blend"] = "Cutout"
        mat["double_sided"] = True
    elif "Translucent" in blend:
        mat["blend"] = "Transparent"
    elif "Additive" in blend:
        mat["blend"] = "Additive"
    if eff["two_sided"]:
        mat["double_sided"] = True
    if not roles:
        notes.append("material has no textures that could be matched; it keeps the default look")
    return mat


# ---------- scene writing
def cut_name(name, limit=63):
    """The engine keeps 63 bytes of a name: cut at a whole character, keeping the end (the part that differs)."""
    b = name.encode("utf-8")
    if len(b) <= limit:
        return name
    return b[-limit:].decode("utf-8", "ignore")


class Scene:
    def __init__(self, cell_size=0):
        self.entities = []
        self.cell_size = cell_size

    def add(self, name, comps, parent=0):
        eid = len(self.entities) + 1
        c = {"Name": {"text": cut_name(name)}}
        c.update(comps)
        self.entities.append({"id": eid, "components": c, "parent": parent})
        return eid

    def save(self, proj, rel):
        proj.write_json(rel, {"format": 2, "entities": self.entities})


def tr(p, q, s):
    return {"Transform": {"position": [round(x, 4) for x in p], "rotation": [round(x, 6) for x in q],
                          "scale": [round(x, 4) for x in s]}}


def compose(parent, child):
    """Child transform t (Unreal units) inside a level instance at 'parent'. Both {"pos","axes"}.
    Returns a transform of the same shape."""
    pa = parent["axes"]
    pos = [parent["pos"][i] + sum(pa[j][i] * child["pos"][j] for j in range(3)) for i in range(3)]
    axes = [[sum(pa[j][i] * c[j] for j in range(3)) for i in range(3)] for c in child["axes"]]
    return {"pos": pos, "axes": axes}


def cell_of(x, z, size):
    return (int(math.floor(x / size)), int(math.floor(z / size)))


def write_scatter(proj, rel, items):
    data = b"ESCT" + struct.pack("<II", 1, len(items)) + b"".join(struct.pack("<5f", *i) for i in items)
    with open(proj.full(rel), "wb") as f:
        f.write(data)
    proj.written.append(rel)


def add_scatter(scene, proj, name, model, mat_path, items, stats, cull=300.0):
    """One Scatter for the items; with cells on, one per cell (each sits at its cell's centre)."""
    parts = {None: items}
    if scene.cell_size:
        parts = {}
        for it in items:
            parts.setdefault(cell_of(it[0], it[2], scene.cell_size), []).append(it)
    for cell, part in parts.items():
        rel = "scatter/%s_%s%s.scatter" % (proj.pack, clean(name), "" if cell is None else "_%d_%d" % cell)
        write_scatter(proj, rel, part)
        comps = {"Scatter": {"model": model["path"], "material": mat_path, "data": rel, "cull_distance": cull}}
        if opts.scatter_cards:
            comps["Scatter"]["card_distance"] = opts.scatter_cards     # far away: flat pictures that turn to the camera
        if cell is not None:
            c = scene.cell_size
            comps.update(tr([(cell[0] + 0.5) * c, 0, (cell[1] + 0.5) * c], [0, 0, 0, 1], [1, 1, 1]))
        scene.add(name, comps)
        stats["scatter"] += 1
    stats["scatter_instances"] += len(items)


def model_comp(model, mat_path):
    m = {"path": model["path"], "material": mat_path}
    if opts.draw_distance:
        m["draw_distance"] = opts.draw_distance
    return m


def scatter_item(t):
    p, q, s = convert_transform(t)
    cols = [swap(x) for x in t["axes"]]
    return (p[0], p[1], p[2], math.atan2(-cols[0][2], cols[0][0]), sum(abs(x) for x in s) / 3)


def build_level(level, levels_by_asset, scene, models, mat_files, proj, min_scatter, stats, depth=0, offset=None, prefix="", repeats=0):
    def place(t):
        return compose(offset, t) if offset else t

    actors = level["actors"]
    if repeats:
        # The same model with the same materials placed many times: one Scatter, not an entity each
        # (cheaper to draw; no collision, only turned around up, one size).
        groups = {}
        for a in actors:
            if a.get("instances") is None and a["mesh"] in models:
                groups.setdefault((a["mesh"], tuple(m or "" for m in a.get("materials", []))), []).append(a)
        taken = set()
        for (mesh, mats), group in groups.items():
            if len(group) < repeats:
                continue
            model = models[mesh]
            mat_path = mat_files.get(mats[0], "") if len(mats) == 1 and len(model["materials"]) == 1 and mats[0] else ""
            add_scatter(scene, proj, prefix + level["name"] + "_" + mesh.split("/")[-1], model, mat_path,
                        [scatter_item(place(a)) for a in group], stats, opts.scatter_cull)
            stats["repeats_to_scatter"] += len(group)
            taken.update(id(a) for a in group)
        actors = [a for a in actors if id(a) not in taken]

    for a in actors:
        model = models.get(a["mesh"])
        if not model:
            stats["skipped"] += 1
            continue
        mat_path = ""
        if a.get("materials") and len(model["materials"]) == 1 and a["materials"][0] in mat_files:
            mat_path = mat_files[a["materials"][0]]
        name = prefix + (a["label"] or a["mesh"].split("/")[-1])
        insts = a.get("instances")
        if insts is not None:
            if len(insts) >= min_scatter:
                items = [scatter_item(place(it)) for it in insts]
                tilted = 0
                for it in insts:
                    up = swap(place(it)["axes"][2])                      # Unreal's local up, in the new frame
                    if abs(up[0]) + abs(up[2]) > 0.2 * abs(up[1]):
                        tilted += 1
                add_scatter(scene, proj, name, model, mat_path, items, stats, opts.scatter_cull)
                stats["tilted"] += tilted
                continue
            for i, it in enumerate(insts):
                p, q, s = convert_transform(place(it))
                scene.add("%s %d" % (name, i), dict(tr(p, q, s), Model=model_comp(model, mat_path)))
                stats["entities"] += 1
            continue
        p, q, s = convert_transform(place(a))
        scene.add(name, dict(tr(p, q, s), Model=model_comp(model, mat_path)))
        stats["entities"] += 1
    for lt in level.get("lights", []):
        p, q, s = convert_transform(place(lt))
        light = {"type": lt["type"], "color": [round(c) for c in lt["color"]] + [255]}
        if lt["type"] == "Directional":
            light["intensity"] = 1.1
        else:
            light["intensity"] = 1.0
            light["range"] = round(lt.get("radius", 1000) * CM, 2)
        scene.add(prefix + (lt.get("label") or lt["type"]), dict(tr(p, q, [1, 1, 1]), Light=light))
        stats["lights"] += 1
    for sub in level.get("sublevels", []):
        target = levels_by_asset.get(sub["asset"])
        if not target or depth >= 4:
            stats["missing_sublevels"] += 1
            continue
        build_level(target, levels_by_asset, scene, models, mat_files, proj, min_scatter, stats,
                    depth + 1, place(sub), prefix + target["name"] + "/", repeats)


def cut_into_cells(scene, proj, rel_scene, size, stats):
    """Moves every model and Scatter of the scene into cell files (c<col>_<row>.scene, column = x / size, row = z / size)
    and adds a WorldCells entity that loads the ones near the camera. Camera, lights and sky stay in the scene."""
    folder = "world/" + os.path.splitext(os.path.basename(rel_scene))[0]
    keep, cells = [], {}
    for e in scene.entities:
        c = e["components"]
        if "Model" in c or "Scatter" in c:
            x, z = c["Transform"]["position"][0], c["Transform"]["position"][2]
            cells.setdefault(cell_of(x, z, size), []).append(e)
        else:
            keep.append(e)
    for (col, row), ents in cells.items():
        doc = []
        for i, e in enumerate(ents):
            doc.append({"id": i + 1, "components": e["components"], "parent": 0})
        proj.write_json("%s/c%d_%d.scene" % (folder, col, row), {"format": 2, "entities": doc})
    scene.entities = []
    for e in keep:
        e["id"] = len(scene.entities) + 1
        scene.entities.append(e)
    scene.add("World cells", {"WorldCells": {"folder": folder, "cell_size": size, "load_radius": 2, "keep_radius": 3,
                                             "axis": "XZ", "follow": "", "keep_changes": False}})
    stats["cells"] += len(cells)


# ---------- model sizes (to lay the catalog out)
def fbx_bounds(path):
    """(min, max) of every vertex of a binary FBX in metres, in the engine's frame (Y up), or None.
    Reads only the node tree and the 'Vertices' arrays. UE writes centimetres, Z up, right handed."""
    try:
        with open(path, "rb") as f:
            data = f.read()
    except OSError:
        return None
    if data[:20] != b"Kaydara FBX Binary  ":
        return None
    version = struct.unpack_from("<I", data, 23)[0]
    wide = version >= 7500
    hdr = 25 if wide else 13
    lo, hi = [1e30] * 3, [-1e30] * 3
    found = [False]

    def read_props(pos, count):
        props = []
        for _ in range(count):
            t = chr(data[pos]); pos += 1
            if t in "dfilb":
                n, enc, clen = struct.unpack_from("<III", data, pos); pos += 12
                raw = data[pos:pos + clen]; pos += clen
                props.append((t, n, enc, raw))
            elif t in "SR":
                n = struct.unpack_from("<I", data, pos)[0]; pos += 4 + n
                props.append((t,))
            else:
                pos += {"Y": 2, "C": 1, "I": 4, "F": 4, "D": 8, "L": 8}[t]
                props.append((t,))
        return pos, props

    def walk(pos, end, in_geometry):
        while pos < end:
            if wide:
                node_end, nprops, plen, nlen = struct.unpack_from("<QQQB", data, pos)
            else:
                node_end, nprops, plen, nlen = struct.unpack_from("<IIIB", data, pos)
            if node_end == 0:
                return
            name = data[pos + hdr:pos + hdr + nlen]
            body = pos + hdr + nlen
            if name == b"Vertices" and in_geometry:
                _, props = read_props(body, nprops)
                t, n, enc, raw = props[0]
                if t == "d":
                    buf = zlib.decompress(raw) if enc else raw
                    vals = array.array("d")
                    vals.frombytes(buf)
                    for k in range(3):
                        part = vals[k::3]
                        if len(part):
                            lo[k] = min(lo[k], min(part))
                            hi[k] = max(hi[k], max(part))
                    found[0] = True
            elif body + plen < node_end:
                walk(body + plen, node_end, in_geometry or name == b"Geometry")
            pos = node_end

    try:
        walk(27, len(data), False)
    except (struct.error, zlib.error, KeyError, IndexError):
        return None
    if not found[0]:
        return None
    # file frame (x, y, z) cm, Z up -> engine (x, z, -y) m
    return ([lo[0] * CM, lo[2] * CM, -hi[1] * CM], [hi[0] * CM, hi[2] * CM, -lo[1] * CM])


LARGE = 40.0       # metres: a model with a side longer than this goes to the "large" catalog (mountains, sky domes, whole buildings)


def make_catalog(proj, models, spacing):
    """Scenes with every model in rows, in name order, each named after its asset: to look through a pack and pick
    pieces (copy them into your own scene). Models are laid out by their real size; the ones longer than
    LARGE metres go into a second scene of their own, so mountains and sky domes are not among the props."""
    sized = []
    for asset, m in models.items():
        bb = fbx_bounds(os.path.join(proj.root, m["path"]))
        sized.append((asset, m, bb))
    groups = {"": [], "_large": []}
    for item in sized:
        bb = item[2]
        big = bb and max(bb[1][0] - bb[0][0], bb[1][1] - bb[0][1], bb[1][2] - bb[0][2]) > LARGE
        groups["_large" if big else ""].append(item)
    for suffix, items in groups.items():
        if not items and suffix:
            continue
        scene = Scene()
        scene.add("Camera", dict(tr([0, 15, 40], [0, 0, 0, 1], [1, 1, 1]), Camera={"fov": 60, "main": True}))
        scene.add("Sun", dict(tr([0, 10, 0], [-0.408218, 0.23457, 0.109382, 0.875426], [1, 1, 1]),
                              Light={"type": "Directional", "intensity": 1.1}))
        scene.add("Sky", dict(tr([0, 0, 0], [0, 0, 0, 1], [1, 1, 1]), Sky={"mode": "Gradient", "light": 0.35}))
        gap = spacing if not suffix else max(spacing, 20.0)
        widths = [max(0.1, it[2][1][0] - it[2][0][0]) if it[2] else spacing for it in items]
        row_width = max(60.0, spacing * 30) if not suffix else max(600.0, 3 * max(widths or [0]))
        x = z = row_depth = 0.0
        for asset, m, bb in sorted(items, key=lambda it: it[0].split("/")[-1].lower()):
            if bb:
                (x0, y0, z0), (x1, y1, z1) = bb
                w, d = max(x1 - x0, 0.1), max(z1 - z0, 0.1)
                if x > 0 and x + w > row_width:
                    x, z, row_depth = 0.0, z + row_depth + gap, 0.0
                pos = [x - x0, 0, z - z0]
                x += w + gap
                row_depth = max(row_depth, d)
            else:                                  # size unknown: a fixed cell
                if x > 0 and x + spacing > row_width:
                    x, z, row_depth = 0.0, z + row_depth + gap, 0.0
                pos = [x, 0, z]
                x += spacing
                row_depth = max(row_depth, spacing)
            scene.add(asset.split("/")[-1], dict(tr(pos, [0, 0, 0, 1], [1, 1, 1]), Model={"path": m["path"], "material": ""}))
        scene.save(proj, "scenes/%s_catalog%s.scene" % (proj.pack, suffix))


def cut_into_cells(scene, proj, rel_scene, size, stats):
    """Moves every model and Scatter of the scene into cell files (c<col>_<row>.scene, column = x / size, row = z / size)
    and adds a WorldCells entity that loads the ones near the camera. Camera, lights and sky stay in the scene."""
    folder = "world/" + os.path.splitext(os.path.basename(rel_scene))[0]
    keep, cells = [], {}
    for e in scene.entities:
        c = e["components"]
        if "Model" in c or "Scatter" in c:
            x, z = c["Transform"]["position"][0], c["Transform"]["position"][2]
            cells.setdefault(cell_of(x, z, size), []).append(e)
        else:
            keep.append(e)
    for (col, row), ents in cells.items():
        doc = []
        for i, e in enumerate(ents):
            doc.append({"id": i + 1, "components": e["components"], "parent": 0})
        proj.write_json("%s/c%d_%d.scene" % (folder, col, row), {"format": 2, "entities": doc})
    scene.entities = []
    for e in keep:
        e["id"] = len(scene.entities) + 1
        scene.entities.append(e)
    scene.add("World cells", {"WorldCells": {"folder": folder, "cell_size": size, "load_radius": 2, "keep_radius": 3,
                                             "axis": "XZ", "follow": "", "keep_changes": False}})
    stats["cells"] += len(cells)


# ---------- model sizes (to lay the catalog out)
def fbx_bounds(path):
    """(min, max) of every vertex of a binary FBX in metres, in the engine's frame (Y up), or None.
    Reads only the node tree and the 'Vertices' arrays. UE writes centimetres, Z up, right handed."""
    try:
        with open(path, "rb") as f:
            data = f.read()
    except OSError:
        return None
    if data[:20] != b"Kaydara FBX Binary  ":
        return None
    version = struct.unpack_from("<I", data, 23)[0]
    wide = version >= 7500
    hdr = 25 if wide else 13
    lo, hi = [1e30] * 3, [-1e30] * 3
    found = [False]

    def read_props(pos, count):
        props = []
        for _ in range(count):
            t = chr(data[pos]); pos += 1
            if t in "dfilb":
                n, enc, clen = struct.unpack_from("<III", data, pos); pos += 12
                raw = data[pos:pos + clen]; pos += clen
                props.append((t, n, enc, raw))
            elif t in "SR":
                n = struct.unpack_from("<I", data, pos)[0]; pos += 4 + n
                props.append((t,))
            else:
                pos += {"Y": 2, "C": 1, "I": 4, "F": 4, "D": 8, "L": 8}[t]
                props.append((t,))
        return pos, props

    def walk(pos, end, in_geometry):
        while pos < end:
            if wide:
                node_end, nprops, plen, nlen = struct.unpack_from("<QQQB", data, pos)
            else:
                node_end, nprops, plen, nlen = struct.unpack_from("<IIIB", data, pos)
            if node_end == 0:
                return
            name = data[pos + hdr:pos + hdr + nlen]
            body = pos + hdr + nlen
            if name == b"Vertices" and in_geometry:
                _, props = read_props(body, nprops)
                t, n, enc, raw = props[0]
                if t == "d":
                    buf = zlib.decompress(raw) if enc else raw
                    vals = array.array("d")
                    vals.frombytes(buf)
                    for k in range(3):
                        part = vals[k::3]
                        if len(part):
                            lo[k] = min(lo[k], min(part))
                            hi[k] = max(hi[k], max(part))
                    found[0] = True
            elif body + plen < node_end:
                walk(body + plen, node_end, in_geometry or name == b"Geometry")
            pos = node_end

    try:
        walk(27, len(data), False)
    except (struct.error, zlib.error, KeyError, IndexError):
        return None
    if not found[0]:
        return None
    # file frame (x, y, z) cm, Z up -> engine (x, z, -y) m
    return ([lo[0] * CM, lo[2] * CM, -hi[1] * CM], [hi[0] * CM, hi[2] * CM, -lo[1] * CM])


def make_catalog(proj, models, spacing):
    """A scene with every model in a grid, in name order, each named after its asset: to look through a pack
    and pick pieces (copy them into your own scene)."""
    scene = Scene()
    scene.add("Camera", dict(tr([0, 15, 40], [0, 0, 0, 1], [1, 1, 1]), Camera={"fov": 60, "main": True}))
    scene.add("Sun", dict(tr([0, 10, 0], [-0.408218, 0.23457, 0.109382, 0.875426], [1, 1, 1]),
                          Light={"type": "Directional", "intensity": 1.1}))
    scene.add("Sky", dict(tr([0, 0, 0], [0, 0, 0, 1], [1, 1, 1]), Sky={"mode": "Gradient", "light": 0.35}))
    items = sorted(models.items(), key=lambda kv: kv[0].split("/")[-1].lower())
    row_width = max(60.0, spacing * 30)          # metres: a row ends when the next model would pass this
    x = z = row_depth = 0.0
    for asset, m in items:
        bb = fbx_bounds(os.path.join(proj.root, m["path"]))
        if bb:
            (x0, y0, z0), (x1, y1, z1) = bb
            w, d = max(x1 - x0, 0.1), max(z1 - z0, 0.1)
            if x > 0 and x + w > row_width:
                x, z, row_depth = 0.0, z + row_depth + spacing, 0.0
            pos = [x - x0, 0, z - z0]
            x += w + spacing
            row_depth = max(row_depth, d)
            m["size"] = [x1 - x0, y1 - y0, z1 - z0]
        else:                                     # size unknown: a fixed cell
            if x > 0 and x + spacing > row_width:
                x, z, row_depth = 0.0, z + row_depth + spacing, 0.0
            pos = [x, 0, z]
            x += spacing
            row_depth = max(row_depth, spacing)
        scene.add(asset.split("/")[-1], dict(tr(pos, [0, 0, 0, 1], [1, 1, 1]), Model={"path": m["path"], "material": ""}))
    scene.save(proj, "scenes/%s_catalog.scene" % proj.pack)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("export_dir")
    ap.add_argument("project_dir")
    ap.add_argument("--pack")
    ap.add_argument("--flip-normals", choices=("field", "pixels"), default="field",
                    help="field: mark the .mat 'normal_directx' (the engine flips; needs a build that has it). "
                         "pixels: flip the green channel of the PNGs here (needs Pillow)")
    ap.add_argument("--scatter-repeats", type=int, default=0, metavar="N",
                    help="a model placed N or more times in a level becomes one Scatter (much cheaper to draw, "
                         "but no collision and no tilt). 0 = off")
    ap.add_argument("--cells", type=float, default=0, metavar="METRES",
                    help="cut each level into a grid of cell files this big, streamed by a WorldCells component "
                         "(a town of tens of thousands of objects then only loads what is near the camera; 64 is a good start)")
    ap.add_argument("--draw-distance", type=float, default=0, metavar="M", help="models further than this are not drawn (0: no limit)")
    ap.add_argument("--scatter-cull", type=float, default=300, metavar="M", help="Scatter copies further than this are not drawn")
    ap.add_argument("--scatter-cards", type=float, default=0, metavar="M",
                    help="Scatter copies further than this are drawn as flat pictures of the model (much cheaper; 60-100 is typical)")
    ap.add_argument("--texture-max-size", type=int, default=0, metavar="PX",
                    help="write a .meta that caps every imported texture at this size (512, 1024, 2048...)")
    ap.add_argument("--levels", action="store_true",
                    help="also build scenes from the exported levels (off by default: the assets are imported, "
                         "plus a catalog scene that lays every model out to browse)")
    ap.add_argument("--catalog-spacing", type=float, default=3, metavar="M", help="gap between models in the catalog scene (they are laid out by their real size)")
    ap.add_argument("--min-scatter", type=int, default=SCATTER_MIN,
                    help="instance lists at least this long become a Scatter, not one entity each")
    a = ap.parse_args()
    global opts
    opts = a
    with open(os.path.join(a.export_dir, "manifest.json")) as f:
        man = json.load(f)
    if man.get("version") != 1:
        sys.exit("manifest version %r is not supported" % man.get("version"))
    pack = clean(a.pack or man["pack"])
    proj = Project(a.project_dir, pack)
    stats = dict(meshes=0, textures=0, materials=0, normals_flipped=0, normals_not_flipped=0,
                 entities=0, scatter=0, scatter_instances=0, tilted=0, lights=0, skipped=0,
                 missing_sublevels=0, missing_files=0, repeats_to_scatter=0, cells=0)
    # textures
    textures = {t["asset"]: t for t in man["textures"]}
    tex_files = {}
    for t in man["textures"]:
        if not t.get("file"):
            continue
        src = os.path.join(a.export_dir, t["file"])
        if not os.path.exists(src):
            stats["missing_files"] += 1
            continue
        rel = "%s/textures/%s.png" % (proj.base, clean(t["asset"].split("/")[-1]))
        n = 2
        while rel in proj.written:
            rel = "%s/textures/%s_%d.png" % (proj.base, clean(t["asset"].split("/")[-1]), n)
            n += 1
        proj.copy(src, rel)
        if a.flip_normals == "pixels" and "Normalmap" in t.get("compression", ""):
            if flip_green(proj.full(rel)):
                stats["normals_flipped"] += 1
            else:
                stats["normals_not_flipped"] += 1
        if a.texture_max_size:
            proj.meta(rel, "texture", {"max_size": a.texture_max_size})
        tex_files[t["asset"]] = rel
        stats["textures"] += 1
    # materials
    by_asset = {m["asset"]: m for m in man["materials"]}
    mat_files, notes = {}, {}
    for key, m in by_asset.items():
        n = []
        doc = make_material(effective(by_asset, key), tex_files, textures, n, a.flip_normals == "field")
        rel = "%s/materials/%s.mat" % (proj.base, clean(m["name"]))
        k = 2
        while rel in proj.written:
            rel = "%s/materials/%s_%d.mat" % (proj.base, clean(m["name"]), k)
            k += 1
        proj.write_json(rel, doc)
        mat_files[key] = rel
        if n:
            notes[m["name"]] = n
        stats["materials"] += 1
    # meshes: copy the file and give each slot its material in the .meta
    models = {}
    for m in man["meshes"]:
        if not m.get("file"):
            continue
        src = os.path.join(a.export_dir, m["file"])
        if not os.path.exists(src):
            stats["missing_files"] += 1
            continue
        rel = "%s/models/%s.fbx" % (proj.base, clean(m["asset"].split("/")[-1]))
        k = 2
        while rel in proj.written:
            rel = "%s/models/%s_%d.fbx" % (proj.base, clean(m["asset"].split("/")[-1]), k)
            k += 1
        proj.copy(src, rel)
        slots = [{"material": "", "texture": ""}] + [{"material": mat_files.get(x, ""), "texture": ""} for x in m["materials"]]   # slot 0 is the engine's default; the file's first material is slot 1
        proj.meta(rel, "model", {"slots": slots} if len(slots) > 1 else {})
        models[m["asset"]] = dict(m, path=rel)
        stats["meshes"] += 1
    # levels
    levels = man["levels"] if a.levels else []
    levels_by_asset = {l["asset"]: l for l in levels}
    best = (0, "")
    referenced = {s["asset"] for l in levels for s in l.get("sublevels", [])}
    make_catalog(proj, models, a.catalog_spacing)
    for lv in levels:
        if lv["asset"] in referenced and len(levels) > 1 and not lv["actors"] and not lv["sublevels"]:
            continue
        scene = Scene(a.cells)
        scene.add("Camera", dict(tr([0, 10, 20], [0, 0, 0, 1], [1, 1, 1]), Camera={"fov": 60, "main": True}))
        if not any(l["type"] == "Directional" for l in lv.get("lights", [])):
            scene.add("Sun", dict(tr([0, 10, 0], [-0.408218, 0.23457, 0.109382, 0.875426], [1, 1, 1]),
                                  Light={"type": "Directional", "intensity": 1.1}))
        scene.add("Sky", dict(tr([0, 0, 0], [0, 0, 0, 1], [1, 1, 1]), Sky={"mode": "Gradient", "light": 0.35}))
        build_level(lv, levels_by_asset, scene, models, mat_files, proj, a.min_scatter, stats, repeats=a.scatter_repeats)
        rel_scene = "scenes/%s_%s.scene" % (pack, clean(lv["name"]))
        if a.cells:
            cut_into_cells(scene, proj, rel_scene, a.cells, stats)
        scene.save(proj, rel_scene)
        if len(scene.entities) > best[0]:
            best = (len(scene.entities), rel_scene)
    pj = os.path.join(a.project_dir, "project.json")
    if not os.path.exists(pj):           # so the editor can open the folder; the biggest level opens first
        proj.write_json("project.json", {"format": 1, "name": pack, "version": "0.1.0", "main_terrain": "",
                                         "main_scene": best[1] or "scenes/%s_catalog.scene" % pack})
    print("Imported '%s' into %s" % (pack, a.project_dir))
    for k, v in stats.items():
        if v:
            print("  %-22s %d" % (k.replace("_", " "), v))
    if stats["normals_not_flipped"]:
        print("  Pillow is missing, so %d normal maps still have Unreal's green direction. "
              "Run: pip install pillow, then import again." % stats["normals_not_flipped"])
    if stats["tilted"]:
        print("  %d scattered instances are tilted; a Scatter only turns around the up axis, "
              "so they stand upright." % stats["tilted"])
    for name, n in sorted(notes.items())[:20]:
        print("  note: %s: %s" % (name, "; ".join(n)))
    for w in man.get("warnings", [])[:20]:
        print("  export warning: " + w)


if __name__ == "__main__":
    main()
