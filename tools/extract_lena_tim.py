#!/usr/bin/env python3
"""Validate SuperPSX's Lena TIM and emit a build-only C header."""

import argparse
import pathlib
import re
import struct


def fail(message: str) -> None:
    raise SystemExit(f"extract_lena_tim.py: {message}")


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument("source", type=pathlib.Path)
    parser.add_argument("output", type=pathlib.Path)
    args = parser.parse_args()

    text = args.source.read_text(encoding="ascii")
    match = re.search(
        r"unsigned\s+char\s+lena_tim\s*\[\s*\]\s*=\s*\{(.*?)\}\s*;",
        text,
        re.DOTALL,
    )
    if not match:
        fail(f"lena_tim array not found in {args.source}")
    data = bytes(int(value, 16) for value in re.findall(
        r"0x([0-9a-fA-F]{2})", match.group(1)))
    declared = re.search(r"unsigned\s+int\s+lena_tim_len\s*=\s*(\d+)\s*;", text)
    if declared and int(declared.group(1)) != len(data):
        fail(f"declared length {declared.group(1)} differs from {len(data)}")
    if len(data) < 20 or struct.unpack_from("<I", data, 0)[0] != 0x10:
        fail("not a PlayStation TIM")
    if struct.unpack_from("<I", data, 4)[0] != 2:
        fail("expected a direct 16-bit TIM (type 2)")

    block_size = struct.unpack_from("<I", data, 8)[0]
    width, height = struct.unpack_from("<HH", data, 16)
    pixel_bytes = width * height * 2
    if block_size != 12 + pixel_bytes or len(data) != 8 + block_size:
        fail("TIM image block size does not match its dimensions")
    if (width, height) != (128, 128):
        fail(f"expected the 128x128 Lena asset, got {width}x{height}")

    lines = []
    for offset in range(0, len(data), 12):
        chunk = data[offset:offset + 12]
        lines.append("  " + ", ".join(f"0x{value:02x}" for value in chunk) + ",")
    output = "\n".join([
        "/* Generated from SuperPSX's tests/gpu/benchmark/lena.h. */",
        "#ifndef VITAMIPS_GENERATED_LENA_TIM_H",
        "#define VITAMIPS_GENERATED_LENA_TIM_H",
        "",
        f"#define VITAMIPS_LENA_TIM_LENGTH {len(data)}u",
        "#define VITAMIPS_LENA_PIXELS_OFFSET 20u",
        f"#define VITAMIPS_LENA_WIDTH {width}u",
        f"#define VITAMIPS_LENA_HEIGHT {height}u",
        "",
        "static const unsigned char vitamips_lena_tim[]",
        "    __attribute__((aligned(16))) = {",
        *lines,
        "};",
        "",
        "#endif",
        "",
    ])
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_text(output, encoding="ascii")
    print(f"Generated {args.output}: {width}x{height}, {pixel_bytes} pixel bytes")


if __name__ == "__main__":
    main()
