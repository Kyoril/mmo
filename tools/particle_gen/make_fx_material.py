# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
"""
Builds the glow material of the fine particle effects, ``Particles/FX/FX_Glow.hmat``, and its instances.

    python tools/particle_gen/make_fx_material.py               # material graph and instances
    python tools/particle_gen/make_fx_material.py --instances   # instances only

The graph has to be compiled afterwards: ``mmo_edit --rebuild-material Particles/FX/FX_Glow.hmat``. Instances need
no compiling.

Why another particle material: ``Particle_Alpha_Tex.hmat`` is unlit, and unlit materials take their colour as
display colour. Turned back into light, a channel at 1.0 becomes 6.8 while one at 0.88 becomes 0.4, so soft sprites
get hard edges and light blue turns into pure blue. This material is lit with a black surface, which leaves only the
Emissive pin: linear light, exactly as authored, bright enough for bloom.

The engine has no additive blending. ``Occlusion`` gets there through the alpha state: opacity is multiplied and the
light divided by it, so the particle adds the same light but hides less of what is behind it.
"""

from __future__ import annotations

import argparse
import json
import os
import struct
import sys
import tempfile

ROOT = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
sys.path.insert(0, os.path.join(ROOT, "tools", "water_gen"))

import build_ocean_material as graph_tools  # noqa: E402

graph_tools.MATERIAL_TOOL = os.path.join(ROOT, ".agents", "skills", "mmo-material-editor", "scripts", "material_tool.py")

FX_DIR = os.path.join(ROOT, "data", "client", "Particles", "FX")
MATERIAL = "Particles/FX/FX_Glow.hmat"
TEMPLATE = os.path.join(ROOT, "data", "client", "Particles", "Particle_Alpha_Tex.hmat")

ROOT_PROPERTIES = {
    "Lit": True,
    "Is Two Sided": True,
    "Receives Shadows": False,
    "Casts Shadows": False,
    "Depth Test": True,
    "Depth Write": False,
    "Translucent": True,
    "User Interface": False,
    "Masked": False,
}

# Defaults of the material. Instances override them.
# The names become shader identifiers: no spaces.
PARAMETERS = {
    "Intensity": 2.0,       # brightness of the light; above 0.8 it blooms
    "Occlusion": 0.35,      # 1 = covers what is behind it, near 0 = only adds light
    "CoreHeat": 0.0,        # how far the sprite's bright middle turns into the hot colour
    "CoreWhite": 1.0,       # the hot colour: 1 = white, 0 = a brighter one of the same hue (fire)
    "Erosion": 0.0,         # 0 = fades evenly, 1 = dissolves along the texture
    "SoftDistance": 0.15,   # depth over which the particle fades out in front of a surface
    "LitAmount": 0.0,       # share of the colour that takes the light of the scene (mist)
}

