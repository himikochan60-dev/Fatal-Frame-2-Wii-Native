<div align="center">

# Project Zero 2: PC Edition

**The Wii game as a native Windows program: up to 4K and 240 fps, the Camera Obscura on your mouse, and an album of the photographs players send from the game.**

[Download](https://nobkonline.com/projectzero2wii-pcport/how-to-play/) · [Releases](../../releases) · [Spirit Album](https://nobkonline.com/projectzero2wii-pcport/album/)

![The title screen](https://nobkonline.com/assets/zero2/art/cont.jpg?v=1)

</div>

**To play, take the zip from [nobkonline.com](https://nobkonline.com/projectzero2wii-pcport/how-to-play/) or from [Releases](../../releases), and from nowhere else.** It has everything: sign-in with a free NOBK.Online account, the Spirit Album, the Ghost List, achievements, the F1 panel and update notices. You need your own European disc of *Project Zero 2: Wii Edition* as a disc image. No game files are here or in the download, and we cannot help you find them.

## What it adds

- The Camera Obscura on the mouse; everything that asked for a shaken remote is a shake of the mouse, or E pressed again and again
- 30 to 240 fps while the game keeps its own speed, up to 4K, wide screens, DLSS, FSR, anti-aliasing
- Autosave and Continue, a list of what you still miss, 28 achievements
- A free camera, and a photo album kept on your PC and, if you like, shared on nobkonline.com
- Every key and button can be changed; pictures of the right ones for keyboard, Xbox and PlayStation controllers
- F1 while you play: every setting changes at once

| | |
|---|---|
| ![Camera Obscura](https://nobkonline.com/assets/zero2/art/cam.jpg?v=1) | ![Free camera](https://nobkonline.com/assets/zero2/art/photo.jpg?v=1) |
| ![What you still miss](https://nobkonline.com/assets/zero2/art/coll.jpg?v=1) | ![F1 panel](https://nobkonline.com/assets/zero2/art/f1.jpg?v=1) |

**DLSS 5** needs an RTX card and NVIDIA's own file `nvngx_dlssnr.dll` beside the game; it is not in the download.

## Build it yourself

Windows 10 or 11, Visual Studio 2022 or newer with C++, [LLVM](https://llvm.org) (clang-cl), CMake, Ninja, Python 3 and [Slang](https://github.com/shader-slang/slang) 2026.1.

1. Unpack your disc (`nodtool extract <image> disc`, or let the released game do it: its folder `game`).
2. Configure once with the translator only, build it, and turn your `main.dol` into C++:
   ```
   cmake -S . -B build-tool -G Ninja -DCMAKE_BUILD_TYPE=Release -DPZ2_TOOL_ONLY=ON -DCMAKE_C_COMPILER=clang-cl -DCMAKE_CXX_COMPILER=clang-cl
   ninja -C build-tool translator
   python pz2/project/translate.py build-tool/tools/translator/translator.exe disc/sys/main.dol
   ```
3. Build the game:
   ```
   cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_COMPILER=clang-cl -DCMAKE_CXX_COMPILER=clang-cl -DUC_SLANGC=<slang>/bin/slangc.exe
   ninja -C build pz2
   ```
   `cmake` also needs the Vulkan headers and `vulkan-1.lib` (the Vulkan SDK has both). `pz2/release/package.ps1` makes the folder players get.

## Where things are

`common`, `runtime`, `renderer`, `tools`: the base, [reuc-recomp](https://github.com/solleo95/reuc-recomp) by solleo95 (commit `d5b1cc6`), with our changes marked `[PZ2]`. `pz2`: everything of this game. `pz2/nobk`: the F1 panel, sign-in and updates.
Pictures made from the game (window before the game, Steam art) are not in the repository; the program builds and runs without them.

## Licence

GPL-3.0 (`LICENSE`), as the base. Other people's parts: `pz2/release/THIRD_PARTY_NOTICES.md`. The DLLs of NVIDIA and AMD are their own, under their own terms.
This is a fan project, not connected with Nintendo or KOEI TECMO; the game's name and pictures belong to their owners.

Found a hole in the security of the program or of nobkonline.com? Please write to iletisim@nobkonline.com instead of opening an issue.
