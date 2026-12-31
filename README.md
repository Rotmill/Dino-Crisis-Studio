# Dino Crisis ME Studio

A mod tool for [Dino Crisis - Modern Edition](../../../Dino-Crisis-Modern-Edition). Opens your Dino Crisis disc image, shows the game's characters, rooms, textures, sounds and videos, exports them as ordinary files (models as glTF, FBX or OBJ) and builds your changes into the game's mods folder. The running game picks the changes up by itself.

**Download:** `DinoCrisisME_Studio.zip` on the [Releases](../../releases) page.

## Use

1. Install Dino Crisis ME 1.09.
2. Unpack the studio anywhere. Inside the game folder the studio finds the game's mods folder by itself, elsewhere it asks for it once.
3. Run `DinoCrisisME_Studio.exe` and open your Dino Crisis disc image (Track 1 `.bin` or `.cue`). USA v1.1 is best: the game's tables (items, doors, codes) are read on it only.

Windows 10 or 11, 64-bit, OpenGL 3.3.

## Mods

Each mod in its own folder: `mods\<name>\` with the game's folders inside (textures, characters, rooms...). The game reads every mod that is on; a file two mods have is taken from the lower one in the list.

The button with the mod's name at the top opens the window **Mods**: on and off, order, New, Rebuild, and what the mod changes in the game. Save writes into the highlighted line.

To install a mod, put its folder into `mods`. To give yours away, copy its folder (Open folder).

## Build

- Visual Studio 2022 or newer (C++17), CMake 3.20 or newer
- SDL2 2.30.3 development package for Visual C++ (`SDL2-devel-2.30.3-VC.zip`), unpacked to `../sdl2-msvc/SDL2-2.30.3` next to this folder, or pass `-DSDL2_DIR_ROOT=<path>`

```
cmake -S . -B build -A x64
cmake --build build --config Release
```

Output: `build\Release\DinoCrisisME_Studio.exe` and the command-line `DinoCrisisME_Studio_cli.exe`.

## Licence

MIT (`LICENSE`). Libraries: `THIRD-PARTY.txt` (SDL2, Dear ImGui, nlohmann/json, stb, ufbx, xxHash).

Dino Crisis belongs to Capcom. This is a fan tool, not made or endorsed by Capcom, and nothing of the game is inside. What you export stays Capcom's: share only what you made yourself.
