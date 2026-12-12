#include "ui.h"

#include <chrono>

#include <SDL_syswm.h>
#include <imgui.h>
#include <imgui_internal.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <set>

#include "gltf.h"
#include "anim_packs.h"
#include "i18n.h"
#include "placement.h"
#include "script.h"
#include "synth.h"
#include "ui_names.h"
#include "unpack.h"

#ifdef _WIN32
#include <shellapi.h>
#include <shlobj.h>
#include <shobjidl.h>
#endif

namespace dc {

// ---------------------------------------------------------------- диалоги Windows
static HWND hwnd_of(SDL_Window* w) {
    SDL_SysWMinfo info;
    SDL_VERSION(&info.version);
    if (w && SDL_GetWindowWMInfo(w, &info)) return info.info.win.window;
    return nullptr;
}

static std::string run_dialog(SDL_Window* w, bool folder, const wchar_t* title, const std::string& start) {
    std::string out;
    if (tour_dialog(out)) return out;   // 16.11.2026 (S75): a tour (checks) answers itself
    IFileOpenDialog* dlg = nullptr;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_ALL, IID_PPV_ARGS(&dlg)))) return out;
    DWORD opt = 0;
    dlg->GetOptions(&opt);
    dlg->SetOptions(opt | FOS_FORCEFILESYSTEM | (folder ? FOS_PICKFOLDERS : FOS_FILEMUSTEXIST));
    if (title) dlg->SetTitle(title);
    if (!folder) {
        COMDLG_FILTERSPEC spec[] = {{L"Dino Crisis (*.bin, *.cue, *.iso)", L"*.bin;*.cue;*.iso"}, {L"*.*", L"*.*"}};
        dlg->SetFileTypes(2, spec);
    }
    if (!start.empty()) {
        IShellItem* si = nullptr;
        fs::path p = u8path(start);
        if (!fs::is_directory(p)) p = p.parent_path();
        if (SUCCEEDED(SHCreateItemFromParsingName(p.wstring().c_str(), nullptr, IID_PPV_ARGS(&si)))) {
            dlg->SetFolder(si);
            si->Release();
        }
    }
    if (SUCCEEDED(dlg->Show(hwnd_of(w)))) {
        IShellItem* it = nullptr;
        if (SUCCEEDED(dlg->GetResult(&it))) {
            PWSTR p = nullptr;
            if (SUCCEEDED(it->GetDisplayName(SIGDN_FILESYSPATH, &p))) {
                out = fs::path(p).u8string();
                CoTaskMemFree(p);
            }
            it->Release();
        }
    }
    dlg->Release();
    return out;
}

std::string pick_image_dialog(SDL_Window* w) {
    return run_dialog(w, false, g_lang == LANG_RU ? L"Образ диска Dino Crisis" : L"Dino Crisis disc image", "");
}
std::string pick_folder_dialog(SDL_Window* w, const char* title, const std::string& start) {
    std::wstring t = fs::u8path(title).wstring();
    return run_dialog(w, true, t.c_str(), start);
}
// 31.10.2026: an HD texture pack as it was downloaded - its archive
std::string pick_archive_dialog(SDL_Window* w, const std::string& start) {
    std::string out;
    if (tour_dialog(out)) return out;   // (S75)
    IFileOpenDialog* dlg = nullptr;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_ALL, IID_PPV_ARGS(&dlg)))) return out;
    DWORD opt = 0;
    dlg->GetOptions(&opt);
    dlg->SetOptions(opt | FOS_FORCEFILESYSTEM | FOS_FILEMUSTEXIST);
    dlg->SetTitle(g_lang == LANG_RU ? L"Архив HD-пака текстур" : L"The HD texture pack's archive");
    COMDLG_FILTERSPEC spec[] = {{L"zip, rar, 7z", L"*.zip;*.rar;*.7z;*.tar;*.tgz;*.tar.gz;*.tar.xz;*.tar.bz2"}, {L"*.*", L"*.*"}};
    dlg->SetFileTypes(2, spec);
    if (!start.empty()) {
        fs::path p = u8path(start);
        if (!fs::is_directory(p)) p = p.parent_path();
        IShellItem* si = nullptr;
        if (fs::is_directory(p) && SUCCEEDED(SHCreateItemFromParsingName(p.wstring().c_str(), nullptr, IID_PPV_ARGS(&si)))) {
            dlg->SetFolder(si);
            si->Release();
        }
    }
    if (SUCCEEDED(dlg->Show(hwnd_of(w)))) {
        IShellItem* it = nullptr;
        if (SUCCEEDED(dlg->GetResult(&it))) {
            PWSTR r = nullptr;
            if (SUCCEEDED(it->GetDisplayName(SIGDN_FILESYSPATH, &r))) {
                out = fs::path(r).u8string();
                CoTaskMemFree(r);
            }
            it->Release();
        }
    }
    dlg->Release();
    return out;
}
// 11.11.2026 (S37n): the game Test in game starts - DinoCrisisME.exe, or a .bat that starts it (the dev's run_dc_hle.bat); a
// shortcut picked gives what it points at (the dialog follows links)
std::string pick_game_dialog(SDL_Window* w, const std::string& start) {
    std::string out;
    if (tour_dialog(out)) return out;   // (S75)
    IFileOpenDialog* dlg = nullptr;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_ALL, IID_PPV_ARGS(&dlg)))) return out;
    DWORD opt = 0;
    dlg->GetOptions(&opt);
    dlg->SetOptions(opt | FOS_FORCEFILESYSTEM | FOS_FILEMUSTEXIST);
    dlg->SetTitle(L"The game Test in game starts: DinoCrisisME.exe or a .bat");
    COMDLG_FILTERSPEC spec[] = {{L"The game (*.exe, *.bat, *.cmd, a shortcut)", L"*.exe;*.bat;*.cmd;*.lnk"}, {L"*.*", L"*.*"}};
    dlg->SetFileTypes(2, spec);
    if (!start.empty()) {
        std::error_code ec;
        fs::path p = u8path(start);
        if (!fs::is_directory(p, ec)) p = p.parent_path();
        IShellItem* si = nullptr;
        if (fs::is_directory(p, ec) && SUCCEEDED(SHCreateItemFromParsingName(p.wstring().c_str(), nullptr, IID_PPV_ARGS(&si)))) {
            dlg->SetFolder(si);
            si->Release();
        }
    }
    if (SUCCEEDED(dlg->Show(hwnd_of(w)))) {
        IShellItem* it = nullptr;
        if (SUCCEEDED(dlg->GetResult(&it))) {
            PWSTR r = nullptr;
            if (SUCCEEDED(it->GetDisplayName(SIGDN_FILESYSPATH, &r))) {
                out = fs::path(r).u8string();
                CoTaskMemFree(r);
            }
            it->Release();
        }
    }
    dlg->Release();
    return out;
}
// 31.10.2026: the CSV table of All texts - where to save it (a name offered), or which one to read
std::string pick_csv_dialog(SDL_Window* w, bool save, const std::string& start) {
    std::string out;
    if (tour_dialog(out)) return out;   // (S75)
    IFileDialog* dlg = nullptr;
    if (FAILED(CoCreateInstance(save ? CLSID_FileSaveDialog : CLSID_FileOpenDialog, nullptr, CLSCTX_ALL, IID_PPV_ARGS(&dlg)))) return out;
    DWORD opt = 0;
    dlg->GetOptions(&opt);
    dlg->SetOptions(opt | FOS_FORCEFILESYSTEM | (save ? FOS_OVERWRITEPROMPT : FOS_FILEMUSTEXIST));
    const bool ru = g_lang == LANG_RU;
    dlg->SetTitle(save ? (ru ? L"Сохранить тексты в таблицу CSV" : L"Save the texts as a CSV table")
                       : (ru ? L"Таблица CSV с текстами" : L"A CSV table of texts"));
    COMDLG_FILTERSPEC spec[] = {{L"CSV (*.csv)", L"*.csv"}, {L"*.*", L"*.*"}};
    dlg->SetFileTypes(2, spec);
    dlg->SetDefaultExtension(L"csv");
    fs::path p = u8path(start);
    if (save) dlg->SetFileName(!start.empty() && !fs::is_directory(p) ? p.filename().wstring().c_str() : L"dino_crisis_texts.csv");
    if (!start.empty()) {
        if (!fs::is_directory(p)) p = p.parent_path();
        IShellItem* si = nullptr;
        if (fs::is_directory(p) && SUCCEEDED(SHCreateItemFromParsingName(p.wstring().c_str(), nullptr, IID_PPV_ARGS(&si)))) {
            dlg->SetFolder(si);
            si->Release();
        }
    }
    if (SUCCEEDED(dlg->Show(hwnd_of(w)))) {
        IShellItem* it = nullptr;
        if (SUCCEEDED(dlg->GetResult(&it))) {
            PWSTR r = nullptr;
            if (SUCCEEDED(it->GetDisplayName(SIGDN_FILESYSPATH, &r))) {
                out = fs::path(r).u8string();
                CoTaskMemFree(r);
            }
            it->Release();
        }
    }
    dlg->Release();
    return out;
}
void open_in_explorer(const fs::path& p) { ShellExecuteW(nullptr, L"open", p.wstring().c_str(), nullptr, nullptr, SW_SHOWNORMAL); }

// 08.11.2026 (S23, D9 "Replace - yes"): the file Replace... puts in place of the game's - kind 1 a model, 2-4 a picture, 5-7 a
// sound, 8 a movie (ui_replace.cpp RepTarget)
std::string pick_replace_dialog(SDL_Window* w, int kind, const std::string& start) {
    std::string out;
    if (tour_dialog(out)) return out;   // (S75)
    IFileOpenDialog* dlg = nullptr;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_ALL, IID_PPV_ARGS(&dlg)))) return out;
    DWORD opt = 0;
    dlg->GetOptions(&opt);
    dlg->SetOptions(opt | FOS_FORCEFILESYSTEM | FOS_FILEMUSTEXIST);
    const bool model = kind == 1, pic = kind >= 2 && kind <= 4, snd = kind >= 5 && kind <= 7;
    dlg->SetTitle(model ? L"Your model instead of the game's" : pic ? L"Your picture instead of the game's"
                  : snd ? L"Your sound instead of the game's" : L"Your movie instead of the game's");
    COMDLG_FILTERSPEC ms[] = {{L"Models (*.gltf, *.glb, *.fbx, *.obj)", L"*.gltf;*.glb;*.fbx;*.obj"}, {L"*.*", L"*.*"}};
    COMDLG_FILTERSPEC ps[] = {{L"Pictures (*.png, *.jpg, *.bmp, *.tga, *.webp, *.dds)", L"*.png;*.jpg;*.jpeg;*.bmp;*.tga;*.webp;*.dds"}, {L"*.*", L"*.*"}};
    COMDLG_FILTERSPEC ss[] = {{L"WAV (*.wav)", L"*.wav"}, {L"*.*", L"*.*"}};
    COMDLG_FILTERSPEC vs[] = {{L"MP4 (*.mp4)", L"*.mp4"}, {L"*.*", L"*.*"}};
    dlg->SetFileTypes(2, model ? ms : pic ? ps : snd ? ss : vs);
    if (!start.empty()) {
        fs::path p = u8path(start);
        std::error_code ec;
        if (!fs::is_directory(p, ec)) p = p.parent_path();
        IShellItem* si = nullptr;
        if (fs::is_directory(p, ec) && SUCCEEDED(SHCreateItemFromParsingName(p.wstring().c_str(), nullptr, IID_PPV_ARGS(&si)))) {
            dlg->SetFolder(si);
            si->Release();
        }
    }
    if (SUCCEEDED(dlg->Show(hwnd_of(w)))) {
        IShellItem* it = nullptr;
        if (SUCCEEDED(dlg->GetResult(&it))) {
            PWSTR r = nullptr;
            if (SUCCEEDED(it->GetDisplayName(SIGDN_FILESYSPATH, &r))) {
                out = fs::path(r).u8string();
                CoTaskMemFree(r);
            }
            it->Release();
        }
    }
    dlg->Release();
    return out;
}

// 08.11.2026 (S23): a file of the mod into the Recycle Bin (Replace and Revert to game: it can be taken back from there)
bool to_recycle_bin(const fs::path& p) {
    std::error_code ec;
    if (!fs::exists(p, ec)) return true;
    std::wstring from = fs::absolute(p, ec).wstring();
    if (from.empty()) from = p.wstring();
    from.push_back(L'\0');   // the list ends with two zeros
    SHFILEOPSTRUCTW op{};
    op.wFunc = FO_DELETE;
    op.pFrom = from.c_str();
    op.fFlags = FOF_ALLOWUNDO | FOF_NOCONFIRMATION | FOF_SILENT | FOF_NOERRORUI;
    const int r = SHFileOperationW(&op);
    return r == 0 && !op.fAnyOperationsAborted && !fs::exists(p, ec);
}

// ---------------------------------------------------------------- звук
Audio::~Audio() {
    if (dev_) SDL_CloseAudioDevice(dev_);
}

void Audio::play(const std::vector<int16_t>& pcm, int ch, int rate, double from_sec) {
    if (!dev_) {
        SDL_AudioSpec want{}, have{};
        want.freq = 44100; want.format = AUDIO_S16SYS; want.channels = 2; want.samples = 2048;
        dev_ = SDL_OpenAudioDevice(nullptr, 0, &want, &have, SDL_AUDIO_ALLOW_FREQUENCY_CHANGE);
        if (!dev_) return;
        out_rate_ = have.freq;
    }
    SDL_ClearQueuedAudio(dev_);
    ch = std::max(1, ch);
    size_t frames = pcm.size() / ch;
    size_t start = (size_t)std::max(0.0, from_sec * rate);
    if (start >= frames) { total_ = 0; return; }
    double step = (double)rate / out_rate_;
    size_t outn = (size_t)((frames - start) / step);
    std::vector<int16_t> o(outn * 2);
    for (size_t i = 0; i < outn; i++) {
        double s = start + i * step;
        size_t a = (size_t)s;
        double fr = s - a;
        size_t b = std::min(a + 1, frames - 1);
        for (int c = 0; c < 2; c++) {
            int cc = ch == 2 ? c : 0;
            o[i * 2 + c] = (int16_t)(pcm[a * ch + cc] * (1 - fr) + pcm[b * ch + cc] * fr);
        }
    }
    total_ = o.size() * 2;
    from_ = (double)start / rate;
    SDL_QueueAudio(dev_, o.data(), (Uint32)total_);
    SDL_PauseAudioDevice(dev_, 0);
}

void Audio::stop() {
    if (dev_) SDL_ClearQueuedAudio(dev_);
    total_ = 0;
}
bool Audio::playing() const { return dev_ && total_ && SDL_GetQueuedAudioSize(dev_) > 0; }
double Audio::position() const {
    if (!dev_ || !total_) return from_;
    return from_ + (double)(total_ - SDL_GetQueuedAudioSize(dev_)) / (out_rate_ * 4.0);
}

// ---------------------------------------------------------------- настройки
void App::load_settings() {
    wchar_t* appdata = nullptr;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_RoamingAppData, 0, nullptr, &appdata))) {
        settings_dir_ = fs::path(appdata) / L"DinoCrisisME_Studio";   // 10.10: the modding copy is the main line now
        CoTaskMemFree(appdata);
    } else {
        settings_dir_ = fs::current_path();
    }
    std::error_code ec;
    fs::create_directories(settings_dir_, ec);
    Bytes b;
    if (read_file(settings_dir_ / "settings.json", b)) {
        try {
            json j = json::parse(b.begin(), b.end());
            set_.image = j.value("image", "");
            set_.base = j.value("base", "");
            set_.mods = j.value("mods", "");
            set_.lang = j.value("lang", -1);
            set_.model_format = std::max(0, std::min(2, j.value("model_format", 0)));
            set_.anim_pack = j.value("anim_pack", std::string("all"));
            set_.work = j.value("work", std::string());
            set_.texts_csv = j.value("texts_csv", std::string());
            set_.bake = j.value("bake", std::string());
            set_.game = j.value("game", std::string());   // 11.11.2026 (S37n): the game Test in game starts
            if (j.contains("ui") && j["ui"].is_object()) set_.ui = j["ui"];   // 07.11.2026: the panels' widths, the lists' heights
        } catch (...) {
        }
    }
    // рядом с игрой (установщик кладёт приложение в папку игры и studio.json с образом диска): mods — папка игры
    wchar_t exe[MAX_PATH];
    if (GetModuleFileNameW(nullptr, exe, MAX_PATH)) exe_dir_ = path_u8(fs::path(exe).parent_path());
    fs::path ed = u8path(exe_dir_);
    if (set_.image.empty() && read_file(ed / "studio.json", b)) {
        try {
            json j = json::parse(b.begin(), b.end());
            set_.image = j.value("image", "");
            if (set_.lang < 0 && j.count("lang")) set_.lang = j.value("lang", -1);
        } catch (...) {
        }
    }
    if (set_.mods.empty() && fs::is_directory(ed / "mods")) set_.mods = path_u8(ed / "mods");
    // 06.10.2026 (player: "the game installer and the mod studio go separately"): the studio is its own download; unpacked
    // into the game folder (its own subfolder) it still finds the game's mods
    if (set_.mods.empty() && fs::is_directory(ed.parent_path() / "mods") && fs::exists(ed.parent_path() / "DinoCrisisME.exe"))
        set_.mods = path_u8(ed.parent_path() / "mods");
    // 06.10.2026 (player: "everything must be in English"): the Studio interface is always English, whatever the system or
    // the installer language (--lang stays for tests)
    g_lang = LANG_EN;
}

// 07.11.2026: a window of Display's panel kept over the studio - owned by it (above it, minimized with it); win_owner - whose
void win_own(void* child, void* owner) {
    if (child && owner) SetWindowLongPtrW((HWND)child, GWLP_HWNDPARENT, (LONG_PTR)owner);
}
void* win_owner(void* w) {
    return w ? (void*)GetWindow((HWND)w, GW_OWNER) : nullptr;
}

void App::save_settings() {
    if (!shot_path.empty()) return;   // проверочные запуски настройки не трогают
    json j = {{"image", set_.image}, {"base", set_.base}, {"mods", set_.mods}, {"lang", g_lang}, {"model_format", set_.model_format},
              {"anim_pack", set_.anim_pack}, {"work", set_.work}, {"texts_csv", set_.texts_csv}, {"bake", set_.bake},
              {"game", set_.game}, {"ui", set_.ui}};
    write_text(settings_dir_ / "settings.json", j.dump(1));
}

