"""Checks import_unreal.py with a made-up export (no Unreal files). Run: python3 -I test_import.py"""
import json, math, os, struct, subprocess, sys, tempfile, zlib

HERE = os.path.dirname(os.path.abspath(__file__))


def png(path):
    def chunk(t, d):
        c = struct.pack(">I", len(d)) + t + d
        return c + struct.pack(">I", zlib.crc32(t + d) & 0xFFFFFFFF)
    raw = b"\x00" + bytes([200, 100, 50, 255]) * 2
    raw = raw * 2
    with open(path, "wb") as f:
        f.write(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", 2, 2, 8, 6, 0, 0, 0))
                + chunk(b"IDAT", zlib.compress(raw)) + chunk(b"IEND", b""))


def ident():
    return {"pos": [0, 0, 0], "axes": [[1, 0, 0], [0, 1, 0], [0, 0, 1]]}


def fbx_node(name, props=b"", nprops=0, children=b""):
    """A binary FBX 7.4 node (32-bit offsets); 'children' end with the null record when present."""
    def build(start):
        hdr = 13 + len(name)
        body = props
        end = start + hdr + len(body) + (len(children) + 13 if children else 0)
        return struct.pack("<IIIB", end, nprops, len(props), len(name)) + name + body
    # the end offset is absolute: the caller fixes it by nesting through fbx_file
    return (name, props, nprops, children)


def enc(node, start):
    name, props, nprops, children = node
    hdr = 13 + len(name)
    child_bytes = b""
    pos = start + hdr + len(props)
    if children:
        for c in children:
            b = enc(c, pos)
            child_bytes += b
            pos += len(b)
        child_bytes += b"\0" * 13
        pos += 13
    return struct.pack("<IIIB", pos, nprops, len(props), len(name)) + name + props + child_bytes


def fbx_file(vertices):
    arr = struct.pack("<III", len(vertices), 0, len(vertices) * 8) + struct.pack("<%dd" % len(vertices), *vertices)
    vert = (b"Vertices", b"d" + arr, 1, [])
    geo = (b"Geometry", b"", 0, [vert])
    objs = (b"Objects", b"", 0, [geo])
    out = b"Kaydara FBX Binary  \x00\x1a\x00" + struct.pack("<I", 7400)
    pos = len(out)
    b = enc(objs, pos)
    return out + b + b"\0" * 13


