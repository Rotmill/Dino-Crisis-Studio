// Archives into folders (unpack.h)
#include "unpack.h"

#include <chrono>

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include "zip.h"

namespace dc {

namespace {

std::string lower_ext(const fs::path& p) {
    std::string e = path_u8(p.extension());
    for (auto& c : e) c = (char)tolower((unsigned char)c);
    return e;
}

std::wstring env_w(const wchar_t* name) {
    wchar_t b[MAX_PATH];
    const DWORD n = GetEnvironmentVariableW(name, b, MAX_PATH);
    return n && n < MAX_PATH ? std::wstring(b, n) : std::wstring();
}

std::wstring reg_w(const wchar_t* key, const wchar_t* val) {   // HKLM, its 64-bit view and the 32-bit one
    for (DWORD view : {(DWORD)RRF_SUBKEY_WOW6464KEY, (DWORD)RRF_SUBKEY_WOW6432KEY}) {
        wchar_t b[MAX_PATH] = {};
        DWORD sz = sizeof b;
        if (RegGetValueW(HKEY_LOCAL_MACHINE, key, val, RRF_RT_REG_SZ | view, nullptr, b, &sz) == ERROR_SUCCESS && b[0]) return b;
    }
    return std::wstring();
}

fs::path existing(const fs::path& p) {
    std::error_code ec;
    return !p.empty() && fs::is_regular_file(p, ec) ? p : fs::path();
}

fs::path in_program_files(const wchar_t* rel) {   // Program Files, 64- and 32-bit
    for (const wchar_t* root : {L"ProgramW6432", L"ProgramFiles", L"ProgramFiles(x86)"}) {
        const std::wstring r = env_w(root);
        if (r.empty()) continue;
        const fs::path p = existing(fs::path(r) / rel);
        if (!p.empty()) return p;
    }
    return fs::path();
}

fs::path tar_exe() {
    wchar_t b[MAX_PATH];
    const UINT n = GetSystemDirectoryW(b, MAX_PATH);
    return n && n < MAX_PATH ? existing(fs::path(std::wstring(b, n)) / L"tar.exe") : fs::path();
}
fs::path winrar_exe() {
    const std::wstring r = reg_w(L"SOFTWARE\\WinRAR", L"exe64");
    const fs::path p = existing(r.empty() ? fs::path(reg_w(L"SOFTWARE\\WinRAR", L"exe32")) : fs::path(r));
    return p.empty() ? in_program_files(L"WinRAR\\WinRAR.exe") : p;
}
fs::path unrar_exe() {
    const fs::path w = winrar_exe();
    const fs::path p = w.empty() ? fs::path() : existing(w.parent_path() / L"UnRAR.exe");
    return p.empty() ? in_program_files(L"WinRAR\\UnRAR.exe") : p;
}
fs::path sevenzip_exe() {
    for (const wchar_t* v : {L"Path64", L"Path"}) {
        const std::wstring r = reg_w(L"SOFTWARE\\7-Zip", v);
        if (!r.empty()) {
            const fs::path p = existing(fs::path(r) / L"7z.exe");
            if (!p.empty()) return p;
        }
    }
    return in_program_files(L"7-Zip\\7z.exe");
}

std::wstring quoted(const fs::path& p) { return L"\"" + p.wstring() + L"\""; }

// a tool run without a window: its output nowhere, its errors into errf; waited for, stopped at once on cancel. The exit code,
// -1 - not started, -2 - stopped
int run_tool(const fs::path& exe, const std::wstring& args, const fs::path& cwd, HANDLE in, const fs::path& errf,
             const std::atomic<bool>* cancel) {
    SECURITY_ATTRIBUTES sa{sizeof sa, nullptr, TRUE};
    HANDLE nul = CreateFileW(L"NUL", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa, OPEN_EXISTING, 0, nullptr);
    HANDLE er = CreateFileW(errf.c_str(), GENERIC_WRITE, FILE_SHARE_READ, &sa, CREATE_ALWAYS, FILE_ATTRIBUTE_TEMPORARY, nullptr);
    STARTUPINFOW si{};
    si.cb = sizeof si;
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdInput = in ? in : nul;
    si.hStdOutput = nul;
    si.hStdError = er != INVALID_HANDLE_VALUE ? er : nul;
    std::wstring cmd = quoted(exe) + L" " + args;
    PROCESS_INFORMATION pi{};
    const BOOL ok = CreateProcessW(exe.c_str(), &cmd[0], nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr,
                                   cwd.empty() ? nullptr : cwd.c_str(), &si, &pi);
    if (nul != INVALID_HANDLE_VALUE) CloseHandle(nul);
    if (er != INVALID_HANDLE_VALUE) CloseHandle(er);
    if (!ok) return -1;
    CloseHandle(pi.hThread);
    bool stopped = false;
    while (WaitForSingleObject(pi.hProcess, 200) == WAIT_TIMEOUT)
        if (cancel && cancel->load()) {
            TerminateProcess(pi.hProcess, 1);
            WaitForSingleObject(pi.hProcess, 10000);
            stopped = true;
            break;
        }
    DWORD code = 1;
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hProcess);
    return stopped ? -2 : (int)code;
}

std::string first_line(const fs::path& f) {   // of a tool's errors: ASCII, not too long
    Bytes b;
    if (!read_file(f, b)) return std::string();
    std::string s;
    for (uint8_t c : b) s += c == '\r' ? '\n' : c < 0x80 ? (char)c : '?';
    size_t a = 0;
    while (a < s.size()) {
        size_t e = s.find('\n', a);
        if (e == std::string::npos) e = s.size();
        std::string l = s.substr(a, e - a);
        a = e + 1;
        const size_t x = l.find_first_not_of(" \t"), y = l.find_last_not_of(" \t");
        if (x == std::string::npos) continue;
        l = l.substr(x, y - x + 1);
        return l.size() > 200 ? l.substr(0, 200) + "..." : l;
    }
    return std::string();
}

void clear_dir(const fs::path& dir) {
    std::error_code ec;
    std::vector<fs::path> in;
    for (auto it = fs::directory_iterator(dir, ec); !ec && it != fs::directory_iterator(); it.increment(ec)) in.push_back(it->path());
    for (auto& p : in) fs::remove_all(p, ec);
}

bool has_files(const fs::path& dir) {
    std::error_code ec;
    for (auto it = fs::recursive_directory_iterator(dir, fs::directory_options::skip_permission_denied, ec);
         !ec && it != fs::recursive_directory_iterator(); it.increment(ec))
        if (it->is_regular_file(ec)) return true;
    return false;
}

// a zip by the studio's reader (zip.h): a whole zip in memory, no ZIP64; a name out of the folder (zip-slip) - left out
bool unzip_own(const fs::path& arc, const fs::path& dir, std::string& err, const std::atomic<bool>* cancel) {
    Bytes z;
    if (!read_file(arc, z)) { err = "cannot read it"; return false; }
    std::vector<ZipEntry> es;
    if (!zip_list(z, es, err)) return false;
    for (auto& e : es) {
        if (cancel && cancel->load()) return false;
        if (e.name.empty() || e.name.back() == '/' || !zip_name_safe(e.name)) continue;
        Bytes b;
        if (!zip_read(z, e, b, err)) return false;
        const fs::path out = dir / u8path(e.name);
        std::error_code ec;
        fs::create_directories(out.parent_path(), ec);
        if (!write_file(out, b.data(), b.size())) { err = "cannot write " + path_u8(out); return false; }
    }
    return true;
}

}  // namespace