// ---------------------------------------------------------------- старт
bool App::init(SDL_Window* win, int argc, char** argv) {
    win_ = win;
    load_settings();
    ImGui::GetIO().IniFilename = nullptr;   // раскладка окна фиксированная
    v3d_.init();
    std::string img;
    for (int i = 1; i < argc; i++) {
        std::string a = argv[i];
        // 09.11.2026 (S25): the new keys apart - the chain below is at MSVC's limit of nested blocks (C1061)
        if (a == "--play-probe" && i + 1 < argc) {   // 13.11.2026 (S57): --item display - each cutscene of the list played, its copies
            play_probe_ = argv[++i];
            continue;
        }
        if (a == "--lift-probe" && i + 1 < argc) {   // 14.11.2026 (S60): --select STxxx --item display - the layers' hides by the show above
            lift_probe_ = argv[++i];
            bake_over_ = u8path(lift_probe_) / "RoomBake";   // the probe's own copy of a RoomBake, never the real one
            calc_home_ = u8path(lift_probe_) / "calc";       // 10.12.2026 (S117): Ask the game's bakes and answers there, not the player's
            continue;
        }
        if (a == "--movecam-probe" && i + 1 < argc) {   // 02.12.2026 (S97): --select STxxx --item display - a moving camera in Edit Mesh
            mcam_probe_ = argv[++i];
            bake_over_ = u8path(mcam_probe_) / "RoomBake";   // the probe's own copy of a RoomBake, never the real one
            continue;
        }
        if (a == "--camsplit-probe" && i + 1 < argc) {   // 02.12.2026 (S98): --select STxxx --item display - the camera left, the studio right
            csplit_probe_ = argv[++i];
            bake_over_ = u8path(csplit_probe_) / "RoomBake";   // the probe's own copy of a RoomBake, never the real one
            continue;
        }
        if (a == "--cammerge-probe" && i + 1 < argc) {   // 03.12.2026 (S99): --select STxxx --item display - Edit Mesh's Cameras
            cmerge_probe_ = argv[++i];
            bake_over_ = u8path(cmerge_probe_) / "RoomBake";   // the probe's own copy of a RoomBake, never the real one
            continue;
        }
        if (a == "--doorwalk-probe" && i + 1 < argc) {   // 03.12.2026 (S100): --select ST10E --item display - through the doors walking
            dwalk_probe_ = argv[++i];
            bake_over_ = u8path(dwalk_probe_) / "RoomBake";   // the probe's own copy of a RoomBake, never the real one
            continue;
        }
        if (a == "--cutfill-probe" && i + 1 < argc) {   // 03.12.2026 (S102): --select ST10D --item display - Page through's static pieces
            cfill_probe_ = argv[++i];
            bake_over_ = u8path(cfill_probe_) / "RoomBake";   // the probe's own copy of a RoomBake, never the real one
            continue;
        }
        if (a == "--bakeview-probe" && i + 1 < argc) {   // 03.12.2026 (S103): --select ST105 --item display - Original as the game draws it baked
            bview_probe_ = argv[++i];
            bake_over_ = u8path(bview_probe_) / "RoomBake";   // the probe's own copy of a RoomBake, never the real one
            calc_home_ = u8path(bview_probe_) / "calc";       // (the review) Ask the game's bakes and answers there, not the player's
            continue;
        }
        if (a == "--packbake-probe" && i + 1 < argc) {   // 09.12.2026 (S116): --mods <a copy> --work <package> --select STxxx --item display
            pb_probe_ = argv[++i];                          // - (S118) Save's edits into the package's rooms, RoomBake not written
            bake_over_ = u8path(pb_probe_) / "RoomBake";   // the probe's own copy of a RoomBake, never the real one
            calc_home_ = u8path(pb_probe_) / "calc";       // Ask the game's bakes and answers there, not the player's
            pb_public_ = true;                              // 10.12.2026: first the public studio's way (the bakes into mods), then his
            continue;
        }
        if (a == "--emnoise-probe" && i + 1 < argc) {   // 10.12.2026 (S118): --base-exe <the game's exe> --mods <an empty folder> - every
            emn_probe_ = argv[++i];                       // room of that exe's pack: what a public studio's Save writes with no change
            bake_over_ = u8path(emn_probe_) / "RoomBake";   // the probe's own RoomBake (empty), never the real one
            calc_home_ = u8path(emn_probe_) / "calc";       // Ask the game's bakes and answers there, not the player's
            pb_public_ = true;                               // the public studio's way
            continue;
        }
        if (a == "--base-exe" && i + 1 < argc) {   // 10.12.2026 (S118): checks - the base of a public studio's rooms is that exe's pack
            base_exe_ = u8path(argv[++i]);           // (only read), not the game's beside the mods folder
            continue;
        }
        if (a == "--mods") mods_named_ = true;   // 09.12.2026 (S116): a check's package bake goes into the mods it names (the chain below takes them)
        if (a == "--smooth-probe" && i + 1 < argc) {   // 09.12.2026 (S113): --select ST113 --item display - the bake's smoothing in the views
            sm_probe_ = argv[++i];
            bake_over_ = u8path(sm_probe_) / "RoomBake";   // the probe's own copy of a RoomBake, never the real one
            calc_home_ = u8path(sm_probe_) / "calc";       // Ask the game's bakes and answers there, not the player's
            continue;
        }
        if (a == "--bakeview-cam" && i + 1 < argc) {   // 03.12.2026 (S103): the probe's camera by its number (ST100: 1)
            bview_cam_ = atoi(argv[++i]);
            continue;
        }
        if (a == "--bakeview-reg" && i + 1 < argc) {   // (S103) x,y,z: Regina there - a moving camera after her, as in his save
            bview_reg_ok_ = sscanf(argv[++i], "%f,%f,%f", &bview_reg_[0], &bview_reg_[1], &bview_reg_[2]) == 3;
            continue;
        }
        if (a == "--cutside-probe" && i + 1 < argc) {   // 06.12.2026 (S106): --select ST10D --item display - one-sided in Original and the bars
            cside_probe_ = argv[++i];
            bake_over_ = u8path(cside_probe_) / "RoomBake";   // the probe's own copy of a RoomBake, never the real one
            calc_home_ = u8path(cside_probe_) / "calc";       // (Ask the game is off for the run) its folder the probe's all the same
            continue;
        }
        if (a == "--sidesfor-probe" && i + 1 < argc) {   // 06.12.2026 (S106, the review): --select ST10D --item ptex:10000 - Sides for
            sfor_probe_ = argv[++i];
            bake_over_ = u8path(sfor_probe_) / "RoomBake";   // the probe's own copy of a RoomBake, never the real one
            calc_home_ = u8path(sfor_probe_) / "calc";       // its folder the probe's all the same
            continue;
        }
        if (a == "--piecepolys-probe" && i + 1 < argc) {   // 05.12.2026 (S104): --select ST103 --item display - a placed piece's polygons
            ppoly_probe_ = argv[++i];
            bake_over_ = u8path(ppoly_probe_) / "RoomBake";   // the probe's own copy of a RoomBake, never the real one
            calc_home_ = u8path(ppoly_probe_) / "calc";       // its build of the copies (piece_copies_of) there, not in the player's
            continue;
        }
        if (a == "--incam-probe" && i + 1 < argc) {   // 02.12.2026 (S96): --select STxxx --item display - In camera N of the Marks
            incam_probe_ = argv[++i];
            bake_over_ = u8path(incam_probe_) / "RoomBake";   // the probe's own copy of a RoomBake, never the real one
            continue;
        }
        if (a == "--incam-cam" && i + 1 < argc) {   // 06.12.2026 (S105): --incam-probe's camera by its number (a record of it without rules first)
            incam_cam_ = atoi(argv[++i]);
            continue;
        }
        if (a == "--scr-still") {   // 13.11.2026 (S54): --scr-probe's shot at the game's camera (the view not turned)
            scr_probe_still_ = true;
            continue;
        }
        if (a == "--scr-tick" && i + 1 < argc) {   // 13.11.2026 (S54): --scr-probe's look at that tick
            scr_probe_tick_ = atoi(argv[++i]);
            continue;
        }
        if (a == "--scr-go" && i + 1 < argc) {   // (S54) --scr-probe: Go on with the run's K-th flag (0 - the first)
            scr_probe_go_ = atoi(argv[++i]);
            continue;
        }
        if (a == "--find-probe" && i + 1 < argc) {   // Find in game - the index, a query of each kind, the jumps
            find_probe_ = argv[++i];
            continue;
        }
        if (a == "--tstate-probe" && i + 1 < argc) {   // 09.11.2026 (S26): the state of Test in game - the copy it starts from
            ts_probe_ = argv[++i];
            continue;
        }
        if (a == "--presets-probe" && i + 1 < argc) {   // 12.11.2026 (S41): presets of the Cheats window (with --cheats-game)
            pr_probe_ = argv[++i];
            show_cheats_ = true;
            continue;
        }
        if (a == "--repcheck-probe" && i + 1 < argc) {   // 12.11.2026 (S42): Replace... checks a model (with --select, --item, --mods)
            rc_probe_ = argv[++i];
            continue;
        }
        if (a == "--retarget-probe" && i + 1 < argc) {   // 12.11.2026 (S43): a skeleton of its own put on the game's bones
            rt_probe_ = argv[++i];
            continue;
        }
        if (a == "--collroom-probe" && i + 1 < argc) {   // 12.11.2026 (S44): Walls from your room... (with --select, --item coll, --mods)
            cr_probe_ = argv[++i];
            continue;
        }
        if (a == "--game" && i + 1 < argc) {   // 11.11.2026 (S37n): the game Test in game starts (an .exe or a .bat)
            set_.game = argv[++i];
            game_arg_ = true;
            continue;
        }
        if (a == "--test-dry" && i + 1 < argc) {   // 11.11.2026 (S37n): what Test in game would start written there, nothing started
            test_dry_ = argv[++i];
            continue;
        }
        if (a == "--folders") {   // 11.11.2026 (S37n): the Game and folders window open (--shot)
            show_folders_ = true;
            continue;
        }
        if (a == "--cams-walk" && i + 1 < argc) {   // 11.11.2026 (S37o): Regina of the Cameras view - Zones, drags, the arrows (--shot)
            cams_walk_ = argv[++i];
            continue;
        }
        if (a == "--map-probe" && i + 1 < argc) {   // 09.11.2026 (S27): the map of the game - rooms put, pictures, doors, keypads
            map_probe_ = argv[++i];
            room_map_req_ = true;
            continue;
        }
        if (a == "--split-probe" && i + 1 < argc) {   // 09.11.2026 (S29): --select STxxx --item display - the gap between the two views
            split_probe_ = argv[++i];
            continue;
        }
        if (a == "--list-probe" && i + 1 < argc) {   // 09.11.2026 (S31): --select STxxx --item display - the list of what runs
            list_probe_ = argv[++i];
            continue;
        }
        if (a == "--dec-probe" && i + 1 < argc) {   // 09.11.2026 (S28): --select STxxx --item display - the rules' decisions of its saves
            dec_probe_ = argv[++i];
            calc_.keep(true);   // the game's answers stay for zf_decisions.py to compare (settings folder calc\q)
            continue;
        }
        if (a == "--lights-probe" && i + 1 < argc) {   // 09.11.2026 (S32): --select STxxx --item lights - the lamps read, edited, saved, reverted
            lights_probe_ = argv[++i];
            bake_over_ = u8path(lights_probe_) / "RoomBake";   // 10.11.2026 (S36): Bake lights writes there, never into the real RoomBake
            continue;
        }
        if (a == "--lights-game-mod" && i + 1 < argc) {   // 10.11.2026 (S37j): with --lights-probe - As in the game with this lights.json as the mod's
            lights_game_mod_ = argv[++i];
            continue;
        }
        if (a == "--look-probe" && i + 1 < argc) {   // 12.11.2026 (S38h): --select STxxx --item lights - As in the game with each look
            look_probe_ = argv[++i];                  // of --look-set, a shot through each view of --look-cams (the real RoomBake, only read)
            continue;
        }
        if (a == "--look-set" && i + 1 < argc) {
            look_set_ = argv[++i];
            continue;
        }
        // 13.11.2026 (S50): Dynamic off (checks' shots; here, not in the else-if chain below: MSVC's limit of nested blocks).
        // 15.11.2026 (S65): --scene N and --step K (the scene over the view, gone in S54) are still taken with their numbers and
        // do nothing: an old check's command line starts as before. 16.11.2026 (S72): --coll-bake-probe <dir> the same way (Bake
        // collision is gone)
        if ((a == "--scene" || a == "--step" || a == "--coll-bake-probe") && i + 1 < argc) {
            ++i;
            continue;
        }
        if (a == "--no-dynamic") {
            view_dyn_ = false;
            continue;
        }
        if (a == "--disp-pick" && i + 1 < argc) {   // 13.11.2026 (S51, checks): Display picks the whole group <gp hex>
            disp_pick_req_ = (uint32_t)strtoul(argv[++i], nullptr, 16) & 0x1FFFFFu;
            continue;
        }
        if (a == "--look-cams" && i + 1 < argc) {
            look_cams_ = argv[++i];
            continue;
        }
        if (a == "--maptab-probe" && i + 1 < argc) {   // 11.11.2026 (S37r): the Map tab - Ctrl+M, its rows, the tabs, a block
            mtab_probe_ = argv[++i];
            mtab_probe_n_ = 0;
            continue;
        }
        if (a == "--zone-probe" && i + 1 < argc) {   // 10.11.2026 (S37c): --select STxxx --item doors - a zone's area dragged in the view
            zone_probe_ = argv[++i];
            continue;
        }
        if (a == "--yours-probe" && i + 1 < argc) {   // 10.11.2026 (S37c): the rooms the player baked - the tree's tags, the Room map
            yours_probe_ = argv[++i];
            bake_over_ = u8path(yours_probe_) / "RoomBake";   // a RoomBake the probe makes, never the real one
            continue;
        }
        if (a == "--ccam-pack" && i + 1 < argc) {   // (S22g) with --ccam-probe: that game's pack read (only read); 09.11.2026 (S32): it sat in a comment
            ccam_probe_exe_ = argv[++i];
            continue;
        }
        if (a == "--bake-view-probe" && i + 1 < argc) {   // 10.11 (S37h): --item zones - another page's room against Display's Modern
            bv_probe_ = argv[++i];
            continue;
        }
        if (a == "--no-view-bake") {   // 10.11 (S37h): the other pages' room whole, as before
            view_bake_ = false;
            continue;
        }
        if (a == "--out-probe" && i + 1 < argc) {   // 11.11 (S38a): --item display - Take out, a group's eye off (the chain below: at the compiler's limit)
            out_probe_ = argv[++i];
            continue;
        }
        if (a == "--obj-probe" && i + 1 < argc) {   // 11.11 (S38b): --item display on ST109 - the whole object, Delete, Ctrl+Z
            obj_probe_ = argv[++i];
            continue;
        }
        if (a == "--layer-probe" && i + 1 < argc) {   // 12.11 (S39): --item display - the pieces' layers
            layer_probe_ = argv[++i];
            bake_over_ = u8path(layer_probe_) / "RoomBake";   // 10.12.2026 (S117): the probe's own copy of a RoomBake, never the real one
            calc_home_ = u8path(layer_probe_) / "calc";       // Ask the game's bakes and answers there, not the player's
            continue;
        }
        if (a == "--scnpages-probe" && i + 1 < argc) {   // 12.11 (S48): --item display - the scene view's pages, room to room
            sp_probe_ = argv[++i];
            continue;
        }
        if (a == "--scnpages-room" && i + 1 < argc) {   // (S48) its second room (B)
            sp_room_ = argv[++i];
            continue;
        }
        if (a == "--shot" && i + 1 < argc) shot_path = argv[++i];
        else if (a == "--frames" && i + 1 < argc) shot_after = atoi(argv[++i]);
        else if (a == "--select" && i + 1 < argc) start_select_ = argv[++i];
        else if (a == "--item" && i + 1 < argc) start_item_ = argv[++i];
        else if (a == "--lang" && i + 1 < argc) g_lang = atoi(argv[++i]);
        else if (a == "--image" && i + 1 < argc) img = argv[++i];
        else if (a == "--base" && i + 1 < argc) set_.base = argv[++i];
        else if (a == "--mods" && i + 1 < argc) set_.mods = argv[++i];
        else if (a == "--do-export" && i + 1 < argc) do_export_ = argv[++i];
        else if (a == "--do-convert") do_convert_ = true;
        else if (a == "--hd-import" && i + 1 < argc) do_hd_import_.push_back(argv[++i]);   // 31.10: an HD texture pack, then Convert all
        else if (a == "--zip-check" && i + 2 < argc) { zip_req_dir_ = argv[++i]; zip_req_out_ = argv[++i]; show_packs_ = true; }   // 31.10
        else if (a == "--export-folder" && i + 1 < argc) do_export_folder_ = argv[++i];
        else if (a == "--export-pick") do_export_pick_ = true;
        else if (a == "--no-cull" || (a == "--view-look" && i + 1 < argc)) {   // (S37k) --view-look 0-3: the room's look (one branch:
            if (a == "--view-look") v3d_.look_mode = std::clamp(atoi(argv[++i]), 0, 3);   // the chain is at the compiler's limit)
            else no_cull_ = true;
        }
        else if (a == "--anim-open" && i + 1 < argc) anim_open_ = argv[++i];
        else if (a == "--anim-pack" && i + 1 < argc) set_.anim_pack = argv[++i];   // checking runs: settings stay untouched
        else if (a == "--filter" && i + 1 < argc) start_filter_ = argv[++i];
        else if (a == "--open" && i + 1 < argc) start_open_ = "," + std::string(argv[++i]) + ",";
        else if (a == "--skeleton") v3d_.skeleton = true;
        else if (a == "--edit-probe") edit_probe_ = true;
        else if ((a == "--pick-at" || a == "--pick-menu") && i + 1 < argc) {   // 01.11.2026 (4.2.10): a click at view px x,y (-1,-1 the middle)
            (a == "--pick-at" ? pick_probe_ : pick_menu_) = sscanf(argv[++i], "%f,%f,%f", &pick_probe_xy_[0], &pick_probe_xy_[1], &pick_probe_xy_[2]) >= 2;
        }
        else if (a == "--pick-alone" && i + 1 < argc)   // 02.11.2026 (4.2 rest, F12): --pick-at x,y, then the marked texture alone
            pick_probe_ = pick_alone_ = sscanf(argv[++i], "%f,%f", &pick_probe_xy_[0], &pick_probe_xy_[1]) == 2;
        else if (a == "--add-menu") add_menu_req_ = true;                   // 01.11: the Add here menu open (--shot)
        else if (a == "--add-menu-mark") add_menu_req_ = add_menu_mark_ = true;   // 01.11: the menu as on the picked mark (--edit-probe)
        else if (a == "--edit-menu") edit_menu_req_ = true;                 // 01.11: the Edit menu open (--shot)
        else if (a == "--mods-menu") mods_menu_req_ = true;                 // 08.11 (S17): the mods menu open (--shot)
        else if (a == "--state" && i + 1 < argc) state_req_ = atoi(argv[++i]);   // 01.11: the view shows state N of the room
        else if (a == "--add-find" && i + 1 < argc) { add_find_req_ = argv[++i]; add_menu_req_ = true; }
        else if (a == "--slow-mods") slow_mods_ = true;                     // 31.10: pictures of mods one per frame (--shot)
        else if (a == "--mods-view") view_mods_ = true;                     // 01.11 (item 20): the view with the mods' textures and models
        else if (a == "--no-mods-view") view_mods_ = false;                 // 01.11 (item 20): the game's own (to compare, --shot)
        else if (a == "--mods-probe") mods_probe_ = true;                   // 01.11 (item 20): what the view drew from mods, <shot>.mods.txt
        else if (a == "--look" && i + 1 < argc) look_on_ = sscanf(argv[++i], "%f,%f,%f", &look_[0], &look_[1], &look_[2]) == 3;
        else if (a == "--view-regina" && i + 1 < argc)   // 01.11.2026: View as Regina at x,y,z (game mm) facing degrees (--shot)
            regina_on_ = sscanf(argv[++i], "%f,%f,%f,%f", &regina_req_[0], &regina_req_[1], &regina_req_[2], &regina_req_[3]) == 4;
        else if ((a == "--view-cam" || a == "--view-cams-probe") && i + 1 < argc) {   // 01.11: the room through camera N of the game
            if (a == "--view-cam") view_cam_req_ = atoi(argv[++i]);                   // (--shot); (S37k) each camera, a shot of it
            else { vcam_probe_ = argv[++i]; vcam_probe_n_ = 0; }
        }
        else if (a == "--disp-probe" && i + 1 < argc) disp_probe_ = argv[++i];   // 06.11: --item display - Original, a mark, a cut, the bake there
        else if (a == "--fx-probe" && i + 1 < argc) fx_probe_ = argv[++i];        // 06.11: --item display - Pull, Push, Move, Two-sided, a box, a twin, the bake
        else if (a == "--calc-bake-probe" && i + 1 < argc) cb_probe_ = argv[++i];  // 08.11: --item display - the game's calculation with the bake
        else if (a == "--mod-probe" && i + 1 < argc) mod_probe_ = argv[++i];   // 08.11 (S20): Create New Mod, Name your mod
        else if (a == "--dz-probe" && i + 1 < argc) dz_probe_ = argv[++i];     // 08.11 (S21): the Doors and Zones panel, Game tables
        else if (a == "--room-view-probe" && i + 1 < argc) rv_probe_ = argv[++i];   // 08.11 (S22a): --item room - the picks of the room view
        else if (a == "--room-drawer" && i + 1 < argc) rd_probe_ = argv[++i];   // 08.11 (S22b): --item room - the Script's lines, its drawer
        else if (a == "--one-timeline" && i + 1 < argc) one_probe_ = argv[++i];   // 08.11 (S22b2): --item script --scn-sub N - one run, one playhead
        else if (a == "--layers-probe" && i + 1 < argc) lp_probe_ = argv[++i];   // 08.11 (S22c): --item room - the Cameras, Collision, Footsteps layers
        else if (a == "--room-add-probe" && i + 1 < argc) ra_probe_ = argv[++i];   // 08.11 (S22d): --item enemies - the "+", one menu, Add from any page
        else if (a == "--polish-probe" && i + 1 < argc) pl_probe_ = argv[++i];   // 08.11 (S22e): --item room - the drawer's and the Room tab's rows lit in the view, a click again, Ctrl in a drag, the titles' builds, the room's texts
        else if (a == "--ui-crawl" && i + 1 < argc) crawl_dir_ = argv[++i];   // 08.11 (S22f): --item room - real clicks on the Room tab (ui_crawl.cpp)
        else if (a == "--ccam-probe" && i + 1 < argc) ccam_probe_ = argv[++i];   // 08.11 (S22g): --item ccoll - the camera collision edited, saved, reverted
        else if (a == "--replace-probe" && i + 1 < argc) rep_probe_ = argv[++i];   // 08.11 (S23): the selection replaced by a file made for it, then reverted
        else if (a == "--mymod-probe" && i + 1 < argc) mm_probe_ = argv[++i];      // 09.11 (S24): My mod - its rows, Show, Revert
        else if (a == "--shot-size" && i + 1 < argc) ++i;   // 08.11 (S22e): main.cpp's (the window of a --shot run, WxH)
        else if (a == "--packs-probe" && i + 1 < argc) packs_probe_ = argv[++i];   // 08.11: --mods <test mods> - Merge rooms in the packages window
        else if (a == "--poly-probe" && i + 1 < argc) poly_probe_ = argv[++i];   // 10.11.2026 (S37): --select ST --item pieces - Polygon texture
        else if (a == "--piece-probe" && i + 1 < argc) piece_probe_ = argv[++i];   // 08.11: --select ST --item pieces - a piece of another room put, deleted, undone
        else if (a == "--stl-probe" && i + 1 < argc) stl_probe_ = argv[++i];   // 08.11: --select ST --item script --scn-sub N - the event's timeline
        else if (a == "--room-probe" && i + 1 < argc) room_probe_ = argv[++i];   // 08.11: --item enemies - the Room tab, a row, a click on models
        else if (a == "--twin-probe" && i + 1 < argc) tw_probe_ = argv[++i];      // 07.11: --item display - Page through whole, Show all, a click on twins, the choice
        else if (a == "--shot-probe" && i + 1 < argc) shot_probe_ = argv[++i];    // 07.11: --item display - the shots of a scene, a cut shape, a group's keys, the bake
        else if (a == "--scene-probe" && i + 1 < argc) scene_probe_ = argv[++i];  // 07.11: --item display - the scene view at each shot of the cutscene
        else if (a == "--rules-probe" && i + 1 < argc) rules_probe_ = argv[++i];  // 06.11: --item display - the rules' lists, `of` under its rule
        else if (a == "--scr-probe" && i + 1 < argc) scr_probe_ = argv[++i];     // 06.11 (R5/R6): --item display - the script tick by tick
        else if (a == "--scr-sub" && i + 1 < argc) scr_probe_sub_ = atoi(argv[++i]);
        else if (a == "--pop" && i + 1 < argc) {   // 06.11.2026: the views in their own windows from the start (checks)
            const std::string w = argv[++i];
            pop_req_ = w == "free" ? 1 : w == "scene" ? 2 : w == "both" ? 3 : w == "timeline" ? 4 : 0;   // (S22f: the Script's Timeline)
        }
        else if (a == "--pop-probe" && i + 1 < argc) pop_probe_ = argv[++i];   // 06.11.2026: with --shot, the real windows (main.cpp)
        else if (a == "--panel-probe" && i + 1 < argc) panel_probe_ = argv[++i];   // 07.11.2026: with --shot, Display's panel (ui_view.cpp)
        else if (a == "--grow-probe" && i + 1 < argc) grow_probe_ = argv[++i];   // 30.11.2026 (S94): with --shot, lists and windows stretched
        else if (a == "--cam-keys" && i + 1 < argc) cam_keys_ = atoi(argv[++i]);   // 02.11.2026 (4.2 batch1 F8): Ctrl+Shift+F, Ctrl+Z (--shot)
        else if (a == "--cam-probe" && i + 1 < argc) cam_probe_ = atoi(argv[++i]);   // 01.11.2026 (4.2.12): camera N moved, undone... (--shot)
        else if (a == "--door-lock") door_lock_probe_ = 1;   // 02.11.2026 (4.2 batch1 F14): the Lock list of the first door, open (--shot)
        else if (a == "--coll-clip-probe") coll_clip_probe_ = 1;   // 02.11.2026 (4.2 batch1 F10): Copy, Paste, Duplicate, Undo (--shot)
        else if (a == "--coll-probe") coll_probe_ = true;   // 01.11.2026 (4.2.13): a floor (a zone) moved, resized, undone, saved, built (--shot)
        else if (a == "--units-probe") units_probe_ = 1;   // 02.11.2026 (4.2.22): the position field typed into, saved, compared (--shot)
        else if (a == "--group-drag-probe") grp_probe_ = 1;   // 02.11.2026 (4.2 rest, b2b_wording): 3 enemies, the group's X and height dragged (--shot)
        else if (a == "--manip-probe" && i + 1 < argc) manip_arg_ = argv[++i];   // 02.11.2026 (item 23, S1.0): each handle of the view's manipulator (--shot)
        else if (a == "--text-line" && i + 1 < argc) { txj_text_ = atoi(argv[++i]); txj_probe_ = 1; }   // 02.11.2026 (b2b_wording): the line of room text N (--shot)
        else if (a == "--text-jump-probe") txj_click_ = true;   // 02.11.2026 (b2b_wording): with --text-line, its Edit in All texts clicked (--shot)
        else if (a == "--text-jump-back") txj_click_ = txj_back_ = true;   // 02.11.2026 (b2b fixes): and back by Alt+Left (--shot)
        else if (a == "--multi-probe") multi_probe_ = true;   // 02.11.2026 (4.2.15): a box picks 3, moved, turned, undone (--shot)
        else if (a == "--outline-probe" && i + 1 < argc) outline_probe_ = std::max(0, atoi(argv[++i]));   // 02.11.2026 (4.2 rest, F11): N picked, one hovered (--shot)
        else if (a == "--history-probe" && i + 1 < argc) history_probe_room_ = argv[++i];   // 02.11.2026 (4.2.19): 4 steps, the History window (--shot)
        else if (a == "--foreign-probe" && i + 1 < argc) foreign_probe_ = argv[++i];   // 01.11.2026 (4.2.14): kinds of ROOM[:actor],... added (--shot)
        else if (a == "--regina-at" && i + 1 < argc)   // 01.11.2026 (4.2.12): the Regina mark of the Cameras view at x,z (then to x2,z2)
            regina_probe_ = (regina_probe_n_ = sscanf(argv[++i], "%f,%f,%f,%f", &regina_probe_at_[0], &regina_probe_at_[1], &regina_probe_at_[2],
                                                      &regina_probe_at_[3])) >= 2;
        else if (a == "--packs" || a == "--mymod") {   // 15.11.2026 (S66): --mymod - the My mod window open (--shot); one branch
            if (a == "--packs") show_packs_ = true;     // for the two: the compiler takes no longer chain of else-if (C1061)
            else show_mymod_ = mm_want_ = true;
        }                       // 10.10: the mod packages window open (--shot)
        else if (a == "--cheats") show_cheats_ = true;                     // 01.11.2026 (item 21): the Cheats window open (--shot)
        else if (a == "--cheats-game" && i + 1 < argc) cheats_game_arg_ = argv[++i];   // 01.11: a test game folder for the cheats
        else if (a == "--cheats-groups" && i + 1 < argc) cheats_open_mask_ = atoi(argv[++i]);   // 01.11: its groups open (bits)
        else if (a == "--cheats-probe") { cheats_probe_ = 1; show_cheats_ = true; }   // 01.11: set, written, read back (--shot)
        else if (a == "--test-in-game") do_test_ = true;
        else if (a == "--test-here" && i + 1 < argc)   // 01.11.2026: Test in game from here at x,y,z (game mm), rot (4096)
            test_here_on_ = sscanf(argv[++i], "%f,%f,%f,%f", &test_here_arg_[0], &test_here_arg_[1], &test_here_arg_[2], &test_here_arg_[3]) == 4;
        else if (a == "--all-texts") start_texts_ = true;                   // 31.10: the All texts page (--shot)
        else if (a == "--room-map") room_map_req_ = true;                   // 01.11 (4.2.11): the room map page (--shot)
        else if (a == "--map-drop" && i + 1 < argc) { map_drop_req_ = argv[++i]; room_map_req_ = true; }   // 01.11: FROM,TO on the map
        else if ((a == "--door-probe" || a == "--door-pick-hold") && i + 1 < argc) {   // 01.11 (4.2.11): a door of --select led to <room>
            door_probe_hold_ = a == "--door-pick-hold";
            door_probe_to_ = argv[++i];
        }
        else if (a == "--texts-import" && i + 1 < argc) { tx_import_req_ = argv[++i]; start_texts_ = true; }
        else if (a == "--texts-filter" && i + 1 < argc) snprintf(tx_flt_, sizeof tx_flt_, "%s", argv[++i]);
        else if (a == "--texts-pick" && i + 1 < argc) tx_pick_req_ = argv[++i];   // a row by id, its editor open
        else if (a == "--scn-sel" && i + 1 < argc) scn_sel_req_ = argv[++i];
        else if (a == "--flagnames-probe") flag_probe_ = 1;   // 02.11.2026 (4.2.16): flags by name (<shot>.flagnames.txt)
        else if (a == "--names-probe") names_probe_ = 1;      // 02.11.2026 (4.2 rest, F16): rooms, pieces, keys by name (<shot>.names.txt)
        else if (a == "--hover-test") hover_test_ = true;     // 02.11.2026 (4.2 rest, F16): ImGui's mouse over Test in game (--shot)
        else if (a == "--table-edit-probe") tab_probe_ = 1;   // 02.11.2026 (4.2.18): a cell of each table edited, saved, built, undone (<shot>.tables.txt)
        else if (a == "--table-merge-probe") tab_merge_probe_ = 1;   // 02.11.2026 (4.2.18 rest): Save keeps the keys written by hand; built, read back (<shot>.merge.txt)
        else if (a == "--table-hist-probe") tab_hist_probe_ = 1;     // 02.11.2026 (4.2.18 rest): a table's step clicked in History, its row in view (<shot>.tabhist.txt)
        else if (a == "--table-cell" && i + 1 < argc) tab_cell_req_ = argv[++i];   // 02.11.2026 (4.2.18): ROW,KEY,VALUE of the picked table (--shot)
        else if (a == "--table-save") tab_save_req_ = true;   // 08.11.2026: the picked table saved (--shot)
        else if (a == "--table-more") tab_more_ = true;   // 02.11.2026 (4.2.18): the tables' More columns on (--shot)
        else if (a == "--table-filter" && i + 1 < argc) snprintf(tab_flt_, sizeof tab_flt_, "%s", argv[++i]);   // 02.11.2026 (4.2.18): (--shot)
        else if (a == "--flag-open" && i + 1 < argc) flag_probe_open_ = atoi(argv[++i]);   // 02.11.2026 (4.2.16): the N-th flag list open for the shot
        else if (a == "--scn-clip-sweep") scn_clip_sweep_ = true;   // 01.11: copy and duplicate every line of the script (checks)
        else if (a == "--scn-add-scene" && i + 1 < argc) scn_add_req_ = std::string(argv[++i]) == "leap" ? 1 : 0;
        else if (a == "--scn-blocks-probe") scn_blk_probe_ = 1;   // 02.11.2026 (4.2.17): each ready block added, built, read back (<shot>.scn_blocks.txt)
        else if (a == "--scn-blocks-menu") scn_blk_menu_req_ = true;   // 02.11.2026 (4.2.17): "+ Add" of the Script view open (--shot)
        else if (a == "--scn-block-form" && i + 1 < argc) scn_blk_form_req_ = atoi(argv[++i]);   // 02.11.2026 (4.2.17): the form of block N open (--shot)
        else if (a == "--scn-music-probe") scn_mus_probe_ = 1;   // 02.11.2026 (4.2 rest, 17f): room music blocks added, read back, played (<shot>.scn_music.txt)
        else if (a == "--scn-chance-del-probe") scn_chdel_probe_ = 1;   // 02.11.2026 (4.2 rest, b2b): a chance block deleted with its lines (<shot>.scn_chance_del.txt)
        else if (a == "--steps-sound-probe") steps_snd_probe_ = 1;   // 02.11.2026 (4.2 rest, F15): each material's step sound, zone 0 picked (<shot>.steps_sound.txt)
        else if (a == "--scn-probe-key" && i + 1 < argc) scn_probe_key_ = argv[++i];
        else if (a == "--scn-drag-probe" && i + 1 < argc) scn_probe_ = sscanf(argv[++i], "%f,%f", &scn_probe_d_[0], &scn_probe_d_[1]) == 2;   // 14.10: the scenario line to pick (its fields below)
        else if (a == "--scn-sub" && i + 1 < argc) scn_sub_req_ = atoi(argv[++i]);   // 10.10: the scenario event to show                   // 10.10: press Test in game for the picked room (checks)
        else if (a == "--work" && i + 1 < argc) set_.work = argv[++i];     // 10.10: the package to work in (checking runs)
        else if (a[0] != '-') img = a;
    }
    if (!shot_path.empty() && shot_after <= 0) shot_after = 20;
    // 03.12.2026 (S99, checks only): the old checks of the Cameras page keep that page (a room's Cameras is its Edit Mesh else)
    cams_page_keep_ = start_item_.rfind("cams", 0) == 0 || cam_probe_ >= 0 || cam_keys_ >= 0 || units_probe_ > 0 || !cams_walk_.empty() ||
                      manip_arg_.rfind("cam", 0) == 0 || regina_probe_ || !crawl_dir_.empty();
    // 13.11.2026 (S56, checks only): a --shot run takes rooms marked Problem from DCME_PROBE_PROBLEM ("204,10D") into the
    // settings in memory, as DCME_POLY_REC; a --shot run never writes the settings (save_settings)
    if (!shot_path.empty())
        if (const char* pp = getenv("DCME_PROBE_PROBLEM"))
            for (size_t i = 0, j = 0, n = strlen(pp); i <= n; i = j + 1) {
                j = i;
                while (j < n && pp[j] != ',') j++;
                if (j > i) room_problem_put(std::string(pp + i, j - i), true);
            }
    if (!shot_path.empty())   // (S56, checks only) with --room-map: the 3D view of block N (0: Floor 1)
        if (const char* m3 = getenv("DCME_PROBE_MAP3D")) {
            map_3d_ = true;
            map_lv_want_ = atoi(m3);
        }
    // 15.11.2026 (S65, checks only): a --shot run opens a room on Actors as before (the checks count on it), not on the page the
    // settings keep - but for DCME_PROBE_ROOM_PAGE ("display"): that page into the settings in memory, as DCME_PROBE_PROBLEM
    if (!shot_path.empty()) {
        const char* rp = getenv("DCME_PROBE_ROOM_PAGE");
        room_page_on_ = rp && *rp;
        if (room_page_on_) {
            if (!set_.ui.is_object()) set_.ui = json::object();
            set_.ui["room_page"] = std::string(rp);
        }
    }
    if (img.empty()) img = set_.image;
    if (!img.empty()) open_image(img);
    if (!start_select_.empty() && disc_.is_open()) {
        const DiscFile* f = disc_.find(start_select_.find('.') == std::string::npos ? start_select_ + ".DAT" : start_select_);
        if (!f) f = disc_.find(start_select_);
        if (!f) for (auto& x : disc_.files) if (x.stem == upper(start_select_)) f = &x;
        if (f) {
            Sel s;
            s.f = f;
            s.k = K_FILE;
            // --item mesh:0 | model:0 | motion:0:5 | tex:3 | sample:0:2 | xa:0 | song:0 | video | image:0 | upload:0 | vram | coll | cams |
            //        trigs | texts | script
            if (!start_item_.empty()) {
                static const std::pair<const char*, Kind> kinds[] = {
                    {"mesh", K_MESH}, {"model", K_MODEL}, {"motion", K_MOTION}, {"tex", K_TEXTURE}, {"sample", K_SAMPLE},
                    {"xa", K_XA}, {"song", K_SONG}, {"video", K_VIDEO}, {"image", K_IMAGE}, {"upload", K_UPLOAD}, {"vram", K_VRAM},
                    {"coll", K_COLL}, {"cams", K_CAMS}, {"trigs", K_TRIGS}, {"texts", K_TEXTS}, {"script", K_SCRIPT},
                    {"enemies", K_ENEMIES}, {"items", K_ITEMS}, {"doors", K_DOORS}, {"zones", K_ZONES}, {"pieces", K_PIECES}, {"exe_texts", K_EXE_TEXTS},
                    {"exe_items", K_EXE_ITEMS}, {"exe_doors", K_EXE_DOORS}, {"roster", K_ROSTER}, {"ptex", K_PTEX}, {"display", K_DISPLAY}, {"codes", K_CODES}, {"ccoll", K_CCOLL}, {"lights", K_LIGHTS}};   // ptex:<model | 10000+mesh>[:<texture>] (no texture - the grid)
                std::string k = start_item_.substr(0, start_item_.find(':'));
                for (auto& kv : kinds) if (k == kv.first) s.k = kv.second;
                size_t p1 = start_item_.find(':');
                if (p1 != std::string::npos) {
                    s.a = atoi(start_item_.c_str() + p1 + 1);
                    size_t p2 = start_item_.find(':', p1 + 1);
                    if (p2 != std::string::npos) s.b = atoi(start_item_.c_str() + p2 + 1);
                }
                // motion:<модель>:<номер> — номер в первом наборе движений модели
                if (s.k == K_MOTION) {
                    Loaded* L = load(f);
                    if (L && s.a >= 0 && s.a < (int)L->c.actors.size() && !L->c.actors[s.a].motion_sets.empty())
                        s.b = L->c.actors[s.a].motion_sets[0] * 10000 + std::max(0, s.b);
                }
            }
            if (start_item_ == "room") room_open(f);   // 08.11.2026 (S22a): --item room - as a click on the room in Library
            else select(s);
        }
    }
    if (start_texts_ && disc_.is_open()) pick_folder(kPageTexts);   // 31.10.2026: --all-texts
    if (room_map_req_ && disc_.is_open()) { pick_folder(kPageMap); map_want_ = true; }   // 01.11.2026: --room-map
    last_ticks_ = SDL_GetPerformanceCounter();
    return true;
}