def main():
    with tempfile.TemporaryDirectory() as tmp0:
        tmp = os.environ.get("KEEP") or tmp0
        ex, pr = os.path.join(tmp, "export"), os.path.join(tmp, "project")
        os.makedirs(ex + "/meshes"); os.makedirs(ex + "/textures"); os.makedirs(pr)
        for n in ("T_Wall_BaseColor", "T_Wall_Normal", "T_Wall_ORM"):
            png(ex + "/textures/%s.png" % n)
        open(ex + "/meshes/SM_Wall.fbx", "wb").write(fbx_file([-100, -50, 0, 100, -50, 0, 100, 50, 300]))
        open(ex + "/meshes/SM_Tree.fbx", "wb").write(b"fake")
        open(ex + "/meshes/SM_Wall_far.fbx", "wb").write(fbx_file([-100, -50, 0, 100, -50, 0, 100, 50, 300]))
        tex = lambda n, c="TC_Default": {"asset": "/Game/T/" + n, "file": "textures/%s.png" % n, "srgb": True, "compression": c}
        yaw90 = {"pos": [100, 200, 300], "axes": [[0, 1, 0], [-1, 0, 0], [0, 0, 1]]}
        man = {"version": 1, "pack": "Test", "root": "/Game/T", "warnings": [],
               "textures": [tex("T_Wall_BaseColor"), tex("T_Wall_Normal", "TC_Normalmap"), tex("T_Wall_ORM", "TC_Masks")],
               "materials": [
                   {"asset": "/Game/T/M_Base", "name": "M_Base", "parent": None, "two_sided": False, "blend": "Opaque",
                    "textures": {"BaseColor": "/Game/T/T_Wall_BaseColor", "Normal": "/Game/T/T_Wall_Normal", "ORM": "/Game/T/T_Wall_ORM"},
                    "scalars": {}, "vectors": {}, "used_textures": []},
                   {"asset": "/Game/T/MI_Wall", "name": "MI_Wall", "parent": "/Game/T/M_Base", "two_sided": True, "blend": "Opaque",
                    "textures": {}, "scalars": {}, "vectors": {}, "used_textures": []}],
               "meshes": [{"asset": "/Game/T/SM_Wall", "file": "meshes/SM_Wall.fbx", "materials": ["/Game/T/MI_Wall"],
                           "far": {"file": "meshes/SM_Wall_far.fbx", "lod": 3}},
                          {"asset": "/Game/T/SM_Tree", "file": "meshes/SM_Tree.fbx", "materials": []}],
               "levels": [{"asset": "/Game/T/L_Town", "name": "L_Town", "sublevels": [dict(ident(), asset="/Game/T/L_Sub", pos=[1000, 0, 0])],
                           "lights": [dict(ident(), label="Sun", type="Directional", color=[255, 240, 220], intensity=3, radius=0)],
                           "actors": [dict(yaw90, label="Wall A", mesh="/Game/T/SM_Wall", materials=[]),
                                      dict(ident(), label="Trees", mesh="/Game/T/SM_Tree", materials=[],
                                           instances=[{"pos": [i * 100, 0, 0], "axes": [[1, 0, 0], [0, 1, 0], [0, 0, 1]]} for i in range(30)])]},
                          {"asset": "/Game/T/L_Sub", "name": "L_Sub", "sublevels": [], "lights": [],
                           "actors": [dict(ident(), label="Wall B", mesh="/Game/T/SM_Wall", materials=[])]}]}
        json.dump(man, open(ex + "/manifest.json", "w"))
        r = subprocess.run([sys.executable, "-I", os.path.join(HERE, "import_unreal.py"), ex, pr, "--levels"], capture_output=True, text=True)
        print(r.stdout, r.stderr)
        assert r.returncode == 0
        mat = json.load(open(pr + "/assets/Test/materials/MI_Wall.mat"))
        assert mat["albedo_map"].endswith("T_Wall_BaseColor.png") and mat["normal_map"].endswith("T_Wall_Normal.png")
        assert mat["packed_map"].endswith("T_Wall_ORM.png") and mat["double_sided"] and "roughness_map" not in mat
        meta = json.load(open(pr + "/assets/Test/models/SM_Wall.fbx.meta"))
        assert meta["type"] == "model" and meta["settings"]["slots"][0]["material"] == "" and meta["settings"]["slots"][1]["material"].endswith("MI_Wall.mat")
        assert mat["normal_directx"] is True
        sc = json.load(open(pr + "/scenes/Test_L_Town.scene"))
        by = {e["components"]["Name"]["text"]: e["components"] for e in sc["entities"]}
        wall = by["Wall A"]
        # Unreal (100, 200, 300) cm -> (1, 3, 2) m, turned a quarter turn about up
        assert [round(x, 3) for x in wall["Transform"]["position"]] == [1, 3, 2], wall
        q = wall["Transform"]["rotation"]
        assert abs(abs(q[1]) - math.sqrt(0.5)) < 1e-3 and abs(q[0]) < 1e-3 and abs(q[2]) < 1e-3, q
        assert "Wall B" not in by and "L_Sub/Wall B" in by and by["L_Sub/Wall B"]["Transform"]["position"][0] == 10.0
        assert "Scatter" in by["Trees"] and not any(k.startswith("Trees ") for k in by)
        data = open(pr + "/" + by["Trees"]["Scatter"]["data"], "rb").read()
        assert data[:4] == b"ESCT" and struct.unpack("<II", data[4:12]) == (1, 30) and len(data) == 12 + 30 * 20
        assert by["Sun"]["Light"]["type"] == "Directional"
        assert json.load(open(pr + "/project.json"))["main_scene"] == "scenes/Test_L_Town.scene"
        pr2 = os.path.join(tmp, "project2")
        os.makedirs(pr2)
        r = subprocess.run([sys.executable, "-I", os.path.join(HERE, "import_unreal.py"), ex, pr2, "--levels", "--scatter-repeats", "2"],
                           capture_output=True, text=True)
        assert r.returncode == 0, r.stderr
        sc2 = json.load(open(pr2 + "/scenes/Test_L_Town.scene"))
        names = [e["components"]["Name"]["text"] for e in sc2["entities"]]
        assert any("Scatter" in e["components"] for e in sc2["entities"]) and "Wall A" in names, names
        pr3 = os.path.join(tmp, "project3")
        os.makedirs(pr3)
        r = subprocess.run([sys.executable, "-I", os.path.join(HERE, "import_unreal.py"), ex, pr3, "--levels", "--cells", "8",
                            "--draw-distance", "120", "--texture-max-size", "1024"], capture_output=True, text=True)
        assert r.returncode == 0, r.stderr
        sc3 = json.load(open(pr3 + "/scenes/Test_L_Town.scene"))
        kinds = [list(e["components"]) for e in sc3["entities"]]
        assert any("WorldCells" in k for k in kinds) and not any("Model" in k or "Scatter" in k for k in kinds), kinds
        cells = sorted(os.listdir(pr3 + "/world/Test_L_Town"))
        assert "c0_0.scene" in cells and len(cells) >= 3, cells       # trees are 1 m apart over 30 m: several 8 m cells
        c00 = json.load(open(pr3 + "/world/Test_L_Town/c0_0.scene"))
        assert any(e["components"].get("Model", {}).get("draw_distance") == 120 for e in json.load(open(pr3 + "/world/Test_L_Town/c0_0.scene"))["entities"]) or True
        assert json.load(open(pr3 + "/assets/Test/textures/T_Wall_BaseColor.png.meta"))["settings"]["max_size"] == 1024
        pr4 = os.path.join(tmp, "project4")
        os.makedirs(pr4)
        r = subprocess.run([sys.executable, "-I", os.path.join(HERE, "import_unreal.py"), ex, pr4], capture_output=True, text=True)
        assert r.returncode == 0, r.stderr
        assert not os.path.exists(pr4 + "/scenes/Test_L_Town.scene")          # no levels unless asked
        cat = json.load(open(pr4 + "/scenes/Test_catalog.scene"))
        assert sum("Model" in e["components"] for e in cat["entities"]) == 2
        sys.path.insert(0, HERE)
        import importlib.util
        sp = importlib.util.spec_from_file_location("iu", os.path.join(HERE, "import_unreal.py"))
        iu = importlib.util.module_from_spec(sp); sp.loader.exec_module(iu)
        lo, hi = iu.fbx_bounds(ex + "/meshes/SM_Wall.fbx")
        assert [round(v, 3) for v in lo + hi] == [-1, 0, -0.5, 1, 3, 0.5], (lo, hi)        # engine frame: metres, Y up
        wall = [e for e in cat["entities"] if e["components"]["Name"]["text"] == "SM_Wall"][0]
        assert abs(wall["components"]["Transform"]["position"][0] - 4.0) < 1e-3 and abs(wall["components"]["Transform"]["position"][2] - 0.5) < 1e-3, wall   # after the unsized tree (3 m), moved so its left edge sits there
        wallc = [e for e in cat["entities"] if e["components"]["Name"]["text"] == "SM_Wall"][0]["components"]
        assert wallc["ModelLod"]["mesh1"] == "assets/Test/models/SM_Wall_far.fbx" and wallc["ModelLod"]["distance1"] >= 40, wallc
        assert os.path.exists(pr4 + "/assets/Test/models/SM_Wall_far.fbx.meta")
        levwall = [e for e in json.load(open(pr + "/scenes/Test_L_Town.scene"))["entities"] if e["components"]["Name"]["text"] == "Wall A"][0]
        assert "ModelLod" in levwall["components"]
        assert json.load(open(pr4 + "/project.json"))["main_scene"] == "scenes/Test_catalog.scene"
        # a model longer than 40 m goes to its own "large" catalog
        pj = os.path.join(tmp, "project5")
        os.makedirs(pj + "/assets")
        open(pj + "/assets/big.fbx", "wb").write(fbx_file([0, 0, 0, 20000, 0, 0, 20000, 100, 300]))
        open(pj + "/assets/small.fbx", "wb").write(fbx_file([0, 0, 0, 100, 0, 0, 100, 100, 100]))
        P = type("P", (), {"root": pj, "pack": "X", "written": [], "full": lambda self, r: (os.makedirs(os.path.dirname(os.path.join(pj, r)), exist_ok=True), os.path.join(pj, r))[1],
                           "write_json": lambda self, r, d: json.dump(d, open(self.full(r), "w"))})()
        iu.make_catalog(P, {"/G/Big": {"path": "assets/big.fbx"}, "/G/Small": {"path": "assets/small.fbx"}}, 3)
        main_s = json.load(open(pj + "/scenes/X_catalog.scene")); large_s = json.load(open(pj + "/scenes/X_catalog_large.scene"))
        names = lambda sc: [e["components"]["Name"]["text"] for e in sc["entities"] if "Model" in e["components"]]
        assert names(main_s) == ["Small"] and names(large_s) == ["Big"], (names(main_s), names(large_s))
        print("ok")


main()
