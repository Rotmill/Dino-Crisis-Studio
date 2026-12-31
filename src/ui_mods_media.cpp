// 02.11.2026 (STUDIO_REVIEW_1101 item 20, the rest; player 01.11: "the editor window should show the applied mods: if I replaced a
// model, the editor shows the replaced model; textures too, and so on"). The pictures and sounds of the selection as the game
// takes them from mods (mods_scan.h looks at the folders in its own thread):
// - a file of the game replaced as it is (dc_mods.c mod_open): its pictures, video memory, samples and songs;
// - a screen from PNG (screens\index.txt, by the key of the game's pixels: the raster draws the PNG over the blit);
// - a sample from WAV (by its ADPCM bytes; mono at its own rate), a song from WAV (44100 Hz stereo), an XA channel from WAV
//   (stereo at the channel's rate), the sound of a movie from its MP4 (the frames here stay the game's).
// The same "Mods" toggle in the corner and M as the 3D views (S187: on a texture and the Interface pages too - mods_switch); when the game takes it from mods, one short line names the file
// (the tooltip: its path and how; a click opens its folder). Only the view: the files stay as they are.
#include <imgui.h>
#include <imgui_internal.h>

#include <algorithm>
#include <cstring>

#include "../deps/stb/stb_image.h"
#include "i18n.h"
#include "mp4.h"
#include "synth.h"
#include "ui.h"