// mods\names.txt — каждый меш игры по имени: glTF под этим именем в mods игра берёт сама при запуске (dc_meshrep.cpp)
void App::write_names() {
    names_done_ = true;
    const fs::path m = mods_root();
    std::error_code ec;
    if (set_.mods.empty()) return;   // only into the game's own mods folder
    if (!fs::is_directory(m, ec)) return;
    const std::string t = lib_.names_text();
    Bytes cur;
    if (read_file(m / "names.txt", cur) && std::string(cur.begin(), cur.end()) == t) return;
    write_text(m / "names.txt", t);
}

int App::names_only(int argc, char** argv) {
    wchar_t exe[MAX_PATH];
    if (GetModuleFileNameW(nullptr, exe, MAX_PATH)) exe_dir_ = path_u8(fs::path(exe).parent_path());
    const fs::path ed = u8path(exe_dir_);
    std::string img, mods = path_u8(ed / "mods");
    Bytes b;
    if (read_file(ed / "studio.json", b)) {
        try {
            json j = json::parse(b.begin(), b.end());
            img = j.value("image", "");
        } catch (...) {
        }
    }
    for (int i = 1; i < argc; i++) {
        const std::string a = argv[i];
        if (a == "--image" && i + 1 < argc) img = argv[++i];
        else if (a == "--mods" && i + 1 < argc) mods = argv[++i];
    }
    std::string err;
    if (img.empty() || !disc_.open(u8path(img), err)) return 2;
    load_exe(disc_);
    lib_.build(disc_);
    std::error_code ec;
    fs::create_directories(u8path(mods), ec);
    return write_text(u8path(mods) / "names.txt", lib_.names_text()) ? 0 : 3;
}

