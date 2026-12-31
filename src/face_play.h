// 25.12.2026 (S192): what the game makes of a face's picture and its contours - the frames of the eyes and of the mouth at the picture's
// size. The frames are computed by the game's own code (dc_facehd.h, dc_facehd.cpp - copies out of the game's sources, byte for byte: the
// build checks it), so the section Faces shows what the game will. Here: its two threads (a picture with new contours is prepared for a
// moment, a frame is quick) and the life of a face as the game has it - glances, blinking, speech, emotions. No window here
#pragma once
#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "content.h"
#include "face_shape.h"

namespace dc {

struct FaceDef;

// the picture of a face's texture, any size: the texel (x, y) of the face's window is the pixel ((x + ox) * sx, (y + oy) * sy) of it
struct FacePicture {
    std::vector<uint8_t> rgba;
    int w = 0, h = 0;
    double ox = 0, oy = 0, sx = 1, sy = 1;
};
// where it is read from (on the player's thread: a big PNG takes a while): the picture of mods, or the game's own texture (file empty)
struct FaceSource {
    uint64_t id = 0;                         // another one - read again
    fs::path file;
    std::shared_ptr<const TexCrop> crop;     // the texture on the page
    int u0 = 0, v0 = 0, w = 0, h = 0;        // the face's window there
};

// dx, dy (texels), lid, widen, squint, droop, pupil, the brows: inner end, middle, outer end | jaw, lift, wide, pucker, press, flat, upper
// teeth, lower teeth, tongue, smile
struct FacePose {
    float eyes[10] = {0, 0, 0, 0, 0, 0, 1, 0, 0, 0};
    float mouth[10] = {};
    bool operator==(const FacePose& o) const {
        for (int i = 0; i < 10; i++)
            if (eyes[i] != o.eyes[i] || mouth[i] != o.mouth[i]) return false;
        return true;
    }
};

constexpr int kFaceEmotions = 10;   // calm, surprise, fear, anger, sadness, joy, worry, resolve, pain, smirk
const char* face_emotion(int i);
// the face still: a look (texels), a blink 0..1, the mouth open 0..1, an emotion of a strength 0..1 - each face has its own (face app)
FacePose face_pose(const FaceDef& f, float dx, float dy, float lid, float open, int emotion, float strength);
// the face alive at the second t, as the game moves it: it looks about, blinks, says a phrase; the emotion over it
FacePose face_live(const FaceDef& f, double t, bool talk, int emotion, float strength);

class FacePlayer {
public:
    FacePlayer() = default;
    ~FacePlayer();
    static bool can();   // the game's code is in this build
    // the picture and the contours to show, by a key: another key - prepared anew (of several asked in a row the last one only)
    void set(uint64_t key, const FaceSource& src, const FaceShape& shape);
    void pose(const FacePose& p);
    struct Rect { int x = 0, y = 0, w = 0, h = 0; };
    struct Frame {
        uint64_t key = 0;                    // of set()
        std::shared_ptr<const FacePicture> pic;   // the whole picture (null - it did not read)
        bool ok = false;                     // false: these contours are not enough for it (an iris, the opening of an eye...)
        Rect eyes, mouth;                    // pixels of the picture; empty - it has none
        std::vector<uint8_t> e, m;           // RGBA of them
        double built_ms = 0, frame_ms = 0;
    };
    bool take(Frame& f);                     // a frame newer than the last one taken
    bool building() const { return want_ != have_; }
    void stop();

private:
    struct Rig;
    void build_loop();
    void frame_loop();
    std::mutex mu_;
    std::condition_variable cv_;
    std::thread builder_, framer_;
    bool quit_ = false;
    FaceSource src_;
    FaceShape shape_;
    std::atomic<uint64_t> want_{0}, have_{0};
    std::shared_ptr<const Rig> rig_;
    FacePose pose_;
    uint64_t pose_n_ = 1;
    Frame out_;
    bool fresh_ = false;
};

}  // namespace dc