# name: (sprite, overrides). Sprites are made by make_fx_sprites.py.
INSTANCES = {
    # Hair-thin thread for trails: bright line, faint halo.
    "FX_Thread": ("T_FX_Thread", {"Intensity": 4.0, "Occlusion": 0.25, "CoreHeat": 0.6}),
    "FX_StormArc": ("T_FX_StormArc", {"Intensity": 5.0, "Occlusion": 0.24, "CoreHeat": 0.85, "SoftDistance": 0.04}),
    # The same shape as a wide, barely visible veil around the threads.
    "FX_Veil": ("T_FX_Veil", {"Intensity": 0.8, "Occlusion": 0.3}),
    # Ice splinters, 2 x 2 different ones.
    "FX_Splinter": ("T_FX_Splinter", {"Intensity": 1.9, "Occlusion": 0.55, "CoreHeat": 0.3}),
    # Ice that stands on the ground, 4 x 1 different clusters. Mostly lit by the scene, with a glow inside.
    "FX_Spike": ("T_FX_Spike", {"Intensity": 0.6, "Occlusion": 0.8, "CoreHeat": 0.6, "Erosion": 0.25,
                                "SoftDistance": 0.05, "LitAmount": 0.6}),
    # Point of light with a small hot middle.
    "FX_Spark": ("T_FX_Spark", {"Intensity": 4.0, "Occlusion": 0.2, "CoreHeat": 0.8}),
    # Fibrous mist, 2 x 2 different wisps, dissolving instead of fading.
    "FX_Mist": ("T_FX_Mist", {"Intensity": 0.2, "Occlusion": 0.45, "Erosion": 0.12, "SoftDistance": 0.5,
                              "LitAmount": 1.0}),
    # Dark smoke, 2 x 2 different clouds, without light of its own.
    "FX_Smoke": ("T_FX_Smoke", {"Intensity": 0.0, "Occlusion": 0.75, "Erosion": 0.3, "SoftDistance": 0.4,
                               "LitAmount": 1.0}),
    # Tongues of flame, 2 x 2 different ones, eaten away from their thin parts.
    "FX_Flame": ("T_FX_Flame", {"Intensity": 1.7, "Occlusion": 0.3, "CoreHeat": 1.0, "CoreWhite": 0.0, "Erosion": 0.7,
                                "SoftDistance": 0.25}),
    # Faint light in the air around a bright core.
    "FX_Halo": ("T_FX_Halo", {"Intensity": 0.8, "Occlusion": 0.05, "SoftDistance": 0.4}),
    # Arcane circle of hairlines that is drawn and dissolves along its lines.
    "FX_Sigil": ("T_FX_Sigil", {"Intensity": 2.2, "Occlusion": 0.2, "CoreHeat": 0.2, "Erosion": 0.55,
                                "SoftDistance": 0.0}),
    # Thin, uneven ring that runs out over the ground.
    "FX_Ring": ("T_FX_Ring", {"Intensity": 2.0, "Occlusion": 0.3, "CoreHeat": 0.3, "Erosion": 0.35,
                              "SoftDistance": 0.0}),

    # Motifs (fx_shapes.py).
    # A blade cut, 2 x 2 different ones, that breaks up along its lines.
    "FX_Slash": ("T_FX_Slash", {"Intensity": 2.2, "Occlusion": 0.3, "CoreHeat": 0.6, "Erosion": 0.4,
                                "SoftDistance": 0.05}),
    # The arc of a weapon swung around the body.
    "FX_Sweep": ("T_FX_Sweep", {"Intensity": 2.4, "Occlusion": 0.3, "CoreHeat": 0.5, "Erosion": 0.3,
                                "SoftDistance": 0.05}),
    # The wake of a blade or a casting hand, for ribbon trails: their texture runs along U.
    "FX_Blade": ("T_FX_Blade", {"Intensity": 2.4, "Occlusion": 0.25, "CoreHeat": 0.5, "SoftDistance": 0.05}),
    # Circles on the ground: the cleric's, the acolyte's, the hunter's mark and handwriting.
    "FX_HolyCircle": ("T_FX_HolyCircle", {"Intensity": 1.8, "Occlusion": 0.2, "CoreHeat": 0.2, "Erosion": 0.25,
                                          "SoftDistance": 0.0}),
    "FX_VoidCircle": ("T_FX_VoidCircle", {"Intensity": 2.0, "Occlusion": 0.3, "CoreHeat": 0.15, "Erosion": 0.3,
                                          "SoftDistance": 0.0}),
    "FX_Mark": ("T_FX_Mark", {"Intensity": 2.4, "Occlusion": 0.25, "CoreHeat": 0.3, "Erosion": 0.4,
                              "SoftDistance": 0.0}),
    "FX_Script": ("T_FX_Script", {"Intensity": 1.3, "Occlusion": 0.25, "CoreHeat": 0.2, "Erosion": 0.35,
                                  "SoftDistance": 0.0}),
    # The same handwriting in real ink: dark, wet, without light.
    "FX_Ink": ("T_FX_Script", {"Intensity": 0.0, "Occlusion": 0.95, "Erosion": 0.6, "SoftDistance": 0.0,
                               "LitAmount": 1.0}),
    # A shaft of light from above, for stretched particles.
    "FX_Shaft": ("T_FX_Shaft", {"Intensity": 0.4, "Occlusion": 0.08, "CoreHeat": 0.3, "SoftDistance": 0.5}),
    # Uneven hairline rays around a flash.
    "FX_Glare": ("T_FX_Glare", {"Intensity": 2.0, "Occlusion": 0.1, "CoreHeat": 0.6, "SoftDistance": 0.3}),
    # Feathers, 2 x 2, half lit by the scene and half by themselves.
    "FX_Feather": ("T_FX_Feather", {"Intensity": 0.9, "Occlusion": 0.6, "LitAmount": 0.5}),
    # A face of vapour that dissolves.
    "FX_Skull": ("T_FX_Skull", {"Intensity": 0.8, "Occlusion": 0.6, "CoreHeat": 0.0, "Erosion": 0.45,
                                "SoftDistance": 0.2}),
    # Drops of something that glows (potions, blight), and bubbles.
    "FX_Drop": ("T_FX_Drop", {"Intensity": 0.8, "Occlusion": 0.6, "LitAmount": 0.4, "SoftDistance": 0.03}),
    "FX_Bubble": ("T_FX_Bubble", {"Intensity": 1.4, "Occlusion": 0.35, "SoftDistance": 0.05}),

    # Matter instead of light: lit by the scene only (blood keeps a trace of light to stay visible at night).
    # Strings, drops and spray of blood.
    "FX_Blood": ("T_FX_Thread", {"Intensity": 0.45, "Occlusion": 0.95, "SoftDistance": 0.03, "LitAmount": 1.0}),
    "FX_BloodDrop": ("T_FX_Drop", {"Intensity": 0.25, "Occlusion": 0.95, "SoftDistance": 0.03, "LitAmount": 1.0}),
    "FX_BloodMist": ("T_FX_Mist", {"Intensity": 0.15, "Occlusion": 0.7, "Erosion": 0.35, "SoftDistance": 0.3,
                                   "LitAmount": 1.0}),
    # Clouds of dust, 2 x 2, with a trace of light, or they are darker than the ground at night.
    "FX_Dust": ("T_FX_Smoke", {"Intensity": 0.03, "Occlusion": 0.6, "Erosion": 0.3, "SoftDistance": 0.4,
                              "LitAmount": 1.0}),
    # Chips of stone, bone, wax or metal, 2 x 2.
    "FX_Chip": ("T_FX_Splinter", {"Intensity": 0.0, "Occlusion": 0.95, "SoftDistance": 0.03, "LitAmount": 1.0}),
    "FX_Leaf": ("T_FX_Leaf", {"Intensity": 0.03, "Occlusion": 0.95, "SoftDistance": 0.03, "LitAmount": 1.0}),
}


