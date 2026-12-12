// The men's walk and run of the play_as heroes (02.11.2026, CHEATS_SPEC.md: the player's decisions 02.11 night, "for the men -
// a man's walk and run: his own if it is on the disc, else another man's; for the women - Regina's"). Regina's walk and run
// (CORE and the weapon sets) get the legs of a man's two-step cycle, resampled by phase onto her motion: one animation per
// motion of hers in the hero's glTF, rotation channels of the pelvis and both legs only (index.txt "anim ... legs").
#pragma once
#include <memory>

#include "library.h"

namespace dc {

struct HeroMan { int chr = -1, v = 0; std::string name; };   // a male hero: Library::chars, cheat.play_as, his folder word

struct HeroWalksData;
class HeroWalks {
public:
    HeroWalks();
    ~HeroWalks();
    // Regina's walk and run, every man's cycles: his own motions (his rooms' sets) and the scene motions his rooms' scripts
    // play on him; false - nothing to do (notes say why)
    bool prepare(Disc& d, const Library& lib, const std::vector<HeroMan>& men);
    // the man's animations added to his glTF (Exporter::write_model's); lines - index.txt "anim" lines, notes - its comments
    // (without '#'); false - the glTF not changed, err says why
    bool write(const HeroMan& man, const fs::path& gltf, std::vector<std::string>& lines, std::vector<std::string>& notes,
               std::string& err) const;
    std::vector<std::string> notes;    // index.txt comments of the pack (without '#'): the format, the legs, Regina's motions
    std::vector<std::string> report;   // report lines of prepare
private:
    std::unique_ptr<HeroWalksData> d_;
};

}  // namespace dc