void App::shutdown() {
    log_.cancel = true;
    if (job_ && job_->joinable()) job_->join();
    if (lib_job_ && lib_job_->joinable()) lib_job_->join();
    if (door_in_job_ && door_in_job_->joinable()) door_in_job_->join();
    if (tx_job_ && tx_job_->joinable()) tx_job_->join();
    if (map_job_ && map_job_->joinable()) map_job_->join();
    mv_load_.stop();   // 01.11.2026 (item 20): the reading of models of mods, their pictures
    mv_scanner_.stop();   // 02.11.2026 (item 20, the rest): the look at the folders of mods
    mymod_stop();         // 09.11.2026 (S24): the look of My mod
    find_stop();          // 09.11.2026 (S25): the reading of Find in game
    map_level_reset();    // 09.11.2026 (S33): the map's 3D level (its thread, its pictures while GL is there)
    lights_game_stop();   // 10.11.2026 (S37j): Lit "As in the game" - its bakes
    mods_free();
    free_image();
    tex_pics_free();
    cheats_flush();   // 01.11.2026 (item 21): a slider let go in the last quarter second
    save_settings();
}

void App::on_drop(const char* path) {
    // 31.10.2026: a folder or an archive (zip, rar, 7z) dropped on the window with the disc open - an HD texture pack.
    // 07.12.2026 (S108, the player: "just drops the HD pack ... on the studio's window, and that's all"): a folder or an archive
    // is never a disc image - dropped while the catalog is read, a job runs or no image is open yet, it waits (as --hd-import)
    // and goes in then. Always through the queue (frame(): one per job, in the order dropped; several dropped together - each in
    // its turn; one that cannot start - no mods folder chosen - drops the rest, no dialog for each)
    std::error_code ec;
    const fs::path p = u8path(path);
    if (fs::is_directory(p, ec) || (is_archive(p) && fs::is_regular_file(p, ec))) {
        const bool now = disc_.is_open() && !job_ && lib_.ready.load() && do_hd_import_.empty();   // it starts in this frame
        do_hd_import_.push_back(path);
        if (!now) {
            status_ = disc_.is_open() ? T("HD pack: it goes in when the studio is free", "HD-пак: импорт, когда студия освободится")
                                      : T("HD pack: open the disc image, then it goes in", "HD-пак: откройте образ диска, затем импорт");
            if (do_hd_import_.size() > 1) status_ += strfmt(T(" (%d waiting)", " (ждут: %d)"), (int)do_hd_import_.size());
        }
        return;
    }
    open_image(path);
}

void App::open_image(const std::string& path) {
    // 01.11.2026: the rooms of this image hold changes not saved - the box asks first (save / don't save / cancel)
    if (!image_asked_ && disc_.is_open() && (unsaved_rooms() || texts_dirty() || tables_dirty())) {
        ask_image_ = path;
        quit_ask_ = true;
        return;
    }
    image_asked_ = false;
    select(Sel());
    tex_pics_free();
    if (lib_job_ && lib_job_->joinable()) lib_job_->join();   // каталог прежнего образа достраивается — дождаться
    // 31.10.2026: the doors (Test in game) and the texts (All texts) of the old image go: read again from the new one
    if (door_in_job_ && door_in_job_->joinable()) door_in_job_->join();
    door_in_job_.reset();
    door_in_ready_ = false;
    test_req_ = TestReq();   // 01.11.2026: a test waiting - its room is of the old image
    test_after_build_ = false;
    {
        std::lock_guard<std::mutex> lk(door_in_mu_);
        door_in_.clear();
    }
    texts_reset();
    tables_reset();   // 02.11.2026 (4.2.18): the program's tables of the old image
    // 02.11.2026 (4.2 rest, b2b fixes): the songs of Room music hold files of the old disc (DiscFile*) and values of its program,
    // the names of the key item flags its items: read again from the new one
    blk_tunes_ok_ = false;
    blk_tunes_.clear();
    blk_tunes_groups_ = 0;
    scn_mus_play_ = -1;
    key_flag_titles_.clear();
    tex_back_ = TexBack();
    tx_back_ = TxBack();
    // 01.11.2026 (4.2.11): the doors of the room map and a pick of an arrival are of the old image's rooms
    if (map_job_ && map_job_->joinable()) map_job_->join();
    map_job_.reset();
    map_doors_.clear();
    map_live_.clear();
    map_ready_ = map_have_ = false;
    map_want_ = sel_folder_ == kPageMap;
    map_level_reset();    // 09.11.2026 (S33): the map of the game - its rooms, floor plans and level are of the old image
    map_rooms_.clear();
    map_blocks_.clear();
    map_geo_.clear();
    map_job_geo_.clear();
    map_plates_.clear();   // 09.11.2026 (S27b): the game's map of the old image
    map_job_plates_.clear();
    map_cal_.clear();
    map_job_cal_.clear();
    map_game_why_.clear();
    map_layout_gen_ = -1;
    door_pick_ = DoorPick();
    map_ask_from_ = map_ask_to_ = nullptr;
    // 01.11.2026 (item 20 review): the models of mods of the old image - its reading thread holds files of the old disc
    // (DiscFile*), the name table the old catalog's indexes: all of it goes before the disc opens again (the thread starts
    // again on the next model asked)
    mv_load_.stop();
    mv_scanner_.stop();   // 02.11.2026 (item 20, the rest): the look at the folders of mods reads files of the old disc too
    // 09.11.2026 (S24): My mod's rows hold files of the old disc (DiscFile*): its look stops, they go
    mymod_stop();
    mm_.reset();
    mm_check_.reset();
    find_stop();   // 09.11.2026 (S25): Find in game is of the old disc: read again for this one
    find_ix_.reset();
    find_hits_.clear();
    find_q_done_ = "\x01";
    mm_ask_row_ = MmRow();
    mm_ask_open_ = false;
    mods_free();
    mv_names_ok_ = false;
    mv_names_.clear();
    mv_scan_.reset();
    mv_layers_.clear();
    mv_layer_names_.clear();
    mv_native_.clear();
    mv_media_ = MvMedia();
    cache_.clear();
    copies_cache_.clear();   // 05.12.2026 (S104, review): the copies of placed pieces are the image's too
    disc_err_.clear();
    if (!disc_.open(u8path(path), disc_err_)) {
        status_ = std::string(T("Cannot open: ", "Не открывается: ")) + disc_err_;
        return;
    }
    status_.clear();
    if (!disc_.dino_crisis) status_ = T("Not Dino Crisis (USA)?", "Не похоже на Dino Crisis (USA)");
    load_exe(disc_);
    set_.image = path;
    save_settings();
    start_library();
}

Loaded* App::load(const DiscFile* f) {
    if (!f) return nullptr;
    auto it = cache_.find(f);
    if (it == cache_.end()) {
        auto L = std::make_unique<Loaded>();
        if (!analyze(disc_, *f, L->c)) return nullptr;
        // не больше 8 файлов в памяти. 01.11.2026: a room with changes not saved never goes (the cache grows instead); one
        // with an undo history goes after the rest
        while (cache_.size() >= 8) {
            auto old = cache_.end();
            for (int pass = 0; pass < 2 && old == cache_.end(); pass++)
                for (auto i = cache_.begin(); i != cache_.end(); ++i) {
                    const RoomEdit& e = i->second->ed;
                    if (i->first == sel_.f || e.unsaved() || (e.disp_on && e.disp != e.disp_saved) || (pass == 0 && !e.undo.empty())) continue;
                    if (old == cache_.end() || i->second->used < old->second->used) old = i;
                }
            if (old == cache_.end()) break;
            cache_.erase(old);
        }
        it = cache_.emplace(f, std::move(L)).first;
    }
    it->second->used = ++use_clock_;
    return it->second.get();
}

void App::ensure_crops(Loaded& L) {
    if (L.crops_done) return;
    std::set<std::string> seen;
    for (auto& m : L.c.meshes)
        for (auto& cr : crops_for_mesh(L.c.vram, m.tris))
            if (seen.insert(cr.hash).second) L.crops.push_back(cr);
    for (auto& a : L.c.actors)
        for (auto& cr : crops_for_model(L.c.vram, a.model))
            if (seen.insert(cr.hash).second) L.crops.push_back(cr);
    L.crops_done = true;
}

void App::ensure_placement(Loaded& L) {
    if (L.placement_done) return;
    L.placement_done = true;
    if (!L.c.is_room) return;
    L.enemies = room_enemies_json(L.c)["enemies"];
    L.items = room_items_json(L.c)["items"];
    L.doors = room_doors_json(L.c)["doors"];
    L.zones = room_zones_json(L.c)["zones"];
}

void App::free_image() {
    if (img_tex_) glDeleteTextures(1, &img_tex_);
    img_tex_ = 0;
    img_w_ = img_h_ = 0;
    tex_img_key_.clear();
}

void App::set_image(int w, int h, const uint32_t* px) {
    if (img_tex_ && w == img_w_ && h == img_h_) {
        glBindTexture(GL_TEXTURE_2D, img_tex_);
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, px);
        return;
    }
    free_image();
    glGenTextures(1, &img_tex_);
    glBindTexture(GL_TEXTURE_2D, img_tex_);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, px);
    img_w_ = w;
    img_h_ = h;
}

void App::select(const Sel& s0) {
    // 03.12.2026 (S99, the player: "just merge Cameras with Edit Mesh"): a room with mesh groups has no Cameras page of its own -
    // whatever picks it (the Room tab, My mod's Show, a step of the history, the page the rooms open on) gets its Edit Mesh with
    // Cameras unfolded (ui_cams.cpp disp_cams)
    Sel s = s0;
    if (s.k == K_CAMS && cams_merged(s.f)) {
        s = Sel{s.f, K_DISPLAY, -1, -1};
        disp_cams_open_ = true;
        if (s == sel_ && built_ == sel_) keep_view_next_ = false;   // (the caller's "keep the view": nothing is built now)
    }
    // 16.11.2026 (S71, the audit's B14): a room's texts have one editor - All texts with the room's filter. Whatever picks the
    // room's Texts (the Room tab, My mod's Show, a step of the history) gets that page
    if (s.f && s.k == K_TEXTS && s.f->cat == "rooms") {
        texts_room(s.f);
        return;
    }
    sel_folder_.clear();   // an item picked: no folder
    // 02.11.2026 (4.2 rest, b2b fixes): the face and the cell of Texture here are marked on their own page only (its grid or one
    // texture of it): another pick drops them (open_image picks none)
    if (s.k != K_PTEX || s.f != tex_face_.f || s.a != tex_face_.part) tex_face_ = TexFace();
    if (s.k != K_PTEX || s.f != tex_mark_f_ || s.a != tex_mark_part_) { tex_mark_f_ = nullptr; tex_mark_part_ = tex_mark_ = -1; }
    if (s == sel_) return;
    audio_.stop();
    sel_ = s;
    pick_req_ = item_req(s);   // the tree sets a wider one for a character / room / file node right after
    built_ = Sel();
    anim_time_ = 0;
    anim_play_ = true;
    img_zoom_ = 0;
    script_sel_ = 0;
    play_from_ = 0;
    vplay_ = false;
    vtime_ = 0;
    if (s.f && s.f->cat == "rooms") room_page_note(s.k);   // 15.11.2026 (S65): the room's page now up - the next room opens on it
}

// подготовить вьюпорт под выбранное (3D, картинка, звук, видео)
// the walkable floor of the room (collision floors), in game coordinates; false - none
static bool room_floor_box(const RoomInfo& r, float mn[3], float mx[3]) {
    bool any = false;
    for (int k = 0; k < 3; k++) { mn[k] = 1e9f; mx[k] = -1e9f; }
    for (int row = 0; row < 17; row++)
        for (auto& f : r.coll.floors[row]) {
            if (!f.sx || !f.sz) continue;
            any = true;
            mn[0] = std::min(mn[0], (float)std::min<int>(f.x, f.x + f.sx)); mx[0] = std::max(mx[0], (float)std::max<int>(f.x, f.x + f.sx));
            mn[2] = std::min(mn[2], (float)std::min<int>(f.z, f.z + f.sz)); mx[2] = std::max(mx[2], (float)std::max<int>(f.z, f.z + f.sz));
            for (int k = 0; k < 4; k++) { mn[1] = std::min(mn[1], (float)f.h[k] - 2500.0f); mx[1] = std::max(mx[1], (float)f.h[k]); }
        }
    return any;
}

// 01.11.2026: the views of a room's own parts - the camera fits the walkable floor, the game's cameras can be looked through
bool App::room_view_sel(const FileContent& c) const {
    const int nm = (int)c.meshes.size();
    return c.is_room && (sel_.k == K_DISPLAY || sel_.k == K_COLL || sel_.k == K_CAMS || sel_.k == K_TRIGS || sel_.k == K_ENEMIES ||
                         sel_.k == K_ITEMS || sel_.k == K_DOORS || sel_.k == K_ZONES || sel_.k == K_PIECES || sel_.k == K_CCOLL ||
                         sel_.k == K_LIGHTS ||   // 09.11.2026 (S32)
                         sel_.k == K_SCRIPT ||   // 01.11.2026: the scenario's view too (not the dome)
                         (sel_.k == K_MESH && sel_.a >= 0 && sel_.a < nm && c.meshes[sel_.a].kind == "room") ||
                         (sel_.k == K_PTEX && sel_.a >= 10000 && sel_.a - 10000 < nm && c.meshes[sel_.a - 10000].kind == "room"));
}

// the whole of what is shown (F with nothing picked, a double click): a room by its walkable floor
void App::view_fit(const FileContent& c) {
    float mn[3], mx[3];
    if (room_view_sel(c) && room_floor_box(c.room, mn, mx)) v3d_.fit_box(mn, mx);
    else v3d_.fit();
    view_moved();   // S98: on Edit Mesh the camera looked through stays the left view's
}

// the model / mesh the 3D view shows for a selection: a model, 10000 + mesh, the owner of textures; -1 - another view
static int view_part(const Sel& s) {
    if (s.k == K_MODEL) return s.a;
    if (s.k == K_MESH) return 10000 + s.a;
    if (s.k == K_PTEX) return s.a;
    return -1;
}

