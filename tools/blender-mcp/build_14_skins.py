"""BlupBlup Blender 5.3.1 Skin Sculptor, Animator & Studio Thumbnail Renderer.

Reads unpacked stock weapon meshes (`native/build/tmp/blender_skins/<id>/stock_gun.json`),
anchors custom sculpted armor shrouds & animated kinetic cores to each weapon's exact
`Muzzle`/`Reflex` bone centerline and local NumPy mesh cross-sections, bakes procedural
PBR armor/normal/ORM/emissive maps, packs verified `.json`/`.bin` files, and renders
clean 1024x512 studio EEVEE PNG thumbnails to `CustomSkins/<id>/ui/thumbnail.png`.
"""

import json
import math
import struct
import sys
from pathlib import Path

import bmesh
import bpy
import numpy as np
from mathutils import Euler, Matrix, Vector

REPO_ROOT = Path(__file__).resolve().parents[2]
STAGE_ROOT = REPO_ROOT / "native/build/tmp/blender_skins"
ASSETS_VM_DIR = STAGE_ROOT / "assets/aim-viewmodel"
CUSTOM_SKINS_DIR = REPO_ROOT / "CustomSkins"


def save_rgba_png(filepath: Path, rgba: np.ndarray) -> None:
    h, w, _ = rgba.shape
    img = bpy.data.images.new(filepath.name, width=w, height=h, alpha=True, float_buffer=False)
    flipped = np.flipud(rgba).astype(np.float32) / 255.0
    img.pixels.foreach_set(flipped.ravel())
    img.filepath_raw = str(filepath)
    img.file_format = "PNG"
    img.save()
    bpy.data.images.remove(img)


def generate_pbr_textures(skin_id: str, primary, accent) -> dict[str, str]:
    """Synthesize sharp 512x512 hex-carbon armor PBR + plasma lattice core textures."""
    size = 512
    yy, xx = np.mgrid[0:size, 0:size].astype(np.float32)
    u = xx / size
    v = yy / size

    hx = u * 28.0
    hy = v * 28.0 * 1.1547
    gx = hx - np.round(hx)
    gy = hy - np.round(hy)
    hex_mask = np.clip(1.0 - np.hypot(gx, gy) * 1.85, 0.0, 1.0)
    brushed = 0.035 * np.sin(v * 280.0) + 0.025 * np.cos(u * 40.0 + v * 14.0)
    seam_h = (np.abs(np.sin(v * math.pi * 6.0)) < 0.03).astype(np.float32)
    seam_d = (np.abs(np.sin((u + v * 0.5) * math.pi * 4.0)) < 0.025).astype(np.float32)
    seam = np.maximum(seam_h, seam_d)

    height_map = 0.5 + hex_mask * 0.14 + brushed - seam * 0.45
    dx = np.roll(height_map, -1, axis=1) - np.roll(height_map, 1, axis=1)
    dy = np.roll(height_map, -1, axis=0) - np.roll(height_map, 1, axis=0)
    nx = -dx * 2.4
    ny = -dy * 2.4
    nz = np.ones_like(nx)
    nlen = np.sqrt(nx * nx + ny * ny + nz * nz) + 1e-6
    normal_rgba = np.zeros((size, size, 4), dtype=np.uint8)
    normal_rgba[..., 0] = np.clip(((nx / nlen) * 0.5 + 0.5) * 255.0, 0, 255).astype(np.uint8)
    normal_rgba[..., 1] = np.clip(((ny / nlen) * 0.5 + 0.5) * 255.0, 0, 255).astype(np.uint8)
    normal_rgba[..., 2] = np.clip(((nz / nlen) * 0.5 + 0.5) * 255.0, 0, 255).astype(np.uint8)
    normal_rgba[..., 3] = 255

    trim = ((np.abs(v - 0.14) < 0.022) | (np.abs(v - 0.86) < 0.022)).astype(np.float32)
    col_rgba = np.zeros((size, size, 4), dtype=np.uint8)
    shade = np.clip(0.86 + hex_mask * 0.18 + brushed - seam * 0.36, 0.32, 1.15)
    for c in range(3):
        base_c = primary[c] * shade * (1.0 - trim) + accent[c] * 0.96 * trim
        col_rgba[..., c] = np.clip(base_c * 255.0, 0, 255).astype(np.uint8)
    col_rgba[..., 3] = 255

    orm_rgba = np.zeros((size, size, 4), dtype=np.uint8)
    ao = np.clip(1.0 - seam * 0.48 - (1.0 - hex_mask) * 0.08, 0.4, 1.0)
    rough = np.clip(0.28 + (1.0 - hex_mask) * 0.12 - trim * 0.12, 0.14, 0.58)
    metal = np.clip(0.86 - seam * 0.22 + trim * 0.10, 0.45, 0.98)
    orm_rgba[..., 0] = (ao * 255.0).astype(np.uint8)
    orm_rgba[..., 1] = (rough * 255.0).astype(np.uint8)
    orm_rgba[..., 2] = (metal * 255.0).astype(np.uint8)
    orm_rgba[..., 3] = 255

    pulse_grid = 0.72 + 0.28 * np.sin(u * math.pi * 12.0) * np.cos(v * math.pi * 12.0)
    core_rgba = np.zeros((size, size, 4), dtype=np.uint8)
    for c in range(3):
        core_rgba[..., c] = np.clip((accent[c] * 0.85 + 0.15) * pulse_grid * 255.0, 0, 255).astype(np.uint8)
    core_rgba[..., 3] = 255

    c_name = f"{skin_id}-armor-color.png"
    n_name = f"{skin_id}-armor-normal.png"
    o_name = f"{skin_id}-armor-orm.png"
    e_name = f"{skin_id}-core-emissive.png"
    save_rgba_png(ASSETS_VM_DIR / c_name, col_rgba)
    save_rgba_png(ASSETS_VM_DIR / n_name, normal_rgba)
    save_rgba_png(ASSETS_VM_DIR / o_name, orm_rgba)
    save_rgba_png(ASSETS_VM_DIR / e_name, core_rgba)
    return {"color": c_name, "normal": n_name, "orm": o_name, "emissive": e_name}


