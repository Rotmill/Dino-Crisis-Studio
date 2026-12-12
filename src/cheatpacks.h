// The cheat packages the game reads (02.11.2026, CHEATS_SPEC.md "the main session's answer 02.11 evening" and "the player's
// decisions 02.11 night"; player: "the studio makes the packages of kinds and NPCs, and the game picks them up"). Nothing of
// them ships with the mod or the installer: the studio builds them on the player's machine from his disc (the Cheats window, the
// CLI "cheatpacks"), USA v1.1 only like all the cheats. They live in <game>\mods\_cheats\ - no mod.json there (not a package:
// the game puts its files into its view under _cheats\, no file of the game is replaced from there) and no index.txt at its
// root (the game's mesh scan reads mods\<folder>\index.txt as bodies, dc_meshrep.cpp scan_all). Each pack is made again from
// nothing on every build, its own folder only (02.11.2026: in <pack>.new, put in place only whole - a build that fails or is
// cancelled keeps the pack there was):
//   play_as\   - the heroes of cheat.play_as: index.txt, <hero>\<hero>.gltf (+ .bin, PNG) - the model of a person of the disc
//   dino_kind\ - the enemy kinds of cheat.dino_kind (a later task)
#pragma once
#include <atomic>
#include <functional>

#include "library.h"

namespace dc {

struct CheatPacksReport {
    std::vector<std::string> lines;   // what was made, what not and why (English ASCII: the CLI prints them, the window shows them)
    int heroes = 0, skipped = 0, errors = 0;   // play_as: hero lines written, persons not used (why - in lines), errors
    bool refused = false;             // not the disc the cheats are for: nothing written
    bool cancelled = false;           // stopped: the pack being made is removed again
    fs::path dir;                     // <game>\mods\_cheats
};
// done of total steps and what is being made now (a hero's name); called from the building thread
using CheatPacksProgress = std::function<void(int done, int total, const std::string& what)>;

fs::path cheatpacks_dir(const fs::path& game);         // <game>\mods\_cheats
// the disc is the one the cheats are for - Dino Crisis USA v1.1 (the game's own check of its program, dc_cheats.c); else why
bool cheatpacks_disc_ok(Disc& d, std::string& why);
// the disc image the studio window opened last (its settings.json), else the installer's (studio.json next to the studio's
// programs); empty - none known
std::string cheatpacks_last_image();
// every pack again from nothing under <game>\mods\_cheats (game - a folder with DinoCrisisME.exe, cheats_game_dir). lib - the
// app's ready catalog; nullptr - built here (~2 s). Any thread; progress and cancel may be empty. false - not made (refused,
// cancelled, an error): rep says why; true with rep.skipped - made, some persons not used
bool cheatpacks_build(Disc& d, const Library* lib, const fs::path& game, CheatPacksReport& rep,
                      const CheatPacksProgress& progress = nullptr, const std::atomic<bool>* cancel = nullptr);

}  // namespace dc