void App::build_selection() {
    if (built_ == sel_) return;
    const bool keep_view = keep_view_next_;   // 01.11.2026: another editor of the same room (Undo there) - the camera stays
    keep_view_next_ = false;
    // 31.10.2026: between a model (mesh, room) and its textures only the picture changes: the 3D view and its camera stay
    if (sel_.f && built_.f == sel_.f && view_part(sel_) >= 0 && view_part(sel_) == view_part(built_)) {
        built_ = sel_;
        free_image();
        if (Loaded* L = load(sel_.f)) {
            if (sel_.k == K_PTEX) {
                const auto& cr = part_crops(*L, sel_.a);
                if (sel_.b >= 0 && sel_.b < (int)cr.size()) { set_image(cr[sel_.b].w(), cr[sel_.b].h(), cr[sel_.b].rgba.data()); tex_img_key_ = "g" + cr[sel_.b].hash; }
            }
            info_ = describe(L->c);
        }
        return;
    }
    built_ = sel_;
    free_image();
    pcm_.clear();
    vframes_.clear();
    vshown_ = -1;
    v3d_.clear();
    Loaded* L = load(sel_.f);
    if (!L) return;
    FileContent& c = L->c;
    if (c.is_room && c.file != cams_room_f_) {   // 08.11.2026 (S22f, audit): a camera picked in one room is not picked in another
        cams_room_f_ = c.file;
        cams_sel_ = -1;
    }
    int nm = (int)c.meshes.size();
    std::vector<float> lines;
    switch (sel_.k) {
    case K_MESH:
        if (sel_.a >= 0 && sel_.a < nm) {
            // 06.10.2026: the room as the game shows it - pieces the script puts at a place stand there (pieces.h)
            if (c.meshes[sel_.a].kind == "room" && c.is_room) room_mesh(*L, false);
            else v3d_.set_mesh(c.meshes[sel_.a].tris, c.vram);
            v3d_.cull = c.meshes[sel_.a].kind == "room" && !no_cull_;
        }
        break;
    case K_MODEL:
    case K_MOTION:
        if (sel_.a >= 0 && sel_.a < (int)c.actors.size()) {
            v3d_.set_actor(c.actors[sel_.a].model, c.vram);
            v3d_.cull = false;
        }
        break;
    case K_COLL:
    case K_CAMS:
    case K_TRIGS:
        if (nm) {
            // (01.11.2026, 4.2.12: Undo of a camera from another editor of the room - the view stays; 4.2.13: the collision's too)
            if (c.is_room) room_mesh(*L, keep_view);
            else v3d_.set_mesh(c.meshes[0].tris, c.vram);
            v3d_.cull = !no_cull_;
            if (sel_.k == K_CAMS && c.is_room) cams_lines(*L, lines);   // 01.11.2026 (4.2.12): as edited, each camera its colour
            else if (c.is_room) coll_lines(*L, lines);   // 01.11.2026 (4.2.13): as edited, the picked one white
            else room_overlay(c.room, sel_.k == K_COLL ? 1 : sel_.k == K_CAMS ? 2 : 4, lines);
            v3d_.set_lines(lines);
        }
        break;
    case K_CCOLL:   // 08.11.2026 (S22g): the camera collision over the room (ui_camcoll.cpp)
        if (nm && c.is_room) {
            ensure_edit(*L);
            room_mesh(*L, keep_view);
            v3d_.cull = !no_cull_;
            ccam_lines(*L, lines);
            v3d_.set_lines(lines);
        }
        break;
    case K_LIGHTS:   // 09.11.2026 (S32): the light sources over the room (ui_lights.cpp)
        if (nm && c.is_room) {
            ensure_edit(*L);
            room_mesh(*L, keep_view);
            v3d_.cull = !no_cull_;
            lights_lines(*L, lines);
            v3d_.set_lines(lines);
        }
        break;
    case K_ENEMIES:
    case K_ITEMS:
    case K_DOORS:
    case K_ZONES:
    case K_PIECES:
    case K_SCRIPT:
        if (sel_.k == K_SCRIPT && !L->c.is_room) break;
        if (nm) {
            ensure_placement(*L);
            ensure_edit(*L);
            room_mesh(*L, keep_view);
            v3d_.cull = !no_cull_;
            if (sel_.k == K_SCRIPT) scenario_refresh(*L);   // 10.10.2026: markers of the shown event
            else if (sel_.k == K_ENEMIES || sel_.k == K_ITEMS || sel_.k == K_PIECES)
                placement_refresh(*L, sel_.k == K_ITEMS ? 1 : sel_.k == K_PIECES ? 2 : 0);   // 06.10.2026: the picked one white
            else dz_refresh(*L, sel_.k == K_DOORS, true);   // 08.11.2026 (S21): from the script's lines, the picked one white (ui_doors.cpp)
        }
        break;
    case K_DISPLAY:   // 06.11.2026: what the room shows, the bake (ui_rooms.cpp)
        if (c.is_room && nm) {
            ensure_edit(*L);
            disp_open(*L);
            disp_key_.clear();
            disp_refresh(*L, keep_view);
            v3d_.cull = !no_cull_;
        }
        break;
    case K_EXE_TEXTS: table_ = exe_texts_json(); break;
    case K_EXE_ITEMS: table_ = exe_items_json(); break;
    case K_EXE_DOORS: table_ = exe_door_scenes_json(); break;
    case K_ROSTER: {
        Bytes ovl;
        if (disc_.read_file(*sel_.f, ovl)) table_ = roster_json(ovl, sel_.f->stem[2] - '0');
        break;
    }
    case K_PTEX: {   // 31.10.2026: the owner in the 3D view, the texture (or the grid) on the right (ui_textures.cpp)
        if (sel_.a >= 0 && sel_.a < 10000 && sel_.a < (int)c.actors.size()) {
            v3d_.set_actor(c.actors[sel_.a].model, c.vram);
            v3d_.cull = false;
        } else if (sel_.a >= 10000 && sel_.a - 10000 < nm) {
            const MeshPart& m = c.meshes[sel_.a - 10000];
            // (01.11.2026, 4.2.10: from a room editor by Texture here - the camera stays on the wall clicked)
            if (m.kind == "room" && c.is_room) room_mesh(*L, keep_view);
            else v3d_.set_mesh(m.tris, c.vram);
            v3d_.cull = m.kind == "room" && !no_cull_;
        }
        const auto& cr = part_crops(*L, sel_.a);
        if (sel_.b >= 0 && sel_.b < (int)cr.size()) { set_image(cr[sel_.b].w(), cr[sel_.b].h(), cr[sel_.b].rgba.data()); tex_img_key_ = "g" + cr[sel_.b].hash; }
        break;
    }
    case K_TEXTURE:
        ensure_crops(*L);
        if (sel_.a >= 0 && sel_.a < (int)L->crops.size()) {
            const TexCrop& cr = L->crops[sel_.a];
            set_image(cr.w(), cr.h(), cr.rgba.data());
        }
        break;
    case K_IMAGE:
        if (sel_.a >= 0 && sel_.a < (int)c.images.size()) set_image(c.images[sel_.a].w, c.images[sel_.a].h, c.images[sel_.a].rgba.data());
        break;
    case K_UPLOAD:
        if (sel_.a >= 0 && sel_.a < (int)c.uploads.size()) {
            const Upload& u = c.uploads[sel_.a];
            std::vector<uint32_t> px;
            c.vram.decode_raw15(u.x, u.y, u.w, u.h, px);
            set_image(u.w, u.h, px.data());
        }
        break;
    case K_VRAM: {
        std::vector<uint32_t> px;
        c.vram.decode_raw15(0, 0, 1024, 512, px);
        set_image(1024, 512, px.data());
        break;
    }
    case K_SAMPLE:
        if (sel_.a >= 0 && sel_.a < (int)c.banks.size() && sel_.b >= 0 && sel_.b < (int)c.banks[sel_.a].vab.samples.size()) {
            const VabSample& s = c.banks[sel_.a].vab.samples[sel_.b];
            pcm_ = s.pcm;
            pcm_ch_ = 1;
            pcm_rate_ = sample_rate_for(s, sel_.f->cat != "sound\\bgm");
        }
        break;
    case K_SONG:
        if (sel_.a >= 0 && sel_.a < (int)c.seqs.size()) {
            SongPcm sp;
            if (render_song(c, sel_.a, sp)) {
                pcm_ = std::move(sp.pcm);
                pcm_ch_ = 2;
                pcm_rate_ = 44100;
            }
        }
        break;
    case K_XA:
        if (sel_.a >= 0 && sel_.a < (int)c.xa.size()) {
            xa_decode(disc_, c.xa[sel_.a], pcm_);
            pcm_ch_ = c.xa[sel_.a].channels;
            pcm_rate_ = c.xa[sel_.a].rate;
        }
        break;
    case K_VIDEO:
        vframes_ = str_scan(disc_, *sel_.f);
        if (!c.xa.empty()) {
            xa_decode(disc_, c.xa[0], pcm_);
            pcm_ch_ = c.xa[0].channels;
            pcm_rate_ = c.xa[0].rate;
        }
        break;
    default:
        break;
    }
    mods_media_apply(c);   // 02.11.2026 (item 20, the rest): a picture or a sound the game takes from mods instead
    {   // 06.10.2026: room views - the camera fits the walkable floor (a sky dome around outdoor rooms made the room a speck)
        float mn[3], mx[3];
        const bool room_view = room_view_sel(c);
        // 08.11.2026 (S22f, the player: "the switching is strange"): a view that keeps the camera keeps looking through the camera
        // of the game too (another page of the room no longer dropped it to the Studio's view with the same eye, a wider angle and
        // no 4:3 frame)
        if (!keep_view || !room_view) {
            view_cam_ = -1;
            view_regina_ = false;
        }
        // (01.11.2026, 4.2.10: a view that keeps the camera - keep_view_next_ - is not fitted again: it stayed where it looked)
        if (room_view && !keep_view && room_floor_box(c.room, mn, mx)) v3d_.fit_box(mn, mx);
        if (room_view && !keep_view && look_on_) {
            const float a[3] = {look_[0] - look_[2], -look_[2], look_[1] - look_[2]}, b[3] = {look_[0] + look_[2], 0, look_[1] + look_[2]};
            v3d_.fit_box(a, b);
        }
        if (room_view && !keep_view && regina_on_) look_as_regina(regina_req_[0], regina_req_[1], regina_req_[2], regina_req_[3] * 3.14159265f / 180);
        // 08.11.2026 (S22f): a camera picked from another file or page (layer_pick) - through it now the view is built
        if (cams_look_req_ >= 0) {
            if (room_view && sel_.k == K_CAMS) {
                ensure_edit(*L);
                cams_look(*L, cams_look_req_);
            }
            cams_look_req_ = -1;
        }
    }
    info_ = describe(c);
}