def add_beveled_box(bm: bmesh.types.BMesh, center, size, bevel=0.10, rot_euler=(0.0, 0.0, 0.0)) -> None:
    mat = Matrix.Translation(Vector(center)) @ Euler(rot_euler, "XYZ").to_matrix().to_4x4()
    res = bmesh.ops.create_cube(bm, size=1.0)
    verts = res["verts"]
    for v in verts:
        v.co.x *= size[0]
        v.co.y *= size[1]
        v.co.z *= size[2]
        v.co = mat @ v.co
    if bevel > 0.004:
        edges = list({e for v in verts for e in v.link_edges})
        bmesh.ops.bevel(bm, geom=edges, offset=min(bevel, min(size) * 0.25), segments=2, affect="EDGES", clamp_overlap=True)


def add_hex_ring(bm: bmesh.types.BMesh, center, radius_outer: float, radius_inner: float, length_x: float, sides: int = 8) -> None:
    cx, cy, cz = center
    hx = length_x * 0.5
    front_o, front_i, back_o, back_i = [], [], [], []
    for k in range(sides):
        ang = (2.0 * math.pi * k) / sides + math.pi / sides
        c, s = math.cos(ang), math.sin(ang)
        front_o.append(bm.verts.new((cx + hx, cy + c * radius_outer, cz + s * radius_outer)))
        front_i.append(bm.verts.new((cx + hx, cy + c * radius_inner, cz + s * radius_inner)))
        back_o.append(bm.verts.new((cx - hx, cy + c * radius_outer, cz + s * radius_outer)))
        back_i.append(bm.verts.new((cx - hx, cy + c * radius_inner, cz + s * radius_inner)))
    for k in range(sides):
        nk = (k + 1) % sides
        bm.faces.new((front_o[k], front_o[nk], front_i[nk], front_i[k]))
        bm.faces.new((back_o[nk], back_o[k], back_i[k], back_i[nk]))
        bm.faces.new((back_o[k], back_o[nk], front_o[nk], front_o[k]))
        bm.faces.new((front_i[k], front_i[nk], back_i[nk], back_i[k]))


def add_tapered_fin(bm: bmesh.types.BMesh, center, length: float, width: float, height: float, yaw=0.0, pitch=0.0, roll=0.0) -> None:
    hl, hw, hh = length * 0.5, width * 0.5, height * 0.5
    pts = [
        (-hl * 0.85, -hw, -hh * 0.45), (hl * 0.60, -hw * 0.50, -hh * 0.35),
        (hl, 0.0, 0.0), (-hl * 0.85, hw, -hh * 0.45),
        (hl * 0.60, hw * 0.50, -hh * 0.35), (-hl * 0.65, -hw * 0.65, hh),
        (hl * 0.42, -hw * 0.30, hh * 0.68), (-hl * 0.65, hw * 0.65, hh),
        (hl * 0.42, hw * 0.30, hh * 0.68),
    ]
    mat = Matrix.Translation(Vector(center)) @ Euler((roll, pitch, yaw), "XYZ").to_matrix().to_4x4()
    bmesh.ops.convex_hull(bm, input=[bm.verts.new(mat @ Vector(p)) for p in pts])


