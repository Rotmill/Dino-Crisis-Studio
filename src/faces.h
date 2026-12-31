// 25.12.2026 (S191, GitHub issue 43: a modder's HD face goes back to the game's low resolution while it blinks and talks; the player:
// "low-res faces - something must be handed to the studio, so that it becomes possible"): the contours of the animated faces. The mod
// moves the eyes, the brows and the mouth of eight people by contours drawn over their textures (Regina, Gail, Rick, Kirk, Tom, the two
// scientists, the woman of ST50C) - the mod's own drawing, nothing of the game. For a face picture of a mod the game needs them too:
//   Export of the model: characters\<model>\face_<id>.json - the contours, face_<id>.png - the face with them drawn, the points numbered
//   (the PNG of the export folder under them: a changed picture, changed points show at the next Export);
//   the mod: the same file in its characters\<model>\. Changed - a line of textures\index.txt for the game: face <id> <costume> <path
//   from textures>. The game (since 25.12.2026) makes the frames of the eyes and the mouth at the picture's size by them (dc_facehd.h); a face
//   file, the list and the pictures changed while it runs are taken at once
// A face is known by its texture's content (texture_window_key), so on every disc that has it, in any room
// 25.12.2026 (S192): the section Faces edits the same files (face_shape.h, ui_faces.cpp)
#pragma once
#include <atomic>
#include <functional>
#include <map>
#include <string>
#include <vector>

#include "content.h"
#include "convert_report.h"
#include "convert_tex.h"
#include "face_shape.h"
#include "library.h"

namespace dc {

struct FaceDef {
    const char* id;           // as the mod names its face files
    int u0, v0, w, h;         // the face's window on the texture page: the contours are in its texels
    int costumes;             // the textures of it the game has (one drawing fits them all)
    uint64_t key[4];          // the content of each (texture_window_key)
    double ax, ay, aa;        // the axis between the left and the right half
    const char* shapes;       // JSON: part -> its contours -> points [x, y, corner]
    bool still = false;       // nothing of it moves in the game (her eyes are shut, she does not talk): the picture is shown whole, its contours are of no use
};
struct FaceHit { const FaceDef* def = nullptr; int costume = 0; int crop = 0; };   // crop: which of the model's textures has it
std::vector<FaceHit> faces_on(const Vram& v, const std::vector<TexCrop>& crops);
const FaceDef* face_of_name(const fs::path& p);   // face_<id>.json - the face; none: another file
bool has_face_files(const fs::path& dir);
const std::vector<const FaceDef*>& face_defs();   // the eight
FaceShape face_game(const FaceDef& f);            // the mod's own contours of it (one drawing for every costume)

// (S192) a face file: its costumes; false - err says what is wrong. And the text of one: the axis - the first costume's
bool face_file_shapes(const fs::path& p, std::map<int, FaceShape>& out, std::string& err);
std::string face_text(const FaceDef& f, const std::string& model, const std::map<int, FaceShape>& costumes, const std::string& texture);
// a costume's contours into a mods folder: into the file that has the costume already, else characters\<model>\face_<id>.json (the other
// costumes there stay); the game's own - out of every file. bin takes away a file with nothing changed left (and one that does not read, when
// it is the one to be written). at - the file; false - err says why
bool face_put(const fs::path& mods, const FaceDef& f, int costume, const FaceShape& s, const std::string& model, const std::string& texture,
              const std::function<bool(const fs::path&)>& bin, fs::path& at, std::string& err);

// what of a face file is not as the mod has it: a costume, its parts ("brow, mouth"). false: not read, err - why
struct FaceChange { const FaceDef* def = nullptr; int costume = 0; std::string parts; };
bool face_file_changes(const fs::path& p, std::vector<FaceChange>& out, std::string& err);

// Export: the files of the faces the model i wears, next to it (one already there stays, the picture is drawn by it). A face an earlier
// model of the same character wears is there: one thing in one place
int export_faces(Disc& d, const Library& lib, int i, const fs::path& dir);
// (S192) every face of every costume on this disc, once: the first model that wears it (its folder has the files), its texture - the
// k-th of the part of that file. Reads the files of the people's models (a second or so)
struct FaceSlot { const FaceDef* def = nullptr; int costume = 0, actor = -1; TexCrop crop; const DiscFile* f = nullptr; int part = -1, k = -1; };
std::vector<FaceSlot> face_slots(Disc& d, const Library& lib, const std::atomic<bool>* stop = nullptr);
// the model of the catalog a face file belongs to (its folder under characters\); empty - no such face on this disc
std::string face_model(Disc& d, const Library& lib, const FaceDef& f, int costume);

// (S192) the face files of a mods folder, characters\*\face_<id>.json, in the order they are taken: of two with a costume changed the first
std::vector<fs::path> face_file_list(const fs::path& mods);
// the lines of the changed face files of a mods folder; notes - what is wrong with the others
TexIndexTail face_index_tail(const fs::path& mods, std::vector<std::string>* notes = nullptr);
void convert_faces(const fs::path& mods, ConvertReport& rep);   // Rebuild mod: after convert_ui_textures

// the command line: faces <image> [<mods folder>] - who has which face, the folder's lines
int faces_cli(Disc& d, int argc, char** argv);

}  // namespace dc
