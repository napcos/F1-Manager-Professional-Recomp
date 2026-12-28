#!/bin/sh
# Writes spirv.inc, which holds the compiled shaders. Run this after changing
# one of them. Needs glslc (package "shaderc" on Arch Linux, "glslc" on Ubuntu).
set -e
cd "$(dirname "$0")"
{
    echo "// Made by compile.sh. Do not edit."
    for file in screen.vert smooth.frag edges.frag enlarge.frag finish.frag; do
        echo "constexpr std::uint32_t ${file%.*}_shader[] = {"
        glslc --target-env=vulkan1.0 -O -mfmt=num -o - "$file"
        echo "};"
    done
} > spirv.new
mv spirv.new spirv.inc