def slice_bounds(pts: np.ndarray, xa: float, xb: float):
    mask = (pts[:, 0] >= xa) & (pts[:, 0] <= xb)
    sub = pts[mask]
    if len(sub) < 8:
        sub = pts
    return float(sub[:, 1].max() - sub[:, 1].min()) * 0.5, float(sub[:, 2].min()), float(sub[:, 2].max())


def bone_map(skel: dict) -> dict[str, tuple[float, float, float]]:
    out = {}
    t = skel["t"]
    for i, name in enumerate(skel["names"]):
        # Stock skeleton stores UE cm [Right(Y), Up(Z), Forward(X)]
        out[name] = (float(t[i * 3 + 2]), float(t[i * 3]), float(t[i * 3 + 1]))
    return out


def sculpt_weapon_parts(style: str, pts: np.ndarray, skel: dict, skeleton_len: int):
    """Build contoured armor shrouds & animated kinetic assemblies hugging exact weapon axes."""
    min_x, max_x = float(pts[:, 0].min()), float(pts[:, 0].max())
    span_x = max(12.0, max_x - min_x)
    bmap = bone_map(skel)
    muz_x, muz_y, muz_z = bmap.get("Muzzle", bmap.get("MuzzlePoint", (max_x, 0.0, float(pts[:, 2].max() * 0.6))))
    reflex_pt = bmap.get("Reflex")

    is_pistol = span_x < 42.0
    # Sample barrel section cleanly forward of grip/receiver
    barrel_start = (muz_x * 0.30) if is_pistol else max(min_x + span_x * 0.28, muz_x * 0.22)
    barrel_end = muz_x - (1.8 if is_pistol else 4.5)
    barrel_span = max(6.0, barrel_end - barrel_start)

    rec_hy, rec_z0, rec_z1 = slice_bounds(pts, barrel_start - 4.0, barrel_start + barrel_span * 0.45)
    bar_hy, bar_z0, bar_z1 = slice_bounds(pts, barrel_start + barrel_span * 0.35, barrel_end)
    rec_hy = max(1.05, min(2.8, rec_hy))
    bar_hy = max(0.85, min(2.4, bar_hy))

    # Exact spinning reactor core around barrel centerline & floating fins over receiver shroud
    rotor_pos = (barrel_start + barrel_span * 0.56, 0.0, muz_z)
    top_rail_z = (reflex_pt[2] - 0.1) if (reflex_pt and reflex_pt[2] > muz_z) else min(rec_z1, muz_z + 2.8)
    float_pos = (barrel_start + barrel_span * 0.35, 0.0, top_rail_z + 1.05)

    # --- Material 1: Contoured Tactical Armor Shrouds (Root bone = 1) ---
    bm_armor = bmesh.new()

    # 1. Segmented Exo Top Rail Ribs hugging each slice's actual Z ceiling
    rib_start = (min_x + span_x * 0.24) if is_pistol else max(min_x + span_x * 0.20, 4.0)
    rib_end = muz_x - (2.6 if is_pistol else span_x * 0.18)
    rib_len = max(5.0, rib_end - rib_start)
    num_ribs = 3 if is_pistol else 5
    for i in range(num_ribs):
        xa = rib_start + rib_len * (i / num_ribs)
        xb = rib_start + rib_len * ((i + 1) / num_ribs)
        rx = 0.5 * (xa + xb)
        seg_l = (xb - xa) * 0.78
        s_hy, _, s_z1 = slice_bounds(pts, xa, xb)
        # Keep top ribs tightly seated on upper rail (ignore protruding scope peaks)
        rib_z = min(s_z1, muz_z + 4.2) + 0.18
        add_beveled_box(bm_armor, (rx, 0.0, rib_z), (seg_l, min(1.5, s_hy * 0.68), 0.42), bevel=0.08)

    # 2. Contoured Side Upper Shroud Wings sitting flush above barrel centerline (away from grip)
    wing_x = barrel_start + barrel_span * 0.38
    wing_l = barrel_span * 0.58
    for side in (-1.0, 1.0):
        add_beveled_box(
            bm_armor,
            (wing_x, side * (bar_hy * 0.88 + 0.16), muz_z + 0.42),
            (wing_l, 0.34, 1.10 if is_pistol else 1.45),
            bevel=0.08,
            rot_euler=(side * 0.26, 0.0, 0.0),
        )

    # 3. Chamfered Barrel Collar just behind muzzle tip (exact muz_z axis!)
    collar_x = muz_x - (2.4 if is_pistol else 4.2)
    collar_l = 3.2 if is_pistol else 5.8
    collar_r = max(1.15, min(2.2, bar_hy * 0.86))
    add_hex_ring(bm_armor, (collar_x, 0.0, muz_z), collar_r, collar_r * 0.64, collar_l, sides=8)

    # 4. Weapon-archetype custom modeling enhancements
    if style == "auto_flux":
        # Pulse Frenzy: extended vented plasma barrel compensator + flush underbarrel frame
        comp_x = muz_x + 2.2
        add_beveled_box(bm_armor, (comp_x, 0.0, muz_z - 0.15), (5.2, 2.05, 2.75), bevel=0.18)
        # Integrated underbarrel frame rail flush up to barrel bottom (no floating boxes)
        add_beveled_box(bm_armor, (muz_x * 0.72, 0.0, muz_z - 2.35), (8.2, 1.85, 1.55), bevel=0.15)
        add_tapered_fin(bm_armor, (muz_x * 0.78, 0.0, muz_z - 3.65), 3.0, 1.60, 2.45, pitch=0.16)
    elif style in ("breacher_saw", "foundry_heat"):
        for k in range(3):
            tx = muz_x - 2.0 - k * 2.1
            add_tapered_fin(bm_armor, (tx, 0.0, muz_z - collar_r * 0.92), 2.3, 1.15, 1.25, pitch=-0.35)
    elif style in ("citadel_astro", "horizon_rings", "apex_twin", "gatling_rotor", "sovereign_gyro"):
        # Sleek twin dorsal fin brackets along mid-barrel shroud
        for side in (-1.0, 1.0):
            add_tapered_fin(
                bm_armor,
                (barrel_start + barrel_span * 0.22, side * (bar_hy + 0.35), muz_z + 1.0),
                barrel_span * 0.28, 0.36, 1.05, yaw=side * 0.12,
            )

    bm_armor.normal_update()

    # --- Material 2: Animated Emissive Reactor Core & Kinetic Fins (Skin_Rotor & Skin_Float) ---
    bm_rotor = bmesh.new()
    rx, ry, rz = rotor_pos
    ring_r = max(1.30, min(2.45, bar_hy * 0.95 + 0.30))
    add_hex_ring(bm_rotor, (rx, ry, rz), ring_r, ring_r - 0.24, 0.78 if is_pistol else 1.25, sides=8)
    add_hex_ring(bm_rotor, (rx + (1.4 if is_pistol else 2.2), ry, rz), ring_r * 0.88, ring_r * 0.88 - 0.20, 0.58 if is_pistol else 0.95, sides=6)
    for k in range(4):
        ang = k * (math.pi * 0.5) + math.pi * 0.25
        vy = math.cos(ang) * (ring_r + 0.16)
        vz = math.sin(ang) * (ring_r + 0.16)
        add_tapered_fin(bm_rotor, (rx + 0.7, ry + vy, rz + vz), 2.1 if is_pistol else 3.4, 0.26, 0.38, roll=ang)
    bm_rotor.normal_update()

    bm_float = bmesh.new()
    fx, fy, fz = float_pos
    for side in (-1.0, 1.0):
        add_tapered_fin(
            bm_float,
            (fx, fy + side * (bar_hy * 0.95 + 0.38), muz_z + 1.65),
            min(12.0, barrel_span * 0.28), 0.24, 0.65, yaw=side * 0.12, roll=side * -0.45,
        )
    # Recessed glowing core spline running inside the top exo-rail vents
    add_beveled_box(bm_float, (0.5 * (rib_start + rib_end), fy, min(rec_z1, muz_z + 3.9) + 0.06),
                    (rib_len * 0.82, 0.42, 0.22), bevel=0.04)
    bm_float.normal_update()

    return (
        bm_to_arrays(bm_armor, bone_idx=1),
        bm_to_arrays(bm_rotor, bone_idx=skeleton_len),
        bm_to_arrays(bm_float, bone_idx=skeleton_len + 1),
        rotor_pos,
        float_pos,
    )