// ---------------------------------------------------------------- кадр
void App::frame() {
    Uint64 now = SDL_GetPerformanceCounter();
    float dt = (float)(now - last_ticks_) / (float)SDL_GetPerformanceFrequency();
    last_ticks_ = now;
    if (dt > 0.1f) dt = 0.1f;
    if (shot_path.size()) dt = 1.0f / 30;   // снимок — детерминированное время
    if (anim_play_ && sel_.k == K_MOTION) anim_time_ += dt;
    if (vplay_ && pcm_.empty()) vtime_ += dt;
    frame_no++;
    // 07.12.2026 (S108): the studio's window taken again - what Explorer or the game's start did in mods meanwhile (Texture Packs
    // made or turned on, load_order.txt): the texture views look at the layers of mods again (tex_layers), once, not by a timer
    const bool focus = win_ && (SDL_GetWindowFlags(win_) & SDL_WINDOW_INPUT_FOCUS);
    if (focus && !had_focus_) tl_at_ = 0;
    had_focus_ = focus;
    if (act_req_ && frame_no - act_frame_ > 1) act_req_ = 0;   // 01.11.2026: an action of a menu no editor took (another page)
    view_hov_ = false;
    for (PopWin& p : pop_) p.drawn = false;   // 06.11.2026: the views' own windows (ui_view.cpp)
    if (!scn_open_key_.empty()) {   // 08.11.2026 (S22b): a line clicked in the Script drawer of another page - opened in Script
        if (sel_.f)
            if (Loaded* LO = load(sel_.f)) room_pick_line(*LO, scn_open_key_);
        scn_open_key_.clear();
    }
    // 03.12.2026 (S100): a door Regina stepped into on Edit Mesh (ui_cams.cpp door_walk_go) - its room's Edit Mesh now, she arrives
    // as its view is built (ui_view.cpp view_3d); a pick no view took - dropped
    if (door_go_f_ && door_go_sel_ && frame_no - door_go_frame_ > 2) {
        door_go_f_ = nullptr;
        door_go_sel_ = false;
    }
    if (door_go_f_ && !door_go_sel_) {
        select(Sel{door_go_f_, K_DISPLAY, -1, -1});
        door_go_sel_ = true;
        door_go_frame_ = frame_no;
    }
    scr_advance(dt);   // 08.11.2026 (S22b2): Play of Display's Script and of the Script page's Timeline (one playhead), on any page
    if (frame_no == 2 && pop_req_) {          // --pop: out from the start (checks)
        for (int k = 0; k < 2; k++)
            if (pop_req_ & (1 << k)) pop_toggle(k, true);
        if (pop_req_ & 4) pop_toggle(kPopTl, true);
    }
    tex_pics_gc();   // 31.10.2026: the grid and the 3D view both show pictures of mods
    // автоматизация (проверка без человека): выгрузка, затем «Сконвертировать всё»
    if (frame_no == 3 && !do_export_.empty() && disc_.is_open() && !set_.base.empty()) {
        create_source_tree(source_root());
        if (upper(do_export_) == "ALL") start_export(nullptr);
        else if (sel_.f) start_export(sel_.f);
        do_export_.clear();
    }
    if (frame_no > 3 && do_convert_ && !job_ && do_export_.empty()) {
        start_convert();
        do_convert_ = false;
    }
    if (frame_no > 3 && !do_hd_import_.empty() && !job_ && lib_.ready.load()) {
        const std::string pack = do_hd_import_.front();   // (S108) one per job, in the order they came
        do_hd_import_.pop_front();
        start_hd_import(pack, false);
        if (!job_ && !do_hd_import_.empty()) {   // it did not start (no mods folder chosen, Texture Packs not made): the rest neither
            status_ += strfmt(T(" (%d waiting not imported)", " (ждавшие не импортированы: %d)"), (int)do_hd_import_.size());
            do_hd_import_.clear();
        } else if (job_ && !do_hd_import_.empty())
            status_ = strfmt(T("HD pack: %d more waiting", "HD-пак: ждут ещё %d"), (int)do_hd_import_.size());
    }
    if (frame_no > 3 && !zip_req_dir_.empty() && !job_ && lib_.ready.load()) {   // as the Build .zip button after its dialog
        start_zip_check(zip_req_dir_, zip_req_out_);
        zip_req_dir_.clear();
    }
    // проверка без человека: выгрузка выбранной папки / вещи (как кнопка Export selected), когда каталог готов и дерево нарисовано
    if (frame_no > 3 && !job_ && lib_.ready.load() && !set_.base.empty() && (!do_export_folder_.empty() || do_export_pick_)) {
        static int waited = 0;
        if (!do_export_folder_.empty()) {
            auto it = folder_req_.find(do_export_folder_);
            if (it != folder_req_.end()) {
                pick_folder(do_export_folder_);
                start_export_req(ExportReq(it->second));
                do_export_folder_.clear();
            } else if (++waited > 30) {
                status_ = "no folder " + do_export_folder_ + " in the tree";
                do_export_folder_.clear();
            }
        } else if (anim_open_.empty() || pick_req_.count() || ++waited > 30) {   // --anim-open: the character's node, once drawn
            if (anim_open_.empty() || !pick_req_.count()) pick_req_ = item_req(sel_);
            start_export_req(ExportReq(pick_req_));
            do_export_pick_ = false;
        }
    }
    if (!names_done_ && lib_.ready.load()) write_names();
    // 10.10: the doors into every room (Test in game) - in its own thread once the catalog is there; 01.11.2026: again once
    // the game's rooms changed (door_in_stale), not while a job writes them
    if (lib_.ready.load() && !job_ && !door_in_busy_.load() && !door_in_ready_.load()) door_in_start();
    if (do_test_ && door_in_ready_.load() && test_room()) { do_test_ = false; test_run(TestReq{test_room()}); }
    if (test_here_on_ && test_room()) {
        test_here_on_ = false;
        TestReq r;
        r.f = test_room();
        r.here = true;
        for (int k = 0; k < 3; k++) r.at[k] = std::clamp((int)lroundf(test_here_arg_[k]), -32768, 32767);
        r.at[3] = (int)lroundf(test_here_arg_[3]) & 4095;
        test_ask(r);
    }
    door_probe_tick();   // 01.11.2026 (4.2.11): --door-probe
    door_lock_tick();    // 02.11.2026 (4.2 batch1 F14): --door-lock
    history_probe_tick();   // 02.11.2026 (4.2.19): --history-probe
    flag_names_sync();   // 02.11.2026 (4.2.16): flags.json of the work folder
    flag_probe_tick();   // 02.11.2026 (4.2.16): --flagnames-probe
    names_probe_tick();  // 02.11.2026 (4.2 rest, F16): --names-probe (ui_doors.cpp)
    tables_probe_tick();   // 02.11.2026 (4.2.18): --table-edit-probe
    tables_merge_probe_tick();   // 02.11.2026 (4.2.18 rest): --table-merge-probe
    tables_hist_probe_tick();    // 02.11.2026 (4.2.18 rest): --table-hist-probe
    units_probe_tick();   // 02.11.2026 (4.2.22): --units-probe
    grp_probe_tick();     // 02.11.2026 (4.2 rest, b2b_wording): --group-drag-probe (ui_edit.cpp)
    manip_probe_tick();   // 02.11.2026 (item 23, S1.0): --manip-probe (ui_probe_manip.cpp)
    panel_probe();        // 07.11.2026: --panel-probe (ui_view.cpp)
    grow_probe();         // 30.11.2026 (S94): --grow-probe (ui_view.cpp)
    split_probe();        // 09.11.2026 (S29): --split-probe (ui_view.cpp)
    txj_tick();           // 02.11.2026 (4.2 rest, b2b_wording): --text-line, --text-jump-probe (ui_scenario.cpp)
    flag_pick_n_ = 0;
    if (disc_.is_open()) mods_rescan();   // 02.11.2026 (item 20, the rest): the finished look at the folders of mods taken, another asked
    idle_frames = busy() ? 0 : idle_frames + 1;

    ImGuiViewport* vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(vp->WorkPos);
    ImGui::SetNextWindowSize(vp->WorkSize);
    ImGui::SetNextWindowViewport(vp->ID);   // 06.11.2026: with the views' own windows on, the studio stays in its own
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0);
    ImGui::Begin("##main", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoSavedSettings |
                                        ImGuiWindowFlags_NoMove);   // (a drag over the view takes the window nowhere)
    ImGui::PopStyleVar(2);
    if (!disc_.is_open()) {
        ImVec2 av = ImGui::GetContentRegionAvail();
        ImGui::SetCursorPos(ImVec2(ImGui::GetCursorPosX() + av.x * 0.5f - 230, ImGui::GetCursorPosY() + av.y * 0.40f));
        ImGui::BeginGroup();
        if (ImGui::Button(T("Open the disc image...", "Открыть образ диска..."), ImVec2(460, 46))) {
            std::string p = pick_image_dialog(win_);
            if (!p.empty()) open_image(p);
        }
        if (!status_.empty()) ImGui::TextColored(ImVec4(1, 0.6f, 0.3f, 1), "%s", status_.c_str());
        cheats_button(false);   // 01.11.2026 (item 21 review): the cheats need only the game folder, no image
        ImGui::EndGroup();
    } else {
        top_bar();
        float h = ImGui::GetContentRegionAvail().y - ImGui::GetFrameHeightWithSpacing();
        // 08.11.2026 (S22f, player: "the timeline must be at the bottom"): the Script's Timeline in a strip along the bottom, as wide
        // as the window, under the tree, the view and the panel (the Script asked for it last frame; out - in its own window)
        const bool dock = stl_dock_last_ && !pop_[kPopTl].on;
        const float avail = h, gap = std::max(6.0f, ImGui::GetStyle().ItemSpacing.y);
        float dh = 0;
        if (dock) {
            dh = tl_dock_height(avail);
            h -= dh + gap;
        }
        const ImVec2 row0 = ImGui::GetCursorScreenPos();
        ImGui::BeginChild("tree", ImVec2(tree_w(), h), ImGuiChildFlags_Borders | ImGuiChildFlags_ResizeX);   // (S94) its width kept
        left_column();   // 08.11.2026: Library | Room
        ImGui::EndChild();
        tree_drawn();
        ImGui::SameLine();
        ImGui::BeginChild("viewport", ImVec2(0, h), ImGuiChildFlags_Borders, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
        viewport();
        ImGui::EndChild();
        if (dock) {
            ImGui::SetCursorScreenPos(ImVec2(row0.x, row0.y + h));   // its top edge in the gap under the row
            tl_dock(dh, gap, std::max(80.0f, std::floor(avail * 0.7f)));
        }
        status_bar();
    }
    ImGui::End();
    pop_frame_end();   // 06.11.2026: a view's own window whose view this page does not draw (ui_view.cpp)
    tl_dock_frame_end();   // 08.11.2026 (S22f): the Timeline's own window; this frame's asks for it are the last
    if (!disc_.is_open()) stl_dock_last_ = false;
    if (show_errors_) win_errors();
    if (show_packs_ && disc_.is_open()) win_packs();
    if (!packs_probe_.empty() && packs_probe_n_ >= 0 && disc_.is_open()) packs_probe();   // --packs-probe <dir> (checks)
    if (!mod_probe_.empty() && mod_probe_n_ >= 0 && disc_.is_open()) mod_probe();   // --mod-probe <dir> (checks, S20)
    if (!dz_probe_.empty() && dz_probe_n_ >= 0 && disc_.is_open()) dz_probe();      // --dz-probe <dir> (checks, S21)
    if (!rv_probe_.empty() && rv_probe_n_ >= 0 && disc_.is_open()) rv_probe();      // --room-view-probe <dir> (checks, S22a)
    if (!rd_probe_.empty() && rd_probe_n_ >= 0 && disc_.is_open()) rd_probe();      // --room-drawer <dir> (checks, S22b)
    if (!one_probe_.empty() && one_probe_n_ >= 0 && disc_.is_open()) one_probe();   // --one-timeline <dir> (checks, S22b2)
    if (!lp_probe_.empty() && lp_probe_n_ >= 0 && disc_.is_open()) lp_probe();   // --layers-probe <dir> (checks, S22c)
    if (!ra_probe_.empty() && ra_probe_n_ >= 0 && disc_.is_open()) ra_probe();   // --room-add-probe <dir> (checks, S22d)
    if (!pl_probe_.empty() && pl_probe_n_ >= 0 && disc_.is_open()) pl_probe();   // --polish-probe <dir> (checks, S22e)
    if (!rep_probe_.empty() && rep_probe_step_ < 100 && disc_.is_open()) replace_probe();   // --replace-probe <dir> (checks, S23)
    if (!mm_probe_.empty() && mm_probe_step_ < 100 && disc_.is_open()) mymod_probe();      // --mymod-probe <dir> (checks, S24)
    if (!find_probe_.empty() && find_probe_step_ < 100 && disc_.is_open()) find_probe();   // --find-probe <dir> (checks, S25)
    if (!ts_probe_.empty() && ts_probe_step_ < 100 && disc_.is_open()) ts_probe();         // --tstate-probe <dir> (checks, S26)
    if (!map_probe_.empty() && map_probe_step_ < 1000 && disc_.is_open()) map_probe();     // --map-probe <dir> (checks, S27)
    if (!crawl_dir_.empty() && crawl_n_ >= 0 && disc_.is_open()) crawl_tick();   // --ui-crawl <dir> (checks, S22f)
    tour_tick();   // 16.11.2026 (S75): DCME_TOUR=<script> (checks; ui_crawl.cpp)
    if (!stl_probe_.empty() && stl_probe_n_ >= 0 && disc_.is_open()) stl_probe();   // --stl-probe <dir> (checks)
    if (!piece_probe_.empty() && piece_probe_n_ >= 0 && disc_.is_open()) piece_probe();   // --piece-probe <dir> (checks)
    if (!poly_probe_.empty() && poly_probe_n_ >= 0 && disc_.is_open()) poly_probe();      // --poly-probe <dir> (checks, S37)
    if (!mtab_probe_.empty() && mtab_probe_n_ >= 0 && disc_.is_open()) mtab_probe();         // --maptab-probe <dir> (checks, S37r)
    if (!yours_probe_.empty() && yours_probe_n_ >= 0 && disc_.is_open()) yours_probe();   // --yours-probe <dir> (checks, S37c)
    if (!bv_probe_.empty() && bv_probe_n_ >= 0 && disc_.is_open()) bv_probe();   // --bake-view-probe <dir> (checks, S37h)
    // 03.12.2026 (S99): --cammerge-probe on another page of the room (begun on Edit Mesh: its panel runs it there)
    if (!cmerge_probe_.empty() && cmerge_probe_n_ >= 10 && sel_.k != K_DISPLAY && disc_.is_open())
        if (Loaded* LM = sel_.f ? load(sel_.f) : nullptr) cmerge_probe(*LM);
    if (show_cheats_) win_cheats();   // 01.11.2026 (item 21; review: with no image too)
    win_folders();                    // 11.11.2026 (S37n): Game and folders (with no image too)
    if (disc_.is_open()) {            // 09.11.2026 (S24): My mod - its look (a thread of its own) and its window
        mymod_tick();
        find_tick();                  // 09.11.2026 (S25): Find in game - its index (a thread of its own), Ctrl+F, the hits; its window
        win_find();
        win_tstate();                 // 09.11.2026 (S26): the state of Test in game (the arrow by it)
        win_mymod();
    }
    if (disc_.is_open()) {            // 10.11.2026 (S37): Polygon texture - the view made again with the edits, the window
        poly_tick();
        win_poly();
    }
    win_history();   // 02.11.2026 (4.2.19): Edit > History...
    cheats_probe_tick();
    presets_probe();   // 12.11.2026 (S41): --presets-probe <dir> (checks)
    if (!rc_probe_.empty() && rc_probe_step_ < 100 && disc_.is_open()) repcheck_probe();   // 12.11.2026 (S42): --repcheck-probe <dir>
    if (!rt_probe_.empty() && rt_probe_step_ < 100 && disc_.is_open()) retarget_probe();   // 12.11.2026 (S43): --retarget-probe <dir>
    if (!cr_probe_.empty() && cr_probe_step_ < 100 && disc_.is_open()) croom_probe();      // 12.11.2026 (S44): --collroom-probe <dir>
    edit_history();    // 01.11.2026: undo / redo of the picked room, Ctrl+S
    unsaved_popup();   // quitting or another image with changes not saved
    mod_popup();       // 08.11.2026 (S20, D1): Create New Mod, Name your mod
    rep_check_popup(); // 12.11.2026 (S42): Replace...: what the game will make of a model, before it goes in
    retarget_popup();  // 12.11.2026 (S43): Put it on the game's bones (the check's box offers it)
    door_walk_ui();    // 03.12.2026 (S100): the choice of a door of several ways Regina stepped into on Edit Mesh (ui_cams.cpp)
    popup_was_ = ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopup);   // 01.11.2026: the Esc that closes a menu is the menu's
    if (job_ && !log_.running && job_->joinable()) {
        job_->join();
        job_.reset();
        // 21.11.2026 (S81): the bakes of the rooms built name their cutscenes by the script built
        if (!conv_.places.empty()) bake_places_built(conv_.places);
        if (!conv_.pieces.empty()) {   // 05.12.2026 (S104): their marks on the copies of placed pieces
            bake_copies_built(conv_.pieces);
            conv_.pieces.clear();   // (review) once: the end of a later job (an export, a check) does not put them again
        }
        // 09.11.2026 (S24): My mod looks again; the build's check of the folder is its check too
        if (job_is_convert_ || job_is_hd_ || job_is_check_) mymod_after_job();
        else mm_want_ = true;
        if (job_is_convert_ || job_is_hd_ || job_is_merge_) door_in_stale();   // 01.11.2026: the rooms the game reads may be others now
        // 08.11.2026 (review item 24): the merged rooms and what is out of date (the packages' files are new)
        if ((job_is_convert_ || job_is_merge_) && show_packs_) packs_rescan();
        else if (job_is_convert_ || job_is_merge_) merge_plan_ = MergePlan();
        if (job_is_hd_) {
            // 07.12.2026 (S108): nothing written - the package Texture Packs back as it was (made: away; turned on: off); Mod
            // packages and the views look at it again
            if (!hd_rep_.written && !hd_rep_.screens) tex_packs_undo(hd_tp_mods_, hd_tp_was_, log_.cancel);
            hd_tp_was_ = 0;
            tl_at_ = 0;
            view_mod_key_.clear();   // the 3D view looks at the pictures of mods again now
            if (show_packs_) packs_rescan();
            // the report always (what was not placed and why); Convert all ran after it when something was written
            status_ = strfmt(T("HD pack: %d textures written into %s", "HD-пак: записано текстур %d в %s"), hd_rep_.written,
                             kTexPacks);   // 08.12.2026 (S111): Third-Party Texture Packs
            if (hd_rep_.screens) status_ += strfmt(T(", screens %d", ", экранов %d"), hd_rep_.screens);
            status_ += strfmt(T(", %d not placed", ", не легло %d"), hd_rep_.unmatched + hd_rep_.unsupported);
            if (hd_rep_.written || hd_rep_.screens) {
                status_ += strfmt(T(". Built: %d", ". Собрано: %d"), conv_.built);
                for (auto& l : hd_rep_.lines)   // the line that sends one to Convert all: it ran
                    if (l.rfind("Rebuild mod lists them", 0) == 0 && !log_.cancel && l.find(" (") != std::string::npos)
                        l = strfmt("Rebuild mod done (built %d): the game shows them", conv_.built) + l.substr(l.find(" ("));
            }
            if (hd_rep_.errors || conv_.errors || chk_.errors)
                status_ += strfmt(T(", errors: %d", ", ошибок: %d"), hd_rep_.errors + conv_.errors + chk_.errors);
            if (log_.cancel && !do_hd_import_.empty()) {   // (S108) Cancel stops the packs waiting too
                status_ += strfmt(T(". Cancelled: %d waiting not imported", ". Отменено: ждавшие не импортированы (%d)"),
                                  (int)do_hd_import_.size());
                do_hd_import_.clear();
            }
            show_errors_ = true;
        } else if (job_is_convert_) {
            status_ = strfmt(T("Built: %d", "Собрано: %d"), conv_.built);
            if (conv_.errors) status_ += strfmt(T(", errors: %d", ", ошибок: %d"), conv_.errors);
            // 31.10.2026: the mod check after it - its errors open the report, the rest only says it is there (a click)
            if (chk_.errors) status_ += strfmt(T(", check: %d errors", ", проверка: ошибок %d"), chk_.errors);
            else if (chk_.notes + chk_.game + chk_.junk)
                status_ += strfmt(T(", check: %d remarks", ", проверка: замечаний %d"), chk_.notes + chk_.game + chk_.junk);
            if (conv_.errors || chk_.errors) show_errors_ = shot_path.empty();
            if (!rep_note_.empty()) status_ = rep_note_ + ". " + status_;   // 08.11.2026 (S23): what Replace put there, then the build
            rep_note_.clear();
        } else if (job_is_merge_) {
            int clashes = 0;
            for (auto& l : conv_.lines) clashes += l.rfind("  clash: ", 0) == 0;
            status_ = strfmt(T("Merged rooms: %d built", "Слито комнат: %d"), conv_.built);
            if (clashes) status_ += strfmt(T(", %d changed by both (the lower one's)", ", правок у обоих: %d (взяты нижнего)"), clashes);
            if (conv_.errors) {
                status_ += strfmt(T(", errors: %d", ", ошибок: %d"), conv_.errors);
                show_errors_ = shot_path.empty();
            }
        } else if (job_is_check_) {
            status_ = strfmt(T("Check: %d files, %d errors", "Проверка: файлов %d, ошибок %d"), chk_.files, chk_.errors);
            if (!log_.cancel) { zip_check_open_ = true; show_packs_ = true; }
        } else {
            status_ = strfmt(T("Exported: %d", "Выгружено: %d"), log_.done.load());
            if (log_.errors) {
                status_ += strfmt(T(", errors: %d", ", ошибок: %d"), log_.errors.load());
                show_errors_ = shot_path.empty();
            }
        }
    }
    if (merge_pending_ && !job_) start_merge();   // 08.11.2026: the packages changed while another job ran
    // 01.11.2026: Save and quit - saved once the running job is done, quit once their build is done; Test in game - the game
    // once the saved changes are built
    if (quit_after_save_ == 1 && !job_) quit_after_save_ = save_all(true) < 0 ? 0 : 2;   // one did not save: stay
    else if (quit_after_save_ == 2 && !job_) quit = true;
    if (test_after_build_ && !job_) {
        test_after_build_ = false;
        // 01.11.2026 (review): a build with errors or stopped - the game would show the room as built before, not the change
        if (test_req_.f && (conv_.errors || log_.cancel)) {
            test_req_ = TestReq();
            status_ += T(". Test not started: the build failed", ". Проба не запущена: сборка с ошибками");
        }
    }
    // 01.11.2026: a test waits for its build, then (through a door) for the doors of the rooms read again
    if (test_req_.f && !test_after_build_ && (test_req_.here || door_in_ready_.load())) {
        const TestReq r = test_req_;
        test_req_ = TestReq();
        test_run(r);
    }
}