namespace dc {

namespace {

bool is_media(Kind k) { return k == K_IMAGE || k == K_UPLOAD || k == K_VRAM || k == K_SAMPLE || k == K_SONG || k == K_XA || k == K_VIDEO; }

const char* kind_word(Kind k) {
    switch (k) {
    case K_IMAGE: return "image";
    case K_UPLOAD: return "upload";
    case K_VRAM: return "vram";
    case K_SAMPLE: return "sample";
    case K_SONG: return "song";
    case K_XA: return "xa";
    default: return "video";
    }
}

template <class M, class K> const MvFile* find_in(const M& mp, const K& k) {
    auto it = mp.find(k);
    return it == mp.end() ? nullptr : &it->second;
}

// a WAV as the game reads it (dc_mods.c wav_load): PCM 8 / 16 / 24 bit or float 32 (WAVE_FORMAT_EXTENSIBLE too), 1-8 channels
bool wav_read(const fs::path& p, std::vector<int16_t>& pcm, int& ch, int& rate, std::string& err) {
    pcm.clear();
    Bytes b;
    if (!read_file(p, b)) { err = "cannot be read"; return false; }
    if (b.size() < 44 || b.size() > (256u << 20) || memcmp(b.data(), "RIFF", 4) || memcmp(b.data() + 8, "WAVE", 4)) { err = "not a WAV"; return false; }
    int fmt = 0, nch = 0, bits = 0, sr = 0;
    const uint8_t* data = nullptr;
    uint32_t dlen = 0;
    for (size_t o = 12; o + 8 <= b.size();) {
        uint32_t cl = le32(&b[o + 4]);
        const uint8_t* c = &b[o + 8];
        if (o + 8 + cl > b.size()) cl = (uint32_t)(b.size() - o - 8);
        if (!memcmp(&b[o], "fmt ", 4) && cl >= 16) {
            fmt = le16(c); nch = le16(c + 2); sr = (int)le32(c + 4); bits = le16(c + 14);
            if (fmt == 0xFFFE && cl >= 26) fmt = le16(c + 24);   // WAVE_FORMAT_EXTENSIBLE: its sub-format
        } else if (!memcmp(&b[o], "data", 4)) {
            data = c;
            dlen = cl;
        }
        o += 8 + (size_t)cl + (cl & 1);
    }
    if (!data || nch < 1 || nch > 8 || sr <= 0 || !((fmt == 1 && (bits == 8 || bits == 16 || bits == 24)) || (fmt == 3 && bits == 32))) {
        err = strfmt("WAV format %d, %d bit, %d channels: the game does not read it", fmt, bits, nch);
        return false;
    }
    const uint32_t bps = (uint32_t)bits / 8u, fr = dlen / (bps * (uint32_t)nch);
    pcm.resize((size_t)fr * (size_t)nch);
    for (size_t i = 0; i < pcm.size(); i++) {
        const uint8_t* q = data + i * bps;
        int v;
        if (fmt == 3) {
            float f;
            memcpy(&f, q, 4);
            f = !(f >= -1.0f) ? -1.0f : f > 1.0f ? 1.0f : f;
            v = (int)(f * 32767.0f);
        } else if (bits == 8) v = ((int)q[0] - 128) << 8;
        else if (bits == 16) v = (int16_t)le16(q);
        else v = (int)((int32_t)((uint32_t)q[0] << 8 | (uint32_t)q[1] << 16 | (uint32_t)q[2] << 24) >> 16);
        pcm[i] = (int16_t)v;
    }
    ch = nch;
    rate = sr;
    return true;
}

// channels and rate as the game converts them (dc_mods.c pcm_convert: linear; into mono - the average of the channels)
std::vector<int16_t> pcm_conv(const std::vector<int16_t>& in, int ch, int from, int ch_out, int to) {
    if (ch == ch_out && from == to) return in;
    const size_t frames = in.size() / (size_t)std::max(1, ch);
    const size_t on = (size_t)((double)frames * to / from);
    std::vector<int16_t> o(on * (size_t)ch_out);
    const double step = (double)from / to;
    for (size_t i = 0; i < on; i++) {
        const double s = (double)i * step;
        const size_t a = std::min((size_t)s, frames - 1), b = a + 1 < frames ? a + 1 : a;
        const double f = s - (double)a;
        for (int c = 0; c < ch_out; c++) {
            double va = 0, vb = 0;
            if (ch_out == 1 && ch > 1) {
                for (int k = 0; k < ch; k++) { va += in[a * ch + k]; vb += in[b * ch + k]; }
                va /= ch;
                vb /= ch;
            } else {
                const int cc = c < ch ? c : ch - 1;
                va = in[a * ch + cc];
                vb = in[b * ch + cc];
            }
            o[i * ch_out + c] = (int16_t)std::clamp(va + (vb - va) * f, -32768.0, 32767.0);
        }
    }
    return o;
}

// a screen's picture k as the game blits it: the k-th block of 320x240 16-bit pixels (TITLE's has 64 bytes before; content.cpp)
const RamBlock* screen_block(const FileContent& c, int k) {
    int n = 0;
    for (const RamBlock& b : c.blocks)
        if (b.data.size() == 153600 || b.data.size() == 153664) {
            if (n == k) return &b;
            n++;
        }
    return nullptr;
}

}  // namespace

// 08.11.2026 (S23): Replace... checks a WAV the way the game will read it
bool mods_wav_read(const fs::path& p, std::vector<int16_t>& pcm, int& ch, int& rate, std::string& err) { return wav_read(p, pcm, ch, rate, err); }

// the file of the game the game reads from mods instead of the disc's (mod_open), parsed as the studio parses a file; read once
// per stamp, the last few kept (a stream - raw sectors - is not read here)
const FileContent* App::mods_native(const DiscFile& f) {
    if (!mv_scan_ || f.stream) return nullptr;
    const MvFile* mf = find_in(mv_scan_->files, upper(f.name));
    if (!mf) return nullptr;
    const std::string k = upper(f.name);
    auto it = mv_native_.find(k);
    if (it != mv_native_.end() && it->second.first == mf->stamp) return it->second.second.get();
    if (mv_native_.size() >= 4) mv_native_.clear();
    Bytes raw;
    auto c = std::make_shared<FileContent>();
    if (!read_file(mf->file, raw) || !analyze_raw(disc_, f, std::move(raw), *c)) c.reset();
    mv_native_[k] = {mf->stamp, c};
    return c.get();
}

// the files of mods the media view was built from: the file of the game itself, then what its picture or sound is looked up by
// (no scan yet - as an empty one: nothing to build again when it comes with nothing)
std::string App::mods_media_sig() {
    if (!sel_.f || !view_mods_ || (set_.mods.empty() && set_.base.empty())) return "off";
    static const MvScan none{};
    const MvScan& s = mv_scan_ ? *mv_scan_ : none;
    const MvMedia& m = mv_media_;
    auto one = [](const MvFile* f) { return f ? f->rel + strfmt("@%016llx;", (unsigned long long)f->stamp) : std::string("-;"); };
    std::string r = one(find_in(s.files, upper(sel_.f->name)));
    if (m.look == 1) r += one(find_in(s.screens, std::make_tuple(320, 240, m.key)));
    else if (m.look == 2) r += one(find_in(s.samples, std::make_pair(m.key, m.n)));
    else if (m.look == 3) r += one(find_in(s.songs, m.key));
    else if (m.look == 4) r += one(find_in(s.xa, std::make_pair(m.stem, m.ch)));
    else if (m.look == 5) r += one(find_in(s.movies, m.stem));
    return r;
}

// build_selection, after the game's own picture or sound: what the game takes from mods instead (the toggle on)
void App::mods_media_apply(FileContent& c) {
    if (!sel_.f || !is_media(sel_.k)) return;
    const int ow = mv_media_.w, oh = mv_media_.h;
    mv_media_ = MvMedia();
    MvMedia& m = mv_media_;
    m.sel = sel_;
    const DiscFile& f = *sel_.f;
    const bool on = view_mods_ && !(set_.mods.empty() && set_.base.empty());
    const MvScan* s = on ? mv_scan_.get() : nullptr;
    const FileContent* nc = s ? mods_native(f) : nullptr;   // the file of the game from mods, as it is
    const MvFile* nat = s ? find_in(s->files, upper(f.name)) : nullptr;
    auto take = [&](const MvFile& mf, const std::string& what) { m.state = 1; m.file = mf; m.what = what; };
    auto bad = [&](const MvFile& mf, const std::string& err) { m.state = -1; m.file = mf; m.err = err; };
    const char* as_is = T("The file of the game, replaced as it is", "Файл игры, заменённый целиком");
    auto wav = [&](const MvFile& w, int ch_out, int to) {   // to 0: at the WAV's own rate
        std::vector<int16_t> pcm;
        int ch = 0, rate = 0;
        std::string err;
        if (!wav_read(w.file, pcm, ch, rate, err)) { bad(w, err); return; }
        pcm_ = pcm_conv(pcm, ch, rate, ch_out, to ? to : rate);
        pcm_ch_ = ch_out;
        pcm_rate_ = to ? to : rate;
        std::string what = strfmt(T("WAV %d Hz, %d ch", "WAV %d Гц, каналов: %d"), rate, ch);
        if (ch_out == 1 && ch > 1) what += T(" (the game mixes it to mono)", " (игра сведёт в моно)");
        if (ch_out == 2 && (ch != 2 || rate != pcm_rate_)) what += strfmt(T(" (the game plays it at %d Hz, stereo)", " (игра сыграет на %d Гц, стерео)"), pcm_rate_);
        take(w, what);
    };
    switch (sel_.k) {
    case K_IMAGE: {
        if (sel_.a < 0 || sel_.a >= (int)c.images.size()) break;
        const ImagePart& gi = c.images[(size_t)sel_.a];
        const FileContent* eff = &c;
        if (nc && sel_.a < (int)nc->images.size()) {
            const ImagePart& im = nc->images[(size_t)sel_.a];
            if (im.w != gi.w || im.h != gi.h || im.rgba != gi.rgba) {
                set_image(im.w, im.h, im.rgba.data());
                take(*nat, as_is);
            }
            eff = nc;
        }
        if (f.cat != "screens") break;
        const RamBlock* b = screen_block(*eff, sel_.a);
        if (!b) b = screen_block(c, sel_.a);
        if (!b) break;
        m.look = 1;   // the raster: a PNG of screens\index.txt over the blit of these pixels
        m.key = mv_screen_key(&b->data[b->data.size() - 153600]);
        if (const MvFile* png = s ? find_in(s->screens, std::make_tuple(320, 240, m.key)) : nullptr) {
            Bytes pb;
            int w = 0, h = 0, n = 0;
            unsigned char* px = read_file(png->file, pb) ? stbi_load_from_memory(pb.data(), (int)pb.size(), &w, &h, &n, 4) : nullptr;
            if (px) {
                set_image(w, h, (const uint32_t*)px);
                stbi_image_free(px);
                take(*png, strfmt(T("Screen picture %d x %d (screens\\index.txt)", "Картинка экрана %d x %d (screens\\index.txt)"), w, h));
            } else bad(*png, "not a picture the game reads");
        }
        break;
    }
    case K_UPLOAD:
        if (nc && sel_.a >= 0 && sel_.a < (int)c.uploads.size() && sel_.a < (int)nc->uploads.size()) {
            const Upload& u = c.uploads[(size_t)sel_.a];
            const Upload& v = nc->uploads[(size_t)sel_.a];
            std::vector<uint32_t> a, b;
            c.vram.decode_raw15(u.x, u.y, u.w, u.h, a);
            nc->vram.decode_raw15(v.x, v.y, v.w, v.h, b);
            if (a != b) {
                set_image(v.w, v.h, b.data());
                take(*nat, as_is);
            }
        }
        break;
    case K_VRAM:
        if (nc && nc->vram.px != c.vram.px) {
            std::vector<uint32_t> px;
            nc->vram.decode_raw15(0, 0, 1024, 512, px);
            set_image(1024, 512, px.data());
            take(*nat, as_is);
        }
        break;
    case K_SAMPLE: {
        // a sample of a bank and the key the game finds it by: its ADPCM bytes from its start to its end block
        auto smp = [&](const FileContent& x, const VabSample*& vs, std::pair<uint64_t, uint32_t>& key) {
            if (sel_.a < 0 || sel_.a >= (int)x.banks.size()) return false;
            const SoundBank& sb = x.banks[(size_t)sel_.a];
            if (sel_.b < 0 || sel_.b >= (int)sb.vab.samples.size() || sb.body_entry < 0 || sb.body_entry >= (int)x.ents.size()) return false;
            const DatEntry& be = x.ents[(size_t)sb.body_entry];
            if ((size_t)be.offset + be.size > x.raw.size()) return false;
            vs = &sb.vab.samples[(size_t)sel_.b];
            key = mv_sample_key(&x.raw[be.offset], be.size, vs->off);
            return true;
        };
        const VabSample* gv = nullptr;
        const VabSample* nv = nullptr;
        std::pair<uint64_t, uint32_t> gk, nk;
        if (!smp(c, gv, gk)) break;
        std::pair<uint64_t, uint32_t> k = gk;
        if (nc && smp(*nc, nv, nk)) {
            k = nk;
            if (nk != gk) {
                pcm_ = nv->pcm;
                pcm_ch_ = 1;
                pcm_rate_ = sample_rate_for(*nv, f.cat != "sound\\bgm");
                take(*nat, as_is);
            }
        }
        m.look = 2;
        m.key = k.first;
        m.n = k.second;
        if (const MvFile* w = s ? find_in(s->samples, k) : nullptr) wav(*w, 1, 0);   // mono at its own rate: the sample's pitch
        break;
    }
    case K_SONG: {
        if (sel_.a < 0 || sel_.a >= (int)c.seqs.size()) break;
        const SeqData* q = &c.seqs[(size_t)sel_.a];
        if (nc && sel_.a < (int)nc->seqs.size()) {
            if (nc->seqs[(size_t)sel_.a].data != q->data) {
                SongPcm sp;
                if (render_song(*nc, sel_.a, sp)) {
                    pcm_ = std::move(sp.pcm);
                    pcm_ch_ = 2;
                    pcm_rate_ = 44100;
                    take(*nat, as_is);
                }
            }
            q = &nc->seqs[(size_t)sel_.a];
        }
        m.look = 3;
        m.key = song_key(q->data.data(), q->data.size());
        if (const MvFile* w = s ? find_in(s->songs, m.key) : nullptr) wav(*w, 2, 44100);
        break;
    }
    case K_XA: {
        if (sel_.a < 0 || sel_.a >= (int)c.xa.size()) break;
        const XaChannel& x = c.xa[(size_t)sel_.a];
        m.look = 4;
        m.stem = upper(f.stem);
        m.ch = x.chan;
        if (const MvFile* w = s ? find_in(s->xa, std::make_pair(m.stem, m.ch)) : nullptr) wav(*w, 2, x.rate);
        else if (nat) { m.state = 2; m.file = *nat; m.what = T("The game reads this file from mods (its sectors as they are); here: the disc's",
                                                              "Игра читает этот файл из модов (его секторы как есть); здесь - с диска"); }
        break;
    }
    case K_VIDEO: {
        m.look = 5;
        m.stem = upper(f.stem);
        if (const MvFile* mp = s ? find_in(s->movies, m.stem) : nullptr) {
            std::vector<int16_t> pcm;
            int ch = 0, rate = 0;
            std::string err;
            if (read_mp4_audio(mp->file, pcm, ch, rate, err)) {
                pcm_ = std::move(pcm);
                pcm_ch_ = ch;
                pcm_rate_ = rate;
                take(*mp, strfmt(T("MP4 instead of this movie: here its sound (%d Hz, %d ch) with the game's frames",
                                   "MP4 вместо этого ролика: здесь его звук (%d Гц, каналов: %d) с кадрами игры"), rate, ch));
            } else if (err == "no sound track") {
                m.state = 2;
                m.file = *mp;
                m.what = T("MP4 instead of this movie (no sound track: the game's sound); its frames are not shown here",
                           "MP4 вместо этого ролика (без звуковой дорожки: звук игры); его кадры здесь не показаны");
            } else bad(*mp, err);
        } else if (nat) {
            m.state = 2;
            m.file = *nat;
            m.what = T("The game reads this file from mods (its sectors as they are); here: the disc's",
                       "Игра читает этот файл из модов (его секторы как есть); здесь - с диска");
        }
        break;
    }
    default:
        break;
    }
    m.w = img_w_;
    m.h = img_h_;
    if (m.w != ow || m.h != oh) img_zoom_ = 0;   // another size (a bigger screen picture): fitted again
    m.sig = mods_media_sig();
}

// the media views, every frame before build_selection: a file of mods came, changed or went, or the toggle flipped - built again
void App::mods_media_tick() {
    if (!sel_.f || !is_media(sel_.k) || (set_.mods.empty() && set_.base.empty())) return;
    if (view_mods_) mv_want_frame_ = frame_no;   // the folders are looked at again about every 2 s while this shows (mods_rescan)
    if (built_ == sel_ && mv_media_.sel == sel_ && mods_media_sig() != mv_media_.sig) {
        built_ = Sel();
        audio_.stop();
        play_from_ = 0;
        vplay_ = false;
    }
    if (mods_probe_) mods_media_probe_write();
}

// the Mods toggle in the corner of a picture, sound or movie (as the 3D views; M too) and, when the game takes this one from
// mods, one short line: orange - shown or played here, grey - the game takes it but this view cannot show it, red - cannot be
// read (the game keeps its own). Its tooltip: the file and how; a click: its folder
void App::mods_media_corner(float x, float y) {
    if (set_.mods.empty() && set_.base.empty()) return;
    ImGuiIO& io = ImGui::GetIO();
    if (ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows) && !io.WantTextInput && !io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_M, false)) {
        view_mods_ = !view_mods_;
        view_mod_key_.clear();
    }
    const MvMedia& m = mv_media_;
    const bool tag = view_mods_ && m.state != 0 && m.sel == sel_;
    const std::string lbl = T("Mods", "Моды");
    // 02.11.2026 (b2 fixes, finding 21): what happens (the game keeps its own), why - in the tooltip
    const std::string tl = m.state == -1 ? std::string(T("From mods: not used (the game's own)", "Из модов: не берётся (родное игры)"))
                         : m.state == 2  ? std::string(T("From mods: not shown here", "Из модов: здесь не показан"))
                         : m.file.pack.empty() ? std::string(T("From mods", "Из модов"))
                                               : strfmt(T("From mods: %s", "Из модов: %s"), m.file.pack.c_str());
    const ImGuiStyle& st = ImGui::GetStyle();
    const float fh = ImGui::GetFrameHeight();
    float w = fh + st.ItemInnerSpacing.x + ImGui::CalcTextSize(lbl.c_str()).x + 4;
    if (tag) w += 10 + ImGui::CalcTextSize(tl.c_str()).x + st.FramePadding.x * 2;
    const ImVec2 t0(x + 6, y + 6), keep = ImGui::GetCursorScreenPos();
    ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(t0.x - 3, t0.y - 2), ImVec2(t0.x + w + 3, t0.y + fh + 2), IM_COL32(20, 22, 26, 170), 4.0f);
    ImGui::SetCursorScreenPos(t0);
    if (checkbox((lbl + "###viewmods").c_str(), &view_mods_)) view_mod_key_.clear();   // built again by mods_media_tick
    if (ImGui::IsItemHovered() && ImGui::BeginTooltip()) {
        std::string layers;
        for (auto& n : mv_layer_names_) layers += (layers.empty() ? "" : ", ") + n;
        if (!layers.empty()) ImGui::TextUnformatted(strfmt(T("From: %s", "Откуда: %s"), layers.c_str()).c_str());
        mods_scan_note();   // 02.11.2026 (b2 fixes, finding 1)
        ImGui::TextColored(ImVec4(0.62f, 0.62f, 0.62f, 1), "%s", T("As the game shows and plays them. Off - the game's own. M - on / off",
                                                                     "Как их покажет и сыграет игра. Выключено - родное игры. M - вкл. / выкл."));
        ImGui::EndTooltip();
    }
    if (tag) {
        ImGui::SameLine(0, 10);
        const ImVec4 col = m.state == 1 ? ImVec4(0.91f, 0.50f, 0.19f, 1) : m.state == 2 ? ImVec4(0.62f, 0.62f, 0.62f, 1) : ImVec4(1, 0.42f, 0.36f, 1);
        ImGui::PushStyleColor(ImGuiCol_Text, col);
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0, 0, 0, 0));   // a line on the dark corner (the theme's buttons are orange too)
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(1, 1, 1, 0.10f));
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(1, 1, 1, 0.18f));
        const bool hit = ImGui::SmallButton((tl + "###mvmedia").c_str());
        ImGui::PopStyleColor(4);
        if (ImGui::IsItemHovered()) {
            std::string tip = m.file.rel + "\n";
            tip += m.state == -1 ? strfmt(T("The game shows or plays its own: %s", "Игра покажет или сыграет родное: %s"), m.err.c_str()) : m.what;
            tip += T("\nClick: open its folder", "\nЩелчок: открыть его папку");
            ImGui::SetTooltip("%s", tip.c_str());
        }
        if (hit) open_in_explorer(m.file.file.parent_path());
    }
    // back where the view left it, as if the corner was not there (SetCursorScreenPos with no item after it - the end of the
    // picture view - is an error of Dear ImGui 1.92: "extend window boundaries")
    ImGui::GetCurrentWindow()->DC.CursorPos = keep;
}