def bm_to_arrays(bm: bmesh.types.BMesh, bone_idx: int):
    bmesh.ops.triangulate(bm, faces=bm.faces[:])
    bm.verts.ensure_lookup_table()
    bm.faces.ensure_lookup_table()
    positions, normals, uvs, joints, weights, indices = [], [], [], [], [], []
    v_idx = 0
    for f in bm.faces:
        if len(f.loops) != 3:
            continue
        fn = f.normal
        anx, any_, anz = abs(fn.x), abs(fn.y), abs(fn.z)
        for loop in f.loops:
            p = loop.vert.co
            n = f.normal
            if anz >= anx and anz >= any_:
                u_val, v_val = p.x * 0.09, p.y * 0.09
            elif any_ >= anx:
                u_val, v_val = p.x * 0.09, p.z * 0.09
            else:
                u_val, v_val = p.y * 0.09, p.z * 0.09
            positions.append([float(p.x), float(p.y), float(p.z)])
            normals.append([float(n.x), float(n.y), float(n.z)])
            uvs.append([float(u_val % 1.0), float(v_val % 1.0)])
            joints.append([bone_idx, 0, 0, 0])
            weights.append([255, 0, 0, 0])
            indices.append(v_idx)
            v_idx += 1
    bm.free()
    return {
        "positions": positions,
        "normals": normals,
        "uvs": uvs,
        "joints": joints,
        "weights": weights,
        "indices": indices,
    }