bool unpack_archive(const fs::path& arc, const fs::path& dir, std::string& how, std::string& err, const std::atomic<bool>* cancel) {
    const std::string ext = lower_ext(arc);
    const fs::path errf = dir.parent_path() / (path_u8(dir.filename()) + "_errors.txt");
    std::string first;   // the first tool's error: the one to show when nothing could
    auto stopped = [&]() { return cancel && cancel->load(); };
    const std::wstring only = env_w(L"DC_UNPACK_ONLY");   // checks: one way only (tar, unrar, 7z, winrar, zip)
    auto use = [&](const wchar_t* k) { return only.empty() || only == k; };
    auto tried = [&](int code, const char* who) {
        if (code == 0 && has_files(dir)) {
            how = who;
            return true;
        }
        if (first.empty() && code != -2) {
            std::string why = code == -1 ? "cannot start it" : first_line(errf);
            if (why.empty()) why = strfmt("exit code %d", code);
            first = std::string(who) + ": " + why;
        }
        clear_dir(dir);
        return false;
    };
    bool ok = false;
    // the tar of Windows: the archive on its input, the folder its own (no path in its command line - bsdtar takes it in
    // the code page of the system, a name in other letters would not open)
    if (const fs::path tar = use(L"tar") ? tar_exe() : fs::path(); !tar.empty()) {
        SECURITY_ATTRIBUTES sa{sizeof sa, nullptr, TRUE};
        HANDLE in = CreateFileW(arc.c_str(), GENERIC_READ, FILE_SHARE_READ, &sa, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
        if (in != INVALID_HANDLE_VALUE) {
            const int code = run_tool(tar, L"-x -f -", dir, in, errf, cancel);
            CloseHandle(in);
            ok = tried(code, "the tar of Windows");
        } else {
            err = "cannot open it";
            return false;
        }
    }
    // the others into the folder they are run in (no folder in the command line: "dir\" is read as an escaped quote)
    if (!ok && !stopped() && ext == ".rar" && use(L"unrar"))
        if (const fs::path u = unrar_exe(); !u.empty())
            ok = tried(run_tool(u, L"x -y -inul -- " + quoted(arc), dir, nullptr, errf, cancel), "UnRAR (WinRAR)");
    if (!ok && !stopped() && use(L"7z"))
        if (const fs::path z = sevenzip_exe(); !z.empty())
            ok = tried(run_tool(z, L"x -y -bso0 -bsp0 -- " + quoted(arc), dir, nullptr, errf, cancel), "7-Zip");
    if (!ok && !stopped() && use(L"winrar"))
        if (const fs::path w = winrar_exe(); !w.empty())
            ok = tried(run_tool(w, L"x -ibck -inul -y -- " + quoted(arc), dir, nullptr, errf, cancel), "WinRAR");
    if (!ok && !stopped() && ext == ".zip" && use(L"zip")) {
        std::string e;
        if (unzip_own(arc, dir, e, cancel) && has_files(dir)) {
            how = "the studio's zip reader";
            ok = true;
        } else {
            if (first.empty()) first = "the studio's zip reader: " + e;
            clear_dir(dir);
        }
    }
    std::error_code ec;
    fs::remove(errf, ec);
    if (!ok && !stopped())
        err = "cannot unpack it (" + (first.empty() ? std::string("no tool for it in this Windows") : first) +
              ") - unpack it yourself and import the folder";
    return ok;
}

fs::path unpack_temp_dir() {
    std::error_code ec;
    const fs::path t = fs::temp_directory_path(ec);
    std::vector<fs::path> old;
    for (auto it = fs::directory_iterator(t, ec); !ec && it != fs::directory_iterator(); it.increment(ec)) {
        if (path_u8(it->path().filename()).rfind("DinoCrisisME_Studio_pack_", 0) != 0) continue;
        std::error_code e2;
        const auto when = fs::last_write_time(it->path(), e2);
        if (!e2 && fs::file_time_type::clock::now() - when > std::chrono::hours(24)) old.push_back(it->path());
    }
    for (auto& p : old) fs::remove_all(p, ec);
    static std::atomic<int> n{0};
    const fs::path p = t / strfmt("DinoCrisisME_Studio_pack_%lu_%d", (unsigned long)GetCurrentProcessId(), n++);
    fs::remove_all(p, ec);
    fs::create_directories(p, ec);
    return p;
}

}  // namespace dc