def chunk(tag, payload):
    return tag + struct.pack("<I", len(payload)) + payload


def short_string(text):
    data = text.encode("ascii")
    return struct.pack("<B", len(data)) + data


def write_bare_material(path):
    """A material file with a new name and the template's graph, but without its shaders and parameters."""
    with open(TEMPLATE, "rb") as handle:
        data = handle.read()

    kept = {}
    position = 0
    while position + 8 <= len(data):
        tag = data[position:position + 4]
        size = struct.unpack_from("<I", data, position + 4)[0]
        kept[tag] = data[position:position + 8 + size]
        position += 8 + size

    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "wb") as handle:
        handle.write(kept[b"HMAT"] + chunk(b"NAME", short_string(MATERIAL)) + kept[b"ATTR"]
                     + chunk(b"TEXT", struct.pack("<B", 0)) + kept[b"GRPH"])


def build_graph(b):
    parameters = {name: b.scalar(name, value) for name, value in PARAMETERS.items()}
    b.next_column()

    sprite = b.add("TextureParameterNode", {"Name": "Texture", "Texture": "Particles/FX/T_FX_Spark.htex", "Sampler Type": 0},
                   {"UVs": b.add("TextureCoordNode")})
    mask = b.out(sprite, "A")
    vertex = b.add("VertexColorNode")
    alpha = b.mask(vertex, a=True)
    # Authored as seen on a screen, as in every colour picker. This is where it becomes light.
    tint = b.add("PowerNode", {"Const Exponent": 2.2}, {"Base": b.mask(vertex, r=True, g=True, b=True)})
    b.next_column()

    # Erosion: with falling alpha the threshold rises, which eats the sprite away from its thin parts.
    erosion = parameters["Erosion"]
    threshold = b.mul(b.add("OneMinusNode", ins={"m_input": alpha}), erosion)
    room = b.addn(b.add("OneMinusNode", ins={"m_input": threshold}), constant=0.02)
    eroded = b.sat(b.div(b.sub(mask, threshold), room))
    coverage = b.mul(eroded, b.lerp(alpha, b.const(1.0), erosion))
    b.next_column()

    # Soft edge where the particle meets a surface. Pixels without a surface (sky) have the depth 0.
    scene_depth = b.add("SceneDepthNode")
    pixel_depth = b.add("PixelDepthNode")
    behind = b.div(b.sub(scene_depth, pixel_depth), b.addn(parameters["SoftDistance"], constant=0.001))
    is_sky = b.mul(b.add("OneMinusNode", ins={"m_input": b.sat(b.mul(scene_depth, constant=100.0))}), constant=1000000.0)
    soft = b.sat(b.addn(behind, is_sky))
    # Nothing fills the screen when the camera moves through the effect.
    near = b.sat(b.mul(b.sub(pixel_depth, constant=0.25), constant=2.0))
    opacity = b.mul(coverage, b.mul(soft, near))
    b.next_column()

    heat = b.sat(b.mul(b.add("PowerNode", {"Const Exponent": 4.0}, {"Base": mask}), parameters["CoreHeat"]))
    # The hot colour is white, or a brighter one of the same hue: white would turn a dying red flame pink.
    brighter = b.add("PowerNode", {"Const Exponent": 0.5}, {"Base": tint})
    hot = b.lerp(brighter, b.const_rgb((1.0, 1.0, 1.0, 1.0)), parameters["CoreWhite"])
    colour = b.lerp(tint, hot, heat)
    light = b.div(b.mul(colour, parameters["Intensity"]), parameters["Occlusion"])

    for pin in b.root["inputs"]:
        pin["link"] = None
    b.link(b.mul(tint, parameters["LitAmount"]), b.root, "Base Color")
    b.link(b.const(0.0), b.root, "Metallic")
    b.link(b.const(0.0), b.root, "Specular")
    b.link(b.const(1.0), b.root, "Roughness")
    b.link(light, b.root, "Emissive Color")

    # The effects were authored while the engine drew every particle twice. What shines through is squared, which is the
    # same picture with one draw.
    through = b.add("OneMinusNode", ins={"m_input": b.sat(b.mul(opacity, parameters["Occlusion"]))})
    b.link(b.add("OneMinusNode", ins={"m_input": b.mul(through, through)}), b.root, "Opacity")