def make_blender_material(name: str, color_img: Path | None, normal_img: Path | None, orm_img: Path | None, emissive_img: Path | None, tint=(1, 1, 1, 1), metalness=0.5, roughness=0.4, emit_strength=0.0):
    mat = bpy.data.materials.new(name)
    mat.use_nodes = True
    nt = mat.node_tree
    bsdf = nt.nodes.get("Principled BSDF")
    bsdf.inputs["Metallic"].default_value = metalness
    bsdf.inputs["Roughness"].default_value = roughness

    if color_img and color_img.exists():
        tex = nt.nodes.new("ShaderNodeTexImage")
        tex.image = bpy.data.images.load(str(color_img))
        mix = nt.nodes.new("ShaderNodeMix")
        mix.data_type = "RGBA"
        mix.blend_type = "MULTIPLY"
        mix.inputs["Factor"].default_value = 0.85
        mix.inputs[7].default_value = (tint[0], tint[1], tint[2], 1.0)
        nt.links.new(tex.outputs["Color"], mix.inputs[6])
        nt.links.new(mix.outputs[2], bsdf.inputs["Base Color"])
    else:
        bsdf.inputs["Base Color"].default_value = (tint[0], tint[1], tint[2], 1.0)

    if normal_img and normal_img.exists():
        tex_n = nt.nodes.new("ShaderNodeTexImage")
        tex_n.image = bpy.data.images.load(str(normal_img))
        tex_n.image.colorspace_settings.name = "Non-Color"
        nmap = nt.nodes.new("ShaderNodeNormalMap")
        nt.links.new(tex_n.outputs["Color"], nmap.inputs["Color"])
        nt.links.new(nmap.outputs["Normal"], bsdf.inputs["Normal"])

    if orm_img and orm_img.exists():
        tex_o = nt.nodes.new("ShaderNodeTexImage")
        tex_o.image = bpy.data.images.load(str(orm_img))
        tex_o.image.colorspace_settings.name = "Non-Color"
        sep = nt.nodes.new("ShaderNodeSeparateColor")
        nt.links.new(tex_o.outputs["Color"], sep.inputs["Color"])
        nt.links.new(sep.outputs["Green"], bsdf.inputs["Roughness"])
        nt.links.new(sep.outputs["Blue"], bsdf.inputs["Metallic"])

    if emissive_img and emissive_img.exists() and emit_strength > 0.0:
        tex_e = nt.nodes.new("ShaderNodeTexImage")
        tex_e.image = bpy.data.images.load(str(emissive_img))
        nt.links.new(tex_e.outputs["Color"], bsdf.inputs["Emission Color"])
        bsdf.inputs["Emission Strength"].default_value = emit_strength
    elif emit_strength > 0.0:
        bsdf.inputs["Emission Color"].default_value = (tint[0], tint[1], tint[2], 1.0)
        bsdf.inputs["Emission Strength"].default_value = emit_strength
    return mat


def create_mesh_object(name: str, parts, mat, smooth: bool = False) -> bpy.types.Object:
    mesh = bpy.data.meshes.new(name)
    mesh.from_pydata(parts["positions"], [], [parts["indices"][i:i + 3] for i in range(0, len(parts["indices"]), 3)])
    uv_layer = mesh.uv_layers.new(name="UVMap")
    uv_arr = parts["uvs"]
    for poly in mesh.polygons:
        if smooth:
            poly.use_smooth = True
        for li in poly.loop_indices:
            vi = mesh.loops[li].vertex_index
            u, v = uv_arr[vi]
            uv_layer.data[li].uv = (u, 1.0 - v)
    mesh.materials.append(mat)
    mesh.update()
    obj = bpy.data.objects.new(name, mesh)
    bpy.context.collection.objects.link(obj)
    return obj


