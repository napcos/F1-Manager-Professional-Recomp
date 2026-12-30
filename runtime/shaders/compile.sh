#!/bin/sh
# Writes spirv.inc and rays.inc, which hold the compiled shaders. Run this after changing
# one of them. Needs glslc (package "shaderc" on Arch Linux, "glslc" on Ubuntu).
set -e
cd "$(dirname "$0")"
{
    echo "// Made by compile.sh. Do not edit."
    for file in screen.vert smooth.frag edges.frag enlarge.frag finish.frag scene.vert scene.frag; do
        name=${file%.*}
        [ "$file" != scene.vert ] || name=scene_corners
        echo "constexpr std::uint32_t ${name}_shader[] = {"
        glslc --target-env=vulkan1.0 -O -mfmt=num -o - "$file"
        echo "};"
    done
} > spirv.new
mv spirv.new spirv.inc

# Only for graphics cards with ray tracing, which all have Vulkan 1.2.
{
    echo "// Made by compile.sh. Do not edit."
    for file in trace.comp light.comp smooth_light.comp compose.comp; do
        echo "constexpr std::uint32_t ${file%.*}_shader[] = {"
        glslc --target-env=vulkan1.2 -O -mfmt=num -o - "$file"
        echo "};"
    done
} > rays.new
mv rays.new rays.inc