def write_material():
    path = os.path.join(ROOT, "data", "client", MATERIAL.replace("/", os.sep))
    write_bare_material(path)

    with tempfile.TemporaryDirectory() as work:
        exported = os.path.join(work, "material.json")
        catalog_path = os.path.join(work, "catalog.json")
        graph_tools.run_tool("export-json", path, "--output", exported)
        graph_tools.run_tool("node-catalog", "--output", catalog_path)
        with open(exported, encoding="utf-8") as handle:
            document = json.load(handle)
        with open(catalog_path, encoding="utf-8") as handle:
            catalog = json.load(handle)["nodes"]

        graph = document["graph"]
        root = next(node for node in graph["nodes"] if node["id"] == graph["root_node_id"])
        for prop in root["properties"]:
            if prop["name"] in ROOT_PROPERTIES:
                prop["value"] = ROOT_PROPERTIES[prop["name"]]

        builder = graph_tools.GraphBuilder(catalog, root)
        build_graph(builder)
        graph["nodes"] = builder.nodes
        graph["node_count"] = len(builder.nodes)
        graph["next_id"] = builder.next_id

        with open(exported, "w", encoding="utf-8") as handle:
            json.dump(document, handle)
        graph_tools.run_tool("validate-json", exported)
        graph_tools.run_tool("apply-json", exported, "--output", path, "--overwrite", "--allow-stale-shaders")

    print("wrote %s, compile it with: mmo_edit --rebuild-material %s" % (path, MATERIAL))


def write_instance(name, texture, overrides):
    unknown = set(overrides) - set(PARAMETERS)
    if unknown:
        raise ValueError("%s overrides unknown parameters %s" % (name, sorted(unknown)))

    values = dict(PARAMETERS, **overrides)
    texture_path = ("Particles/FX/%s.htex" % texture).encode("ascii")
    data = b"HMIT" + struct.pack("<II", 4, 0x100)
    data += chunk(b"NAME", short_string("Particles/FX/%s.hmi" % name))
    data += chunk(b"PRNT", short_string(MATERIAL))
    # Two-sided, no shadows, translucent, no depth write, depth test.
    data += chunk(b"ATTR", bytes([1, 0, 0, 3, 0, 1]))
    data += chunk(b"SPAR", struct.pack("<H", len(values))
                  + b"".join(short_string(key) + struct.pack("<f", value) for key, value in values.items()))
    data += chunk(b"TPAR", struct.pack("<B", 1) + short_string("Texture")
                  + struct.pack("<H", len(texture_path)) + texture_path)

    path = os.path.join(FX_DIR, name + ".hmi")
    with open(path, "wb") as handle:
        handle.write(data)
    print("wrote %s" % path)


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--instances", action="store_true", help="leave the material itself alone")
    args = parser.parse_args()

    if not args.instances:
        write_material()
    for name, (texture, overrides) in INSTANCES.items():
        write_instance(name, texture, overrides)


if __name__ == "__main__":
    main()