def render_studio_thumbnail(skin_id: str, parts_list, tex_paths: dict[str, str], stock_data: dict, out_png: Path) -> None:
    bpy.ops.wm.read_factory_settings(use_empty=True)
    spec = stock_data["spec"]
    p = spec["primary"]
    a = spec["accent"]

    base_col = ASSETS_VM_DIR / stock_data["baseTexture"] if stock_data["baseTexture"] else None
    base_norm = ASSETS_VM_DIR / stock_data["baseNormal"] if stock_data["baseNormal"] else None
    base_orm = ASSETS_VM_DIR / stock_data["baseOrm"] if stock_data["baseOrm"] else None

    m_base = make_blender_material(
        "Mat_Base", base_col, base_norm, base_orm, None,
        tint=(0.24 + p[0] * 1.45, 0.24 + p[1] * 1.45, 0.24 + p[2] * 1.45, 1.0),
        metalness=0.58, roughness=0.32, emit_strength=0.0,
    )
    m_armor = make_blender_material(
        "Mat_Armor", ASSETS_VM_DIR / tex_paths["color"], ASSETS_VM_DIR / tex_paths["normal"],
        ASSETS_VM_DIR / tex_paths["orm"], None, tint=(1, 1, 1, 1), metalness=0.86, roughness=0.28,
    )
    m_core = make_blender_material(
        "Mat_Core", ASSETS_VM_DIR / tex_paths["emissive"], None, None,
        ASSETS_VM_DIR / tex_paths["emissive"], tint=(a[0], a[1], a[2], 1.0),
        metalness=0.20, roughness=0.12, emit_strength=9.5,
    )

    stock_part, armor_part, rotor_part, float_part = parts_list
    objs = [
        create_mesh_object("StockBody", stock_part, m_base, smooth=True),
        create_mesh_object("ArmorShroud", armor_part, m_armor, smooth=False),
        create_mesh_object("CoreRotor", rotor_part, m_core, smooth=False),
        create_mesh_object("CoreFloat", float_part, m_core, smooth=False),
    ]
    hero_rot = Euler((math.radians(3.5), 0.0, math.radians(-9.0)), "XYZ")
    for o in objs:
        o.rotation_euler = hero_rot
    bpy.context.view_layer.update()

    corners = [o.matrix_world @ Vector(c) for o in objs for c in o.bound_box]
    bmin = Vector((min(v.x for v in corners), min(v.y for v in corners), min(v.z for v in corners)))
    bmax = Vector((max(v.x for v in corners), max(v.y for v in corners), max(v.z for v in corners)))
    center = (bmin + bmax) * 0.5
    w_x = max(5.0, bmax.x - bmin.x)
    h_z = max(5.0, bmax.z - bmin.z)
    span = max(w_x, h_z)

    scene = bpy.context.scene
    scene.render.engine = "BLENDER_EEVEE"
    scene.render.resolution_x = 1024
    scene.render.resolution_y = 512
    scene.render.resolution_percentage = 100
    scene.render.film_transparent = True
    scene.render.image_settings.file_format = "PNG"
    scene.render.image_settings.color_mode = "RGBA"
    scene.view_settings.view_transform = "AgX"

    cam_data = bpy.data.cameras.new("ThumbCam")
    cam_data.type = "ORTHO"
    cam_data.ortho_scale = max(w_x / 0.86, (h_z * (1024.0 / 512.0)) / 0.78)
    cam_data.clip_start = 0.1
    cam_data.clip_end = 5000.0
    cam_obj = bpy.data.objects.new("ThumbCam", cam_data)
    scene.collection.objects.link(cam_obj)
    cam_obj.location = center + Vector((0.0, -span * 2.5, span * 0.08))
    cam_obj.rotation_euler = (center - cam_obj.location).to_track_quat("-Z", "Y").to_euler()
    scene.camera = cam_obj

    for lname, energy, loc, col in [
        ("KeyLight", 240.0 * span * span, center + Vector((-span * 0.45, -span * 1.9, span * 1.35)), (1.0, 0.98, 0.95)),
        ("RimAccent", 260.0 * span * span, center + Vector((span * 0.75, span * 1.5, span * 1.1)), (min(1.0, a[0] * 0.75 + 0.30), min(1.0, a[1] * 0.75 + 0.30), min(1.0, a[2] * 0.75 + 0.30))),
        ("BottomFill", 95.0 * span * span, center + Vector((0.0, -span * 1.6, -span * 1.1)), (0.72, 0.84, 1.0)),
    ]:
        ld = bpy.data.lights.new(lname, type="AREA")
        ld.energy = energy
        ld.size = span * 1.5
        ld.color = col
        lo = bpy.data.objects.new(lname, ld)
        lo.location = loc
        lo.rotation_euler = (center - loc).to_track_quat("-Z", "Y").to_euler()
        scene.collection.objects.link(lo)

    out_png.parent.mkdir(parents=True, exist_ok=True)
    scene.render.filepath = str(out_png)
    bpy.ops.render.render(write_still=True)


