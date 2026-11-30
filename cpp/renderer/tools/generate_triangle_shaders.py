#!/usr/bin/env python3
"""Compile the embedded triangle shaders with glslc and emit a C++ header."""

from __future__ import annotations

import argparse
import os
import shutil
import struct
import subprocess
from pathlib import Path


def find_glslc(explicit: str | None) -> str:
    if explicit:
        return explicit
    sdk = os.environ.get("VULKAN_SDK")
    if sdk:
        candidate = Path(sdk) / "Bin" / ("glslc.exe" if os.name == "nt" else "glslc")
        if candidate.is_file():
            return str(candidate)
    found = shutil.which("glslc")
    if found:
        return found
    raise SystemExit("glslc not found: set VULKAN_SDK or pass --glslc")


def emit_words(name: str, path: Path) -> str:
    data = path.read_bytes()
    words = struct.unpack("<" + "I" * (len(data) // 4), data[: len(data) // 4 * 4])
    lines = []
    for i in range(0, len(words), 8):
        lines.append("    " + ", ".join(f"0x{word:08x}u" for word in words[i : i + 8]) + ",")
    body = "\n".join(lines)
    return (
        f"inline constexpr std::uint32_t {name}[] = {{\n{body}\n}};\n"
        f"inline constexpr std::size_t {name}_words = {len(words)};\n"
        f"inline constexpr std::size_t {name}_bytes = sizeof({name});\n"
    )


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument("--glslc")
    args = parser.parse_args()

    renderer_dir = Path(__file__).resolve().parent.parent
    shader_dir = renderer_dir / "shaders"
    out_dir = renderer_dir / "include" / "facile" / "renderer"
    temp_dir = out_dir / ".shader_tmp"
    temp_dir.mkdir(parents=True, exist_ok=True)

    glslc = find_glslc(args.glslc)
    artifacts = {}
    for stage in ("vert", "frag"):
        source = shader_dir / f"triangle.{stage}"
        binary = temp_dir / f"triangle.{stage}.spv"
        subprocess.run([glslc, str(source), "-o", str(binary)], check=True)
        artifacts[stage] = binary

    header = """#pragma once

// Generated SPIR-V for cpp/renderer/shaders/triangle.{vert,frag}.
// Regenerate with cpp/renderer/tools/generate_triangle_shaders.py when shaders change.

#include <cstddef>
#include <cstdint>

namespace facile::renderer::shaders {

""" + emit_words("kTriangleVertSpv", artifacts["vert"]) + "\n" + emit_words("kTriangleFragSpv", artifacts["frag"]) + "\n} // namespace facile::renderer::shaders\n"
    (out_dir / "triangle_shaders.hpp").write_text(header, encoding="utf-8")
    for binary in artifacts.values():
        binary.unlink()
    temp_dir.rmdir()
    print("wrote", out_dir / "triangle_shaders.hpp")


if __name__ == "__main__":
    main()
