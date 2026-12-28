# Vulkan headers

From <https://github.com/KhronosGroup/Vulkan-Headers>, version 1.3.275, unchanged. Only the files that `runtime/gpu.cpp` and `runtime/window.cpp` include. License: Apache 2.0, see `LICENSE`.

They are here so that the program can be built without the Vulkan development files. It loads the Vulkan library of the system when it starts, and does without when there is none.