def pack_mesh_blob(positions, normals, uvs, joints, weights, indices) -> bytes:
    n_verts = len(positions)
    assert n_verts < 65535, f"Vertex count {n_verts} exceeds uint16 limit"
    pos_b = np.asarray(positions, dtype="<f4").tobytes()
    norm_b = np.asarray(normals, dtype="<f4").tobytes()
    uv_b = np.asarray(uvs, dtype="<f4").tobytes()
    jnt_b = np.asarray(joints, dtype=np.uint8).tobytes()
    wgt_b = np.asarray(weights, dtype=np.uint8).tobytes()
    idx_b = np.asarray(indices, dtype="<u2").tobytes()
    return pos_b + norm_b + uv_b + jnt_b + wgt_b + idx_b


def build_gun_idle_clip(skel_len: int, rotor_pos, float_pos):
    frames = 60
    duration = 2.0
    rx, ry, rz = rotor_pos
    fx, fy, fz = float_pos
    bone_indices = [skel_len, skel_len + 1]
    buf = bytearray()
    for f in range(frames):
        phase = (2.0 * math.pi * f) / frames
        half = phase * 0.5
        buf += struct.pack(
            "<10f",
            rx, ry, rz,
            math.sin(half), 0.0, 0.0, math.cos(half),
            1.0, 1.0, 1.0,
        )
        dy = 0.25 * math.sin(phase)
        dz = 0.36 * math.cos(phase * 2.0)
        tilt = 0.08 * math.sin(phase)
        buf += struct.pack(
            "<10f",
            fx, fy + dy, fz + dz,
            math.sin(tilt * 0.5), 0.0, 0.0, math.cos(tilt * 0.5),
            1.0, 1.0, 1.0,
        )
    spec = {
        "source": "Blender_Skin_Idle_Loop",
        "frames": frames,
        "duration": duration,
        "format": "trs32",
        "bones": bone_indices,
        "hold": [],
        "rig": "gun",
    }
    return spec, bytes(buf)