// образ диска слева, две кнопки справа
void App::top_bar() {
    // 11.11.2026 (S37n, the player: "the player sets which game to start, where the source folder is, where the mods folder is"):
    // Game and folders first - the disc image, the game Test in game starts, its quicksave, mods, source; lit while the test
    // cannot start its game (none, not there, no mods folder for it to read)
    {
        const std::string why = test_game_why();
        if (!why.empty()) ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 0.9f, 0.3f, 1.0f));   // yellow: seen on the orange
        if (ImGui::Button("Game and folders")) {
            if (show_folders_) show_folders_ = false;
            else folders_open();
        }
        if (!why.empty()) ImGui::PopStyleColor();
        // 15.11.2026 (S65, the audit's A2: one folder was chosen in three places): the disc image's own button after this one
        // went - the image is this window's first row (its name in this tooltip); the RoomBake folder is a row there too
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("%s", !why.empty() ? why.c_str()
                                                 : ("The disc image, the game Test in game starts, the mods, source and RoomBake folders\nDisc image: " +
                                                    path_u8(disc_.image_path.filename()))
                                                       .c_str());
    }
    // 06.10.2026 (player: "source and mods are buttons"): mods next to the image. 08.11.2026 (S16, D7: one Export menu): the
    // export folder (source) is in the Export menu now
    // 10.10.2026: mods - the mod packages (on, off, order, the one the studio writes into). 08.11.2026 (S17, D3: "Convert all ->
    // Rebuild mod in a menu"): a menu. 15.11.2026 (S66, the audit's B9: three ways into one's mod - the mods button with its
    // menu, Create New Mod beside it, My mod): one button, Mod: <its name>, and one menu - What it changes... (the My mod
    // window), Mod packages..., Create New Mod..., Rebuild mod, Build .zip..., Open folder
    {
        ImGui::SameLine();
        const int wi = set_.work.empty() ? -1 : packs_.find(set_.work);
        const std::string lbl = "Mod: " + (set_.mods.empty() ? std::string("none") : set_.work.empty() ? std::string("mods folder")
                                           : wi >= 0 && !packs_.packs[(size_t)wi].name.empty() ? packs_.packs[(size_t)wi].name : set_.work) +
                                "###modbtn";
        if (ImGui::Button(lbl.c_str())) {
            if (set_.mods.empty()) choose_mods();
            else ImGui::OpenPopup("modsmenu");
        }
        if (mods_menu_req_ && !set_.mods.empty() && frame_no >= shot_after - 4) { mods_menu_req_ = false; ImGui::OpenPopup("modsmenu"); }   // checks
        // 15.11.2026 (S65, the audit's A2): another mods folder - in Game and folders only
        if (ImGui::IsItemHovered() && !ImGui::IsPopupOpen("modsmenu"))
            ImGui::SetTooltip("%s\n%s", set_.mods.empty() ? T("Not chosen", "Не выбрана") : path_u8(work_root()).c_str(),
                              set_.mods.empty() ? "Click: choose the game's mods folder."
                              : set_.work.empty() ? "No mod of your own: what you save goes into the mods folder itself.\nClick: Create New Mod and the rest."
                                                  : "What you save goes into this mod.\nClick: what it changes, packages, Rebuild mod, Build .zip.");
        ImGui::SetNextWindowPos(ImVec2(ImGui::GetItemRectMin().x, ImGui::GetItemRectMax().y + 2), ImGuiCond_Appearing);   // under its button
        if (ImGui::BeginPopup("modsmenu")) {
            if (ImGui::MenuItem("What it changes...")) {   // the My mod window (S24; it was the My mod button of the bar)
                show_mymod_ = true;
                mm_want_ = true;
                ImGui::SetWindowFocus("My mod###mymod");
            }
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("%s", ("What " + work_label() + " changes in the game, each change with Show and Revert").c_str());
            if (ImGui::MenuItem("Mod packages...")) { packs_rescan(); show_packs_ = true; }
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", "On, off, their order, the one the studio saves into, Install .zip");
            if (ImGui::MenuItem("Create New Mod...")) mod_new();   // 08.11.2026 (S20, D1)
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", "A mod of your own: name it, and everything you save goes into it");
            ImGui::Separator();
            if (ImGui::MenuItem("Rebuild mod", nullptr, false, job_ == nullptr) && !mod_ask(MOD_REBUILD)) {   // S20: no mod - its name first
                save_all(false);   // 01.11.2026: what the editors show is what the game gets
                start_convert();
            }
            // 08.11.2026 (audit: "Convert all - what into what?"): what it builds and from where
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
                ImGui::SetTooltip("%s", strfmt("Builds the game's files again from every change in %s and checks them.\n"
                                               "Save does it for what it saves; changes not saved yet are saved first.",
                                               work_label().c_str()).c_str());
            {
                // the packages are read when their window opens - here too, once a mods folder (Build .zip... of the old My mod
                // window stayed off until Mod packages had been opened)
                if (packs_.mods != mods_root()) packs_rescan();
                const int zi = set_.work.empty() ? -1 : packs_.find(set_.work);
                const bool pack = zi >= 0 && work_root() != mods_root();   // a package of one's own, as My mod counted it
                if (ImGui::MenuItem("Build .zip...", nullptr, false, pack && job_ == nullptr && lib_.ready.load())) pack_zip_ask(zi);
                if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
                    ImGui::SetTooltip("%s", pack ? "Your mod as a zip to hand out: unpacked into mods, it is a mod again. It is checked first"
                                                 : "A zip is made of a mod of your own (Create New Mod above)");
            }
            if (ImGui::MenuItem("Open folder")) {
                std::error_code ec;
                fs::create_directories(work_root(), ec);
                open_in_explorer(work_root());
            }
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", path_u8(work_root()).c_str());
            ImGui::EndPopup();
        }
    }
    edit_menu();   // 01.11.2026: Undo, Redo, Cut, Copy, Paste, Duplicate, Delete, Pick none (ui_history.cpp)
    cheats_button();   // 01.11.2026 (item 21): the player's cheats for the game (ui_cheats.cpp)
    // 08.11.2026 (S16, D7: "one Export menu - yes; Cheats stays apart"): Export selected, Export all, the format, the animation
    // and the export folder in one drop-down (06.10.2026, player: "I pick a folder - I export it; I pick a mesh - only it")
    const char* be = T("Export", "Выгрузка");
    const char* bt = T("Test in game", "Проверить в игре");   // 10.10.2026: the game right in the picked room (ui_test.cpp)
    // 09.11.2026 (S26): and its arrow - the state the test starts with
    const float wt = ImGui::CalcTextSize(bt).x + ImGui::GetStyle().FramePadding.x * 2 + ImGui::GetFrameHeight() + 1;
    const float we = ImGui::CalcTextSize(be).x + ImGui::GetStyle().FramePadding.x * 2 + ImGui::GetFrameHeight() + 6;
    float sp = ImGui::GetStyle().ItemSpacing.x;
    float right = ImGui::GetWindowContentRegionMax().x;
    // 08.10.2026 (player: "a model alone or with a pack of its animations, as the game groups them"): the animation pack
    const float wa = ImGui::CalcTextSize("Base: actions, ladders, doors").x + ImGui::GetStyle().FramePadding.x * 2 + ImGui::GetFrameHeight() + 6;
    if (disc_.is_open()) find_field(right - std::max(we + wt + sp, wa * 1.6f) - sp);   // 09.11.2026 (S25): Find in game (ui_find.cpp)
    if (job_) {
        float pw = std::max(we + wt + sp, wa * 1.6f);
        ImGui::SameLine(right - pw);
        int total = std::max(1, log_.total.load());
        std::string cur;
        {
            std::lock_guard<std::mutex> lk(log_.mu);
            cur = log_.current;
        }
        ImGui::ProgressBar(log_.total ? (float)log_.done / total : 0.0f, ImVec2(pw - ImGui::GetFrameHeight() - sp, 0), cur.c_str());
        ImGui::SameLine();
        if (ImGui::Button("x", ImVec2(ImGui::GetFrameHeight(), 0))) log_.cancel = true;
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", T("Cancel", "Отменить"));
        return;
    }
    ImGui::SameLine(right - we - wt - sp);
    if (!anim_open_.empty() && lib_.ready.load() && picked_req()) {   // --anim-open: the menu open for the shot (its list below)
        const ImGuiID mid = ImHashStr("##ComboPopup", 0, ImGui::GetID("##export"));
        if (!ImGui::IsPopupOpen(mid, ImGuiPopupFlags_None)) ImGui::OpenPopupEx(mid);
    }
    ImGui::SetNextItemWidth(we);
    const bool menu = ImGui::BeginCombo("##export", be, ImGuiComboFlags_HeightLargest);
    if (!menu && ImGui::IsItemHovered())
        ImGui::SetTooltip("%s", strfmt(T("Meshes, models, pictures and sounds of the game into your export folder\n%s\nFormat: %s",
                                         "Меши, модели, картинки и звуки игры в папку выгрузки\n%s\nФормат: %s"),
                                       set_.base.empty() ? T("(not chosen yet)", "(ещё не выбрана)") : path_u8(source_root()).c_str(),
                                       model_format_name(set_.model_format == 1 ? ModelFormat::Fbx : set_.model_format == 2 ? ModelFormat::Obj : ModelFormat::Gltf)).c_str());
    if (menu) {
        {
            const ExportReq* pr = picked_req();
            if (ImGui::Selectable(pr ? strfmt(T("Export selected: %s (%d)", "Выгрузить выбранное: %s (%d)"), pr->label.c_str(), pr->count()).c_str()
                                     : T("Export selected", "Выгрузить выбранное"), false, pr ? 0 : ImGuiSelectableFlags_Disabled) && pr)
                start_export_req(ExportReq(*pr));
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
                ImGui::SetTooltip("%s", pr ? T("The folder or item picked on the left", "Папка или вещь, выбранная слева")
                                           : T("Pick a folder or an item on the left (right click on it: Export)",
                                               "Выбери папку или вещь слева (правая кнопка на ней: Export)"));
            if (ImGui::Selectable(T("Export all", "Выгрузить всё"))) start_export(nullptr);
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", T("Every file of the game", "Все файлы игры"));
        }
        ImGui::Separator();
        // 08.10.2026 (player: "when we export - glTF, FBX and OBJ to choose from"): the format of exported meshes and models
        ImGui::TextDisabled("%s", T("Format", "Формат"));
        {
            static const ModelFormat kf[3] = {ModelFormat::Gltf, ModelFormat::Fbx, ModelFormat::Obj};
            const int cur = std::max(0, std::min(2, set_.model_format));
            for (int k = 0; k < 3; k++) {
                if (k) ImGui::SameLine();
                if (ImGui::RadioButton(model_format_name(kf[k]), k == cur) && k != cur) {
                    set_.model_format = k;
                    save_settings();
                }
                if (ImGui::IsItemHovered())
                    ImGui::SetTooltip("%s", k == 2 ? T("The mesh in its rest pose with materials. OBJ keeps no skeleton and no animation.",
                                                       "Меш в позе покоя с материалами. В OBJ нет скелета и анимации.")
                                                   : T("The mesh with its skeleton, skin and every animation.",
                                                       "Меш со скелетом, скином и всеми анимациями."));
            }
        }
        ImGui::TextDisabled("%s", T("Animation", "Анимация"));
        {
            const ExportReq* pr = picked_req();
            const bool one = pr && !pr->actor_mots.empty();
            const int pa = (pr && !pr->actors.empty() && lib_.ready.load()) ? pr->actors[0] : -1;
            const std::vector<AnimPack> packs = pa >= 0 ? anim_packs(lib_, pa) : std::vector<AnimPack>{
                {"none", "No animation", "Без анимации", {}, 0}, {"all", "All animation", "Вся анимация", {}, 0}};
            const AnimPack* cur = find_pack(packs, set_.anim_pack);
            std::string shown;
            if (one) shown = T("The picked animation", "Выбранная анимация");
            else if (cur) shown = T(cur->en.c_str(), cur->ru.c_str());
            else shown = set_.anim_pack == "none" ? T("No animation", "Без анимации") : T("All animation", "Вся анимация");
            if (!anim_open_.empty() && pa >= 0) {             // --anim-open: the list open for the shot
                const ImGuiID pid = ImHashStr("##ComboPopup", 0, ImGui::GetID("##anim_pack"));
                if (!ImGui::IsPopupOpen(pid, ImGuiPopupFlags_None)) ImGui::OpenPopupEx(pid);
            }
            ImGui::SetNextItemWidth(wa);
            ImGui::BeginDisabled(one);
            if (ImGui::BeginCombo("##anim_pack", shown.c_str(), ImGuiComboFlags_HeightLargest)) {
                for (const AnimPack& p : packs) {
                    std::string lbl = std::string(p.depth ? "    " : "") + T(p.en.c_str(), p.ru.c_str());
                    if (p.key != "none") lbl += strfmt("  (%d)", (int)p.motions.size());
                    if (ImGui::Selectable(lbl.c_str(), p.key == set_.anim_pack) && p.key != set_.anim_pack) {
                        set_.anim_pack = p.key;
                        save_settings();
                    }
                }
                ImGui::EndCombo();
            }
            ImGui::EndDisabled();
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
                ImGui::SetTooltip("%s", one ? T("The animation picked in the tree goes out with the model shown in Export selected",
                                                "Анимация, выбранная в дереве, выгружается с моделью из Export selected")
                                            : T("Animations of an exported character model: none, all, or one pack as the game groups them "
                                                "(dinosaurs: none or all). One animation, set or group: pick it in the tree.",
                                                "Анимация выгружаемой модели персонажа: без неё, вся или один пакет, как их группирует игра "
                                                "(динозавры: без или вся). Одна анимация, набор или группа: выбери в дереве."));
        }
        ImGui::Separator();
        // 06.10.2026: the export folder (was the "source" button of the bar): open it, or choose another
        ImGui::TextDisabled("%s", T("Export folder", "Папка выгрузки"));
        if (ImGui::Selectable(set_.base.empty() ? T("Choose it...", "Выбрать...") : path_u8(source_root()).c_str())) {
            if (set_.base.empty()) choose_base();
            else { std::error_code ec; fs::create_directories(source_root(), ec); open_in_explorer(source_root()); }
        }
        // 15.11.2026 (S65, the audit's A2): Change... went - another folder is Game and folders' Source folder row
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("%s", set_.base.empty() ? "Where Export puts the game's files" : "Open it (another folder: Game and folders)");
        ImGui::EndCombo();
    }
    // 08.11.2026 (S17, D3): Save all is the header's Save of every screen (Ctrl+S); Convert all is Rebuild mod in the mods menu
    ImGui::SameLine();
    {
        const DiscFile* tr = test_room();
        // 01.11.2026: changes not saved - saved and built first, then the game; 08.11.2026 (S18, D4): the main action, orange
        if (primary_button(bt, tr != nullptr)) test_ask(TestReq{tr});
        // 02.11.2026 (4.2 rest, F16): the room by name, as the tree; the text and the rect kept for --names-probe / --hover-test
        test_tip_ = tr ? strfmt(T("The game in %s with your mods", "Игра в %s с твоими модами"),   // (S37n) the quicksave: the line under it
                                room_label(*tr).c_str())
                       : std::string(T("Pick a room on the left", "Выбери комнату слева"));
        const ImVec2 b0 = ImGui::GetItemRectMin(), b1 = ImGui::GetItemRectMax();
        test_btn_[0] = b0.x; test_btn_[1] = b0.y; test_btn_[2] = b1.x; test_btn_[3] = b1.y;
        // 08.11.2026 (audit): the quicksave it starts from (or why there is none) said before the click, not after it
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
            const std::string qs = tr ? test_qs_note(tr) : std::string();
            ImGui::SetTooltip("%s", qs.empty() ? test_tip_.c_str() : (test_tip_ + "\n" + qs).c_str());
        }
        // 09.11.2026 (S26, D9): the state the test starts with - the quicksave, the bag, the weapons, flags (ui_tstate.cpp);
        // lit while one is set
        ImGui::SameLine(0, 1);
        const std::string st = ts_summary();
        if (!st.empty()) ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 0.9f, 0.3f, 1.0f));   // yellow: seen on the orange
        if (ImGui::ArrowButton("##tstate", show_tstate_ ? ImGuiDir_Up : ImGuiDir_Down)) show_tstate_ = !show_tstate_;
        if (!st.empty()) ImGui::PopStyleColor();
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("%s", st.empty() ? "The state the test starts with: the quicksave, the bag, the weapons, flags, New light"
                                               : ("The state the test starts with: " + st).c_str());
    }
}

bool App::choose_base() {
    std::string start = !set_.base.empty() ? set_.base : exe_dir_;
    std::string p = pick_folder_dialog(win_, T("The source folder, or where to create it", "Папка source или где её создать"), start);
    if (p.empty()) return false;
    // 11.11.2026 (S37n): the source folder itself picked - the folder it is in (not source\source)
    if (upper(path_u8(u8path(p).filename())) == "SOURCE") p = path_u8(u8path(p).parent_path());
    set_.base = p;
    create_source_tree(source_root());
    save_settings();
    return true;
}

bool App::choose_mods() {
    std::string start = !set_.mods.empty() ? set_.mods : !set_.base.empty() ? set_.base : exe_dir_;
    std::string p = pick_folder_dialog(win_, T("The game's mods folder", "Папка mods игры"), start);
    if (p.empty()) return false;
    // the game folder itself picked: its mods folder
    if (fs::exists(u8path(p) / "DinoCrisisME.exe")) p = path_u8(u8path(p) / "mods");
    set_.mods = p;
    names_done_ = false;   // names.txt into the newly chosen folder
    door_in_stale();       // 01.11.2026: the doors as the game of this folder reads the rooms
    save_settings();
    return true;
}

// ---------------------------------------------------------------- выгрузка
// «Выгрузить всё» (only = nullptr): файлы (комнаты, экраны, ролики, речь, программа) и каталог без повторов (персонажи,
// оружие, предметы, переходы, звук); only — один файл
void App::start_export(const DiscFile* only) {
    if (job_) return;
    if (set_.base.empty() && !choose_base()) return;
    std::vector<const DiscFile*> files;
    if (only) files.push_back(only);
    else
        for (auto& f : disc_.files) if (!f.cat.empty()) files.push_back(&f);
    if (files.empty()) return;
    create_source_tree(source_root());
    log_.lines.clear();
    log_.cancel = false;
    log_.running = true;
    log_.done = 0;
    log_.errors = 0;
    log_.total = (int)files.size();
    job_is_convert_ = false;
    job_is_hd_ = false;
    job_is_merge_ = false;
    job_is_check_ = false;
    status_.clear();
    fs::path root = source_root();
    const bool with_lib = !only;
    const int fmt = set_.model_format;
    job_ = std::make_unique<std::thread>([this, root, files, with_lib, fmt] {
        if (with_lib) {   // каталог строится своим потоком после открытия образа (~2 с) — дождаться
            {
                std::lock_guard<std::mutex> lk(log_.mu);
                log_.current = T("catalog", "каталог");
            }
            while (!lib_.ready.load() && !log_.cancel) std::this_thread::sleep_for(std::chrono::milliseconds(50));
            if (lib_.ready) log_.total = (int)files.size() + (int)(lib_.actors.size() + lib_.meshes.size()) + 1;
        }
        ExportOptions eo;
        eo.model_format = (ModelFormat)fmt;
        Exporter ex(disc_, root, eo, &log_);
        ex.export_files(files);
        if (with_lib && !log_.cancel && lib_.ready) ex.export_library(lib_);
        log_.running = false;
    });
}

// ---------------------------------------------------------------- выгрузка выбранного (06.10.2026)
// player: "I pick a folder like characters - I can export it, everything in it; I pick only a mesh in it - only it goes out"
std::string App::tex_dir(const DiscFile* f, int part) {
    if (!f) return "textures";
    if (lib_.ready.load()) {
        if (part >= 0 && part < 10000) {
            for (auto& a : lib_.actors) {
                if (a.at.f == f && a.at.part == part) return "characters/" + a.id;
                for (auto& p : a.also) if (p.f == f && p.part == part) return "characters/" + a.id;
            }
        } else if (part >= 10000) {
            Loaded* L = load(f);
            const int mi = part - 10000;
            if (L && mi < (int)L->c.meshes.size() && L->c.meshes[mi].kind == "room") return "rooms/" + f->stem;
            for (auto& m : lib_.meshes) {
                if (m.at.f == f && m.at.part == mi) return m.cat + "/" + m.id;
                for (auto& p : m.also) if (p.f == f && p.part == mi) return m.cat + "/" + m.id;
            }
        }
    }
    return f->cat + "/" + f->stem;
}

// what an item takes when it is picked (the tree widens it for a character, a room and a file node)
ExportReq App::item_req(const Sel& s) {
    ExportReq r;
    if (!s.f) return r;
    const DiscFile* f = s.f;
    auto whole = [&] { r.label = upper(f->name) == "SLUS_009.22" ? f->name : f->stem; r.files.push_back(f); };
    auto part = [&](const char* p) { r.label = f->stem + ": " + p; r.files.push_back(f); r.room_part = p; };
    const bool lib = lib_.ready.load();
    switch (s.k) {
    case K_MODEL: case K_MOTION:
        if (lib)
            for (size_t i = 0; i < lib_.actors.size(); i++) {
                const LibActor& a = lib_.actors[i];
                bool here = a.at.f == f && a.at.part == s.a;
                for (auto& p : a.also) here = here || (p.f == f && p.part == s.a);
                if (here) { r.label = a.id; r.actors.push_back((int)i); return r; }
            }
        whole();
        return r;
    case K_MESH: {
        Loaded* L = load(f);
        if (L && s.a >= 0 && s.a < (int)L->c.meshes.size() && L->c.meshes[s.a].kind == "room") { part("mesh"); return r; }
        if (lib)
            for (size_t i = 0; i < lib_.meshes.size(); i++) {
                const LibMesh& m = lib_.meshes[i];
                bool here = m.at.f == f && m.at.part == s.a;
                for (auto& p : m.also) here = here || (p.f == f && p.part == s.a);
                if (here) { r.label = m.id; r.meshes.push_back((int)i); return r; }
            }
        whole();
        return r;
    }
    case K_PTEX: {
        Loaded* L = load(f);
        if (L) {
            const auto& cr = part_crops(*L, s.a);
            if (s.b >= 0 && s.b < (int)cr.size()) { r.label = cr[s.b].file_name(); r.textures.push_back({tex_dir(f, s.a), cr[s.b]}); return r; }
        }
        return r;
    }
    case K_ENEMIES: part("enemies"); return r;
    case K_ITEMS: part("items"); return r;
    case K_DOORS: part("doors"); return r;
    case K_ZONES: part("zones"); return r;
    case K_PIECES: case K_SCRIPT: part("script"); return r;
    case K_COLL: part("collision"); return r;
    case K_TRIGS: part("footsteps"); return r;
    case K_CAMS: part("cameras"); return r;
    case K_LIGHTS: part("lights"); return r;   // 09.11.2026 (S32)
    case K_TEXTS: part("texts"); return r;
    case K_SONG:
        if (lib)
            for (size_t i = 0; i < lib_.songs.size(); i++)
                if (lib_.songs[i].at.f == f && lib_.songs[i].index == s.a) { r.label = strfmt("%s song %d", f->stem.c_str(), s.a); r.songs.insert((int)i); return r; }
        return r;
    case K_SAMPLE:
        if (lib)
            for (size_t i = 0; i < lib_.samples.size(); i++) {
                const LibSample& sm = lib_.samples[i];
                if (sm.at.f == f && sm.bank == s.a && sm.index == s.b) { r.label = strfmt("%s %03d", f->stem.c_str(), s.b); r.samples.insert((int)i); return r; }
            }
        return r;
    default:
        whole();
        return r;
    }
}

void App::pick_folder(const std::string& key) {
    select(Sel());
    sel_folder_ = key;
}

const ExportReq* App::picked_req() {
    if (!sel_folder_.empty()) {
        auto it = folder_req_.find(sel_folder_);
        return it != folder_req_.end() && it->second.count() ? &it->second : nullptr;
    }
    return pick_req_.count() ? &pick_req_ : nullptr;
}

void App::export_menu(const ExportReq& r) {
    const int n = r.count();
    const std::string lbl = n > 1 ? strfmt(T("Export (%d)", "Выгрузить (%d)"), n) : std::string(T("Export", "Выгрузить"));
    if (ImGui::MenuItem(lbl.c_str(), nullptr, false, job_ == nullptr && n > 0)) start_export_req(r);
}

