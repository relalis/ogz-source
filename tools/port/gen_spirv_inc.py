#!/usr/bin/env python3
"""Regenerate the embedded SPIR-V headers for the Vulkan device layer.

Usage:  python3 -I tools/port/gen_spirv_inc.py   (needs glslangValidator on PATH)

Compiles src/RealSpace2/Gfx/Shaders/ff.vert / ff.frag to SPIR-V 1.0 (Vulkan 1.0 / MoltenVK safe)
and writes ff_vert_spv.inc / ff_frag_spv.inc next to them. The .inc files are checked in, so
building the game does not need a shader compiler.
"""
import os, struct, subprocess, sys

root = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..",
                    "src", "RealSpace2", "Gfx", "Shaders")
root = os.path.normpath(root)

for name in ("ff.vert", "ff.frag"):
    spv = os.path.join(root, name + ".spv")
    subprocess.check_call(["glslangValidator", "-V", "--target-env", "vulkan1.0",
                           "-o", spv, os.path.join(root, name)])
    data = open(spv, "rb").read()
    words = struct.unpack("<%dI" % (len(data) // 4), data)
    ident = name.replace(".", "_") + "_spv"
    lines = ["// Generated from %s by tools/gen_spirv_inc.py" % name,
             "static const uint32_t %s[] = {" % ident]
    for i in range(0, len(words), 8):
        lines.append(",".join("0x%08x" % w for w in words[i:i + 8]) + ",")
    lines.append("};")
    with open(os.path.join(root, ident + ".inc"), "w") as f:
        f.write("\n".join(lines) + "\n")
    print("wrote", ident + ".inc", len(words), "words")