def process_one_skin(skin_id: str) -> None:
    skin_dir = STAGE_ROOT / skin_id
    stock = json.loads((skin_dir / "stock_gun.json").read_text(encoding="utf-8"))
    base_manifest = json.loads((skin_dir / "base_manifest.json").read_text(encoding="utf-8"))
    base_bin = (skin_dir / "base.bin").read_bytes()
    spec = stock["spec"]

    pts = np.asarray(stock["positions"], dtype=np.float64)
    tex_paths = generate_pbr_textures(skin_id, spec["primary"], spec["accent"])

    orig_bone_count = len(stock["skeleton"]["names"])
    armor_part, rotor_part, float_part, rotor_pos, float_pos = sculpt_weapon_parts(
        spec["style"], pts, stock["skeleton"], orig_bone_count
    )

    stock_part = {
        "positions": stock["positions"],
        "normals": stock["normals"],
        "uvs": stock["uvs"],
        "joints": stock["joints"],
        "weights": stock["weights"],
        "indices": stock["indices"],
    }

    thumb_out = CUSTOM_SKINS_DIR / skin_id / "ui/thumbnail.png"
    render_studio_thumbnail(skin_id, (stock_part, armor_part, rotor_part, float_part), tex_paths, stock, thumb_out)

    v0 = len(stock_part["positions"])
    v1 = len(armor_part["positions"])
    v2 = len(rotor_part["positions"])
    all_pos = stock_part["positions"] + armor_part["positions"] + rotor_part["positions"] + float_part["positions"]
    all_norm = stock_part["normals"] + armor_part["normals"] + rotor_part["normals"] + float_part["normals"]
    all_uv = stock_part["uvs"] + armor_part["uvs"] + rotor_part["uvs"] + float_part["uvs"]
    all_jnt = stock_part["joints"] + armor_part["joints"] + rotor_part["joints"] + float_part["joints"]
    all_wgt = stock_part["weights"] + armor_part["weights"] + rotor_part["weights"] + float_part["weights"]

    idx0 = stock_part["indices"]
    idx1 = [i + v0 for i in armor_part["indices"]]
    idx2 = [i + v0 + v1 for i in rotor_part["indices"]] + [i + v0 + v1 + v2 for i in float_part["indices"]]
    all_idx = idx0 + idx1 + idx2

    groups = [
        {"start": 0, "count": len(idx0), "materialIndex": 0},
        {"start": len(idx0), "count": len(idx1), "materialIndex": 1},
        {"start": len(idx0) + len(idx1), "count": len(idx2), "materialIndex": 2},
    ]
    gun_mesh_bytes = pack_mesh_blob(all_pos, all_norm, all_uv, all_jnt, all_wgt, all_idx)

    skel = stock["skeleton"]
    root_idx = skel["names"].index("Root") if "Root" in skel["names"] else 1
    skel["names"].extend(["Skin_Rotor", "Skin_Float"])
    skel["parents"].extend([root_idx, root_idx])
    skel["t"].extend([float(rotor_pos[0]), float(rotor_pos[1]), float(rotor_pos[2]),
                      float(float_pos[0]), float(float_pos[1]), float(float_pos[2])])
    skel["q"].extend([0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 1.0])

    idle_spec, idle_bytes = build_gun_idle_clip(orig_bone_count, rotor_pos, float_pos)

    entries = [("gun.mesh", gun_mesh_bytes)]
    for k, (off, size) in base_manifest["offsets"].items():
        if k in ("gun.mesh", "gunIdle.anim"):
            continue
        entries.append((k, base_bin[off:off + size]))
    entries.append(("gunIdle.anim", idle_bytes))

    out_bin = bytearray()
    new_offsets = {}
    for k, blob in entries:
        pad = (4 - (len(out_bin) % 4)) % 4
        if pad:
            out_bin.extend(b"\x00" * pad)
        new_offsets[k] = [len(out_bin), len(blob)]
        out_bin.extend(blob)

    p = spec["primary"]
    a = spec["accent"]
    mat0_maps = {"map": stock["baseTexture"]}
    if stock["baseNormal"]:
        mat0_maps["normalMap"] = stock["baseNormal"]
    if stock["baseOrm"]:
        mat0_maps["ormMap"] = stock["baseOrm"]
        mat0_maps["roughnessMap"] = stock["baseOrm"]
        mat0_maps["metalnessMap"] = stock["baseOrm"]

    out_manifest = dict(base_manifest)
    out_manifest["gun"] = {
        "verts": len(all_pos),
        "tris": len(all_idx) // 3,
        "groups": groups,
        "skeleton": skel,
        "texture": tex_paths["color"],
    }
    out_manifest["anims"] = dict(base_manifest["anims"])
    out_manifest["anims"]["gunIdle"] = idle_spec
    out_manifest["offsets"] = new_offsets
    out_manifest["skinMaterials"] = [
        {
            "name": f"{skin_id}_Base_MI",
            "baseColorTexture": False,
            "normalTexture": False,
            "baseColorFactor": [0.24 + p[0] * 1.45, 0.24 + p[1] * 1.45, 0.24 + p[2] * 1.45, 1.0],
            "roughness": 0.32,
            "metalness": 0.58,
            "emissiveFactor": [0.0, 0.0, 0.0],
            "envMapIntensity": 1.15,
            "materialMaps": mat0_maps,
        },
        {
            "name": f"{skin_id}_Armor_MI",
            "baseColorTexture": False,
            "normalTexture": False,
            "normalScale": 1.2,
            "baseColorFactor": [1.0, 1.0, 1.0, 1.0],
            "roughness": 0.28,
            "metalness": 0.86,
            "emissiveFactor": [0.0, 0.0, 0.0],
            "envMapIntensity": 1.5,
            "materialMaps": {
                "map": tex_paths["color"],
                "normalMap": tex_paths["normal"],
                "aoMap": tex_paths["orm"],
                "roughnessMap": tex_paths["orm"],
                "metalnessMap": tex_paths["orm"],
            },
        },
        {
            "name": f"{skin_id}_Core_MI",
            "baseColorTexture": False,
            "normalTexture": False,
            "baseColorFactor": [1.0, 1.0, 1.0, 1.0],
            "roughness": 0.14,
            "metalness": 0.20,
            "emissiveFactor": [a[0] * 4.2, a[1] * 4.2, a[2] * 4.2],
            "displayBrightness": 2.4,
            "envMapIntensity": 1.6,
            "materialMaps": {
                "map": tex_paths["emissive"],
                "emissiveMap": tex_paths["emissive"],
            },
        },
    ]

    (ASSETS_VM_DIR / f"{skin_id}.json").write_text(json.dumps(out_manifest), encoding="utf-8")
    (ASSETS_VM_DIR / f"{skin_id}.bin").write_bytes(bytes(out_bin))
    print(f"BUILT_BLENDER_SKIN: {skin_id} verts={len(all_pos)} tris={len(all_idx)//3}")


def main() -> None:
    skins_index = json.loads((STAGE_ROOT / "skins_index.json").read_text(encoding="utf-8"))
    filter_ids = set(sys.argv[sys.argv.index("--") + 1:]) if "--" in sys.argv else None
    for spec in skins_index:
        if filter_ids and spec["id"] not in filter_ids:
            continue
        process_one_skin(spec["id"])


if __name__ == "__main__":
    main()