void App::start_export_req(const ExportReq& r) {
    if (job_ || r.count() == 0) return;
    const bool need_lib = !r.actors.empty() || !r.meshes.empty() || !r.scenes.empty() || r.sounds_all || !r.samples.empty() || !r.songs.empty();
    if (need_lib && !lib_.ready) return;
    if (set_.base.empty() && !choose_base()) return;
    create_source_tree(source_root());
    log_.lines.clear();
    log_.cancel = false;
    log_.running = true;
    log_.done = 0;
    log_.errors = 0;
    log_.total = r.count();
    job_is_convert_ = false;
    job_is_hd_ = false;
    job_is_merge_ = false;
    job_is_check_ = false;
    status_.clear();
    fs::path root = source_root();
    const int fmt = set_.model_format;
    const std::string pack = set_.anim_pack;
    job_ = std::make_unique<std::thread>([this, root, r, fmt, pack] {
        ExportOptions o;
        o.room_part = r.room_part;
        o.model_format = (ModelFormat)fmt;
        Exporter ex(disc_, root, o, &log_);
        ex.export_files(r.files);
        auto step = [&](const std::string& what, bool ok) {
            {
                std::lock_guard<std::mutex> lk(log_.mu);
                log_.current = what;
            }
            if (!ok) log_.errors++;
            log_.done++;
        };
        for (int k : r.actors) {
            if (log_.cancel) break;
            // 08.10.2026: the model's motions - the ones picked in the tree, else the pack chosen up top; the whole character
            // keeps the model's own name, a part gets its name after it (regina_mesh, regina_core_move, regina_CORE_05)
            std::vector<int> mots;
            std::string suffix;
            auto am = r.actor_mots.find(k);
            if (am != r.actor_mots.end()) {
                mots = am->second;
                suffix = "_" + (r.mots_tag.empty() ? std::string("part") : r.mots_tag);
            } else {
                // a character's node takes all its models: the pack goes with the main one, its costumes and variants stay
                // without animation as before (no duplicates); a model picked by itself takes the pack
                const LibActor& la = lib_.actors[k];
                bool with_main = false;
                if (la.chr >= 0 && lib_.chars[la.chr].actors[0] != k)
                    for (int o : r.actors) with_main = with_main || o == lib_.chars[la.chr].actors[0];
                if (with_main) { step(la.id, ex.export_actor(lib_, k)); continue; }
                const std::vector<AnimPack> packs = anim_packs(lib_, k);
                std::string eff = find_pack(packs, pack) ? pack : (pack == "none" ? "none" : "all");
                mots = anim_pack_motions(lib_, k, eff);
                if (eff == "none") suffix = "_mesh";
                else if (eff != "all") { suffix = "_" + eff; std::replace(suffix.begin(), suffix.end(), ':', '_'); }
            }
            step(lib_.actors[k].id + suffix, ex.export_actor(lib_, k, &mots, suffix));
        }
        for (int k : r.meshes) { if (log_.cancel) break; step(lib_.meshes[k].id, ex.export_mesh(lib_, k)); }
        for (const DiscFile* f : r.scenes) { if (log_.cancel) break; step(f->stem + "\\scene", ex.export_scene_motions(lib_, f)); }
        if (!log_.cancel && (r.sounds_all || !r.samples.empty() || !r.songs.empty())) {
            ex.export_sounds(lib_, r.sounds_all ? nullptr : &r.samples, r.sounds_all ? nullptr : &r.songs);
            step("sound", true);
        }
        for (auto& t : r.textures) { if (log_.cancel) break; step(t.second.file_name(), ex.export_texture(u8path(t.first), t.second)); }
        log_.running = false;
    });
}

// одна вещь каталога: 'c' — персонаж (все его модели; движения — в основной), 'a' — одна модель, 'm' — меш (оружие, предмет,
// переход)
void App::start_export_item(char kind, int i) {
    if (job_ || !lib_.ready) return;
    if (set_.base.empty() && !choose_base()) return;
    create_source_tree(source_root());
    log_.lines.clear();
    log_.cancel = false;
    log_.running = true;
    log_.done = 0;
    log_.errors = 0;
    std::vector<int> items;
    if (kind == 'c') { if (i >= 0 && i < (int)lib_.chars.size()) items = lib_.chars[i].actors; kind = 'a'; }
    else items.push_back(i);
    log_.total = (int)items.size();
    job_is_convert_ = false;
    job_is_hd_ = false;
    job_is_merge_ = false;
    job_is_check_ = false;
    status_.clear();
    fs::path root = source_root();
    const int fmt = set_.model_format;
    job_ = std::make_unique<std::thread>([this, root, kind, items, fmt] {
        ExportOptions eo;
        eo.model_format = (ModelFormat)fmt;
        Exporter ex(disc_, root, eo, &log_);
        for (int k : items) {
            {
                std::lock_guard<std::mutex> lk(log_.mu);
                log_.current = kind == 'a' ? lib_.actors[k].id : lib_.meshes[k].id;
            }
            const bool ok = kind == 'a' ? ex.export_actor(lib_, k) : ex.export_mesh(lib_, k);
            if (!ok) log_.errors++;
            log_.done++;
        }
        log_.running = false;
    });
}

// ---------------------------------------------------------------- конвертация mods
void App::start_convert() {
    if (job_) return;
    if (set_.mods.empty() && !choose_mods()) return;   // the game's mods folder, never a silent one next to source
    conv_ = ConvertReport();
    chk_ = CheckReport();
    log_.lines.clear();
    log_.cancel = false;
    log_.running = true;
    log_.done = 0;
    log_.total = 0;
    job_is_convert_ = true;
    job_is_hd_ = false;
    job_is_merge_ = false;
    job_is_check_ = false;
    show_errors_ = false;   // the window reads the reports the job writes
    status_.clear();
    fs::path mods = work_root();   // 10.10: the package the studio works in (or mods itself)
    const fs::path src = source_root();
    const fs::path all = mods_root();
    job_ = std::make_unique<std::thread>([this, mods, src, all] {
        convert_all(disc_, mods, conv_, &log_, lib_.ready ? &lib_ : nullptr);
        run_mod_check(mods, src);
        // 08.11.2026 (review item 24): the merged rooms again from the packages' new files (the merged package there and on)
        bool on = false;
        if (!log_.cancel && merge_pack_there(all, &on) && on) {
            MergePlan p;
            ConvertReport r;
            merge_build(disc_, all, p, r, lib_.ready ? &lib_ : nullptr, &log_);
            if (r.built || r.errors) conv_.lines.insert(conv_.lines.end(), r.lines.begin(), r.lines.end());
            conv_.errors += r.errors;
            for (auto& kv : r.places) conv_.places[kv.first] = kv.second;   // (S81) the merged rooms' over the package's
            for (auto& kv : r.pieces) conv_.pieces[kv.first] = kv.second;   // (S104) their copies of placed pieces too
        }
        log_.running = false;
    });
}

// 08.11.2026 (review item 24): the merged package made again (pack_merge.h) - the button Merge rooms, a change of the packages
void App::start_merge() {
    if (!disc_.is_open() || set_.mods.empty()) return;
    if (job_) { merge_pending_ = true; return; }
    merge_pending_ = false;
    conv_ = ConvertReport();
    chk_ = CheckReport();
    log_.lines.clear();
    log_.cancel = false;
    log_.running = true;
    log_.done = 0;
    log_.total = 0;
    job_is_convert_ = false;
    job_is_hd_ = false;
    job_is_check_ = false;
    job_is_merge_ = true;
    show_errors_ = false;
    status_.clear();
    const fs::path mods = mods_root();
    job_ = std::make_unique<std::thread>([this, mods] {
        MergePlan p;
        merge_build(disc_, mods, p, conv_, lib_.ready ? &lib_ : nullptr, &log_);
        log_.running = false;
    });
}

// 31.10.2026: the mod check after Convert all (modcheck.h) - what is left wrong, the game's own files, the limits
void App::run_mod_check(const fs::path& root, const fs::path& src) {
    if (log_.cancel || !lib_.ready.load()) return;
    log_.done = 0;
    log_.total = 0;
    {
        std::lock_guard<std::mutex> lk(log_.mu);
        log_.current = T("Checking the mod...", "Проверка мода...");
    }
    mod_check(disc_, lib_, root, src, chk_, &log_.cancel);
}

// 31.10.2026 (player: "HD texture mods - the modding tool just takes them in, converts, and it all works at once"): the pack's
// pictures into the work folder as the game's textures, then Convert all (mods\textures\index.txt). 07.12.2026 (S108, the
// player: "a person downloads the studio, opens it, just drops the HD pack, his folder of textures, on the studio's window, and
// that's all: the studio does what is needed, they show in his installed game and lie in the folder Texture Packs"): into the
// package Texture Packs (made when missing, on; a new one first in the order, so a package of one's own wins over it), not into
// the package worked in; a newer pack over an older one there, as the CLI's texpacks; the pictures lying in mods itself stay
// (the package is over them in the game) unless replace (Replace kept)
void App::start_hd_import(const std::string& pack, bool replace) {
    if (job_ || !lib_.ready.load() || pack.empty()) return;
    if (set_.mods.empty() && !choose_mods()) return;
    std::string perr;
    int was = 0;
    // 08.12.2026 (S111): mods\Texture Packs (its name till S110) moved to mods\Third-Party Texture Packs first (packs.h); it
    // cannot be (in use) - its line in the status, nothing imported
    if (tex_packs_move_old(mods_root(), perr) < 0) {
        status_ = strfmt(T("HD pack: %s", "HD-пак: %s"), perr.c_str());
        return;
    }
    perr.clear();
    if (!tex_packs_ready(mods_root(), was, perr)) {
        status_ = strfmt(T("HD pack: %s", "HD-пак: %s"), perr.c_str());
        return;
    }
    hd_tp_was_ = was;
    hd_tp_mods_ = mods_root();
    tl_at_ = 0;
    if (show_packs_) packs_rescan();   // the window shows the order just written (its edits during the job keep it)
    hd_rep_ = HdReport();
    conv_ = ConvertReport();
    chk_ = CheckReport();
    hd_pack_ = pack;
    log_.lines.clear();
    log_.cancel = false;
    log_.running = true;
    log_.done = 0;
    log_.total = 0;
    job_is_hd_ = true;
    job_is_merge_ = false;
    job_is_convert_ = false;
    job_is_check_ = false;
    show_errors_ = false;
    status_.clear();
    const fs::path own = mods_root(), mods = own / kTexPacks, keep = replace ? fs::path() : own;
    const fs::path src = source_root();
    job_ = std::make_unique<std::thread>([this, pack, mods, keep, src] {
        hd_import(disc_, lib_, u8path(pack), mods, true, hd_rep_, &log_, keep);
        if (!log_.cancel && (hd_rep_.written || hd_rep_.screens)) {
            log_.done = 0;
            log_.total = 0;
            convert_all(disc_, mods, conv_, &log_, &lib_);
            run_mod_check(mods, src);
        }
        log_.running = false;
    });
}

// 31.10.2026: a package before it goes into a zip - the check, then the packages window asks what to leave out (ui_packs.cpp)
void App::start_zip_check(const std::string& dir, const std::string& zip) {
    if (job_ || !lib_.ready.load() || dir.empty() || zip.empty()) return;
    chk_ = CheckReport();
    zip_dir_ = dir;
    zip_out_ = zip;
    zip_drop_game_ = zip_drop_junk_ = true;
    log_.lines.clear();
    log_.cancel = false;
    log_.running = true;
    job_is_check_ = true;
    job_is_convert_ = false;
    job_is_hd_ = false;
    job_is_merge_ = false;
    show_errors_ = false;
    status_.clear();
    const fs::path root = mods_root() / u8path(dir), src = source_root();
    job_ = std::make_unique<std::thread>([this, root, src] {
        run_mod_check(root, src);
        log_.running = false;
    });
}

// список ошибок (выгрузки или конвертации) — только когда они есть
void App::win_errors() {
    // 15.11.2026 (S64, the player: "why can't I select the text in this report and copy all of it at once? And why doesn't its
    // window maximize?"): the report is one read-only text (the mouse or Ctrl+A selects, Ctrl+C or Copy all copies), the window
    // sizes freely, Full window (or a double click on its title) fills the studio's window, Restore puts it back; the files not
    // built come first, in red (ST50B's "Built: 23, errors: 1" read as a heap of errors: the rest were the built files' notes)
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    ImGuiWindowFlags fl = ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoSavedSettings;
    if (errs_max_) {
        ImGui::SetNextWindowPos(vp->WorkPos);
        ImGui::SetNextWindowSize(vp->WorkSize);
        fl |= ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize;
    } else if (errs_restore_) {
        ImGui::SetNextWindowPos(ImVec2(errs_pos_[0], errs_pos_[1]));
        ImGui::SetNextWindowSize(ImVec2(errs_size_[0], errs_size_[1]));
        errs_restore_ = false;
    } else {
        win_keep("errs", ImVec2(std::min(760.0f, vp->WorkSize.x - 40), std::min(520.0f, vp->WorkSize.y - 40)));   // (S94) as dragged last
        ImGui::SetNextWindowPos(vp->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    }
    ImGui::SetNextWindowSizeConstraints(ImVec2(420, 220), ImVec2(FLT_MAX, FLT_MAX));
    if (!ImGui::Begin((status_ + "###errs").c_str(), &show_errors_, fl)) {
        ImGui::End();
        if (!show_errors_) errs_max_ = false;
        return;
    }
    if (!errs_max_) win_kept("errs");   // (S94) not the full window's size
    std::vector<std::string> lines;
    if (job_is_hd_) {   // 31.10.2026: the HD pack's report, the errors of Convert all after it, every texture written
        lines = hd_rep_.lines;
        if (conv_.errors) lines.insert(lines.end(), conv_.lines.begin(), conv_.lines.end());
    } else if (job_is_convert_ || job_is_merge_) lines = conv_.lines;
    else if (!job_is_check_) {
        std::lock_guard<std::mutex> lk(log_.mu);
        lines = log_.lines;
    }
    if ((job_is_hd_ || job_is_convert_ || job_is_check_) && !chk_.items.empty() && !job_) {   // 31.10.2026: the mod check
        if (!lines.empty()) lines.push_back("");
        for (auto& l : chk_.lines()) lines.push_back(l);
    }
    // the files not built, in red (their lines stay in the text below too, in their order)
    std::vector<std::string> bad;
    if (job_is_convert_ || job_is_merge_ || (job_is_hd_ && conv_.errors))
        for (const auto& r : conv_.failed)
            for (size_t i = r.first; i < r.second && i < conv_.lines.size(); i++) bad.push_back(conv_.lines[i]);
    if (!bad.empty()) {
        ImGui::TextUnformatted(strfmt("Not built (%d):", (int)conv_.failed.size()).c_str());
        ImGui::SetNextWindowSizeConstraints(ImVec2(0, 0), ImVec2(FLT_MAX, std::max(60.0f, ImGui::GetContentRegionAvail().y * 0.35f)));
        ImGui::BeginChild("bad", ImVec2(0, 0), ImGuiChildFlags_Borders | ImGuiChildFlags_AutoResizeY);
        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 0.45f, 0.4f, 1.0f));
        for (auto& l : bad) ImGui::TextWrapped("%s", l.c_str());
        ImGui::PopStyleColor();
        ImGui::EndChild();
        ImGui::TextUnformatted("All lines:");
    }
    std::string text;
    for (auto& l : lines) {
        text += l;
        text += '\n';
    }
    if (job_is_hd_ && !hd_rep_.done.empty()) {
        text += strfmt("\nWritten (%d):\n", (int)hd_rep_.done.size());
        for (auto& l : hd_rep_.done) {
            text += l;
            text += '\n';
        }
    }
    if (text != errs_text_) errs_text_.swap(text);
    ImGui::InputTextMultiline("##report", errs_text_.data(), errs_text_.size() + 1, ImVec2(-FLT_MIN, -ImGui::GetFrameHeightWithSpacing()),
                              ImGuiInputTextFlags_ReadOnly | ImGuiInputTextFlags_WordWrap);
    const ImVec2 wp = ImGui::GetWindowPos(), ws = ImGui::GetWindowSize(), mp = ImGui::GetIO().MousePos;
    bool flip = ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left) && ImGui::IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem) &&
                mp.x >= wp.x && mp.x < wp.x + ws.x && mp.y >= wp.y && mp.y < wp.y + ImGui::GetFrameHeight();   // on the title
    if (ImGui::Button("OK", ImVec2(120, 0))) show_errors_ = false;
    ImGui::SameLine();
    if (ImGui::Button("Copy all")) ImGui::SetClipboardText(errs_text_.c_str());
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("The whole report to the clipboard");
    ImGui::SameLine();
    if (ImGui::Button(errs_max_ ? "Restore" : "Full window")) flip = true;
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("%s", errs_max_ ? "Back to its size (or a double click on the title)" : "Over the whole studio window (or a double click on the title)");
    if (job_is_hd_ && hd_rep_.kept && !job_) {
        ImGui::SameLine();
        if (ImGui::Button(strfmt(T("Replace the %d kept", "Заменить оставленные (%d)"), hd_rep_.kept).c_str())) {
            show_errors_ = false;
            start_hd_import(hd_pack_, true);
        }
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("%s", T("Textures already in mods stayed as they were. This imports the pack into Third-Party Texture Packs\n"
                                      "again, over them.",
                                      "Текстуры, что уже были в mods, остались как были. Это импортирует пак в Third-Party Texture Packs\n"
                                      "ещё раз, поверх них."));
    }
    ImGui::SameLine();
    ImGui::TextDisabled("Select: the mouse or Ctrl+A, copy: Ctrl+C");
    if (flip) {
        if (errs_max_) {
            errs_max_ = false;
            errs_restore_ = true;
        } else {
            errs_pos_[0] = wp.x;
            errs_pos_[1] = wp.y;
            errs_size_[0] = ws.x;
            errs_size_[1] = ws.y;
            errs_max_ = true;
        }
    }
    ImGui::End();
    if (!show_errors_) errs_max_ = false;   // closed: the next report opens at its own size
}

// строка состояния: что выбрано · итог работы · source и mods (клик — открыть, правый клик — сменить)
// путь, укороченный слева до ширины w: «…\base\source»
static std::string fit_path(const std::string& p, float w) {
    if (ImGui::CalcTextSize(p.c_str()).x <= w) return p;
    size_t pos = 0;
    for (;;) {
        size_t n = p.find('\\', pos + 1);
        if (n == std::string::npos) return "…" + p.substr(p.rfind('\\') == std::string::npos ? 0 : p.rfind('\\'));
        std::string s = "…" + p.substr(n);
        if (ImGui::CalcTextSize(s.c_str()).x <= w) return s;
        pos = n;
    }
}

void App::status_bar() {
    float x0 = ImGui::GetCursorPosX();
    // 08.11.2026 (S17, D3): what is picked is the header's over the screen now (screen_title); here a leaf's model from mods and
    // the result of the last job
    // 16.11.2026 (S73, the player on the audit's item 17, told what it is: "Remove"): the Script drawer under the view is gone
    // for the user - its button here (Script, S22b) and Ctrl+J. The Script page shows the same events and lines. The drawer's
    // own code stays for the old checks, which open it themselves (scn_drawer_on_: --room-drawer, --polish-probe)
    ImGui::Dummy(ImVec2(0, ImGui::GetTextLineHeight()));
    if (sel_.f) mods_leaf_note();   // 01.11.2026 (item 20 review): a leaf's model from mods
    float info_w = ImGui::GetItemRectMax().x - ImGui::GetWindowPos().x + ImGui::GetScrollX() - x0;   // (item 20 review) a note after it too
    float sp = ImGui::GetStyle().ItemSpacing.x * 3;
    float right = ImGui::GetWindowContentRegionMax().x;
    // 06.10.2026: the source and mods folders moved up (top_bar, buttons) - here only the result of the last job
    if (!status_.empty()) {
        ImGui::SameLine(std::max(x0 + info_w + sp, right - ImGui::CalcTextSize(status_.c_str()).x));
        ImGui::TextColored(ImVec4(0.95f, 0.62f, 0.30f, 1), "%s", status_.c_str());
        if (ImGui::IsItemClicked() && (conv_.errors || log_.errors || job_is_hd_ || (job_is_merge_ && !conv_.lines.empty()) ||
                                       ((job_is_convert_ || job_is_check_) && !chk_.items.empty())))
            show_errors_ = true;
    }
}

}  // namespace dc
