# NVIDIA DLSS

There is no code of NVIDIA here. With `-DF1_DLSS=ON`, `cmake/Dlss.cmake` downloads five headers and a small static library of the [NVIDIA DLSS SDK](https://github.com/NVIDIA/DLSS), version 310.9.16, into the build directory, and links the game with them. They are under [NVIDIA's own license](https://github.com/NVIDIA/DLSS/blob/v310.9.16/LICENSE.txt), which whoever builds with that option accepts. `LICENSE-EXCEPTION.md` in the main directory allows the combination with our code.

The network itself is a file that players download with the launcher. `NOTICES.txt` lists the software of others in it.