// --mods-probe in a picture, sound or movie view (checks, --shot): what was looked up, what the view shows, the file the sound
// player plays (<shot>.media.txt; written when it changes)
void App::mods_media_probe_write() {
    if (shot_path.empty() || !sel_.f) return;
    const MvMedia& m = mv_media_;
    std::string r = strfmt("media: %s %s %d", sel_.f->name.c_str(), kind_word(sel_.k), sel_.a);
    if (sel_.k == K_SAMPLE) r += strfmt(":%d", sel_.b);
    r += strfmt("\nmods view: %s; look: %s", view_mods_ ? "on" : "off", mv_scan_ ? strfmt("%.1f ms", mv_scan_->ms).c_str() : "none yet");
    if (mv_scan_)
        r += strfmt(" (files %d, screens %d, samples %d, songs %d, xa %d, movies %d)", (int)mv_scan_->files.size(), (int)mv_scan_->screens.size(),
                    (int)mv_scan_->samples.size(), (int)mv_scan_->songs.size(), (int)mv_scan_->xa.size(), (int)mv_scan_->movies.size());
    if (mv_scan_) r += strfmt("; error \"%s\", index.txt lines left out %d", mv_scan_->err.c_str(), mv_scan_->skipped);   // 02.11.2026 (b2 fixes)
    r += "\nlayers:";
    for (auto& n : mv_layer_names_) r += " " + n;
    switch (m.look) {
    case 1: r += strfmt("\nlooked up by: screen key 320x240 %016llx", (unsigned long long)m.key); break;
    case 2: r += strfmt("\nlooked up by: sample bytes %016llx, %u bytes", (unsigned long long)m.key, m.n); break;
    case 3: r += strfmt("\nlooked up by: song key %016llx", (unsigned long long)m.key); break;
    case 4: r += strfmt("\nlooked up by: XA %s channel %d", m.stem.c_str(), m.ch); break;
    case 5: r += strfmt("\nlooked up by: movie %s", m.stem.c_str()); break;
    default: break;
    }
    static const char* const words[] = {"cannot be read", "the game's own", "from mods", "the game takes it, not shown here"};
    r += strfmt("\nstate: %s", words[std::clamp(m.state + 1, 0, 3)]);
    if (m.state) r += "\nfile: " + m.file.rel + (m.file.pack.empty() ? std::string() : " (pack " + m.file.pack + ")") + "\nhow: " + (m.state == -1 ? m.err : m.what);
    if (sel_.k == K_IMAGE || sel_.k == K_UPLOAD || sel_.k == K_VRAM) {
        r += strfmt("\nshows: %d x %d", img_w_, img_h_);
    } else {
        const size_t fr = pcm_.size() / (size_t)std::max(1, pcm_ch_);
        r += "\nsound player plays: " + (m.state == 1 ? path_u8(m.file.file) : std::string("the game's sound (") + sel_.f->name + ")");
        r += strfmt(", %d ch, %d Hz, %zu frames, %.2f s", pcm_ch_, pcm_rate_, fr, pcm_rate_ > 0 ? (double)fr / pcm_rate_ : 0.0);
        if (sel_.k == K_VIDEO) r += strfmt("\nframes: the game's (%d)", (int)vframes_.size());
    }
    r += "\n";
    if (r == mv_media_probe_text_) return;
    mv_media_probe_text_ = r;
    write_text(u8path(shot_path + ".media.txt"), r);
}

// 22.12.2026 (S187, the audit: "As the game | With the mod ... three independent switches -> one"): the Mods tick on a page with no 3D view
void App::mods_switch(const char* tip) {
    ImGuiIO& io = ImGui::GetIO();
    if (ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows) && !io.WantTextInput && !io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_M, false)) {
        view_mods_ = !view_mods_;
        view_mod_key_.clear();
    }
    if (checkbox("Mods###viewmods", &view_mods_)) view_mod_key_.clear();
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("%s", ((tip ? std::string(tip) + "\n" : std::string()) + "On - as the game shows it with your mods; off - the game's own (every page and view). M - on / off").c_str());
}

}  // namespace dc
