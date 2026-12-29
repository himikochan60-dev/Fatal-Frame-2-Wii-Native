# Project Zero 2: PC Edition, the parts of others

The program is free software under the GNU General Public License 3 (`LICENSE-GPL-3.0.txt`), built on [reuc-recomp](https://github.com/solleo95/reuc-recomp) (GPL-3.0).
The source code of this version: https://github.com/ChunchunQ/projectzero2wii-pcport
It contains no files of the game: those come from the player's own disc.

| Part | Used for | Licence |
|---|---|---|
| [reuc-recomp](https://github.com/solleo95/reuc-recomp) | translator, runtime, renderer | GPL-3.0, `LICENSE-GPL-3.0.txt` |
| [SDL3](https://github.com/libsdl-org/SDL) | window, input, sound | zlib, `SDL3.txt` |
| [Dear ImGui](https://github.com/ocornut/imgui), stb_truetype | F1 panel, letters | MIT, `imgui.txt` |
| [stb_image](https://github.com/nothings/stb) | pictures | MIT / public domain, `stb.txt` |
| [miniz](https://github.com/richgel999/miniz), [nlohmann/json](https://github.com/nlohmann/json) | PNG files, settings of the base | MIT, `miniz.txt`, `nlohmann-json.txt` |
| [SMAA](https://github.com/iryoku/smaa) | anti-aliasing | MIT, `SMAA.txt` |
| [nodtool](https://github.com/encounter/nod) (`tools/nodtool.exe`) | reads the player's disc image; a program of its own | MIT / Apache-2.0, `nodtool.txt` |
| [Fondamento](https://fonts.google.com/specimen/Fondamento) | letters of the first window | SIL OFL 1.1, `Fondamento-OFL.txt` |
| [NVIDIA Streamline](https://github.com/NVIDIAGameWorks/Streamline), DLSS, Reflex (`sl.*.dll`, `nvngx_*.dll`, `NvLowLatencyVk.dll`) | DLSS, frame generation, low latency | NVIDIA's, `NVIDIA-*.txt` |
| [AMD FidelityFX SDK](https://github.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK) (`amd_fidelityfx_dx12.dll`) | FSR | MIT, `AMD-FidelityFX.txt` |
| Microsoft Visual C++ runtime (`msvcp140*.dll`, `vcruntime140*.dll`) | needed by Windows programs | Microsoft's redistributable files |

NVIDIA, GeForce RTX, DLSS and Reflex are trademarks of NVIDIA Corporation. AMD, FidelityFX and FSR are trademarks of Advanced Micro Devices, Inc.
