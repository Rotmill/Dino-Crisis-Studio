// Dino Crisis ME Studio — просмотр и выгрузка содержимого игры, конвертация файлов mods.
// Окно: SDL2 + OpenGL 3.3 + Dear ImGui. Проверка без человека: --shot <png> [--frames N] [--select ST100] [--tab 1] [--item 0]
#include <SDL.h>
#include <imgui.h>
#include <imgui_impl_opengl3.h>
#include <imgui_impl_sdl2.h>
#include <imgui_internal.h>
#include <objbase.h>

#include <algorithm>
#include <cstdio>
#include <cstring>

#include "gfx.h"
#include "i18n.h"
#include "ui.h"
#include "version.h"

using namespace dc;

namespace dc {
bool write_png(const fs::path& p, int w, int h, const uint32_t* rgba);

// 06.11.2026: the views' own windows (Pop out, ui_view.cpp) drawn as ImGui::RenderPlatformWindowsDefault does; --pop-probe <dir>
// with --shot: at the shot each window's picture as Windows shows it (pop_N.png) and what it is (pop.txt: place, screen,
// title, frame, focus)
void App::pop_render(bool shoot) {
    if (pop_probe_.empty() || !shoot) {
        ImGui::RenderPlatformWindowsDefault();
        return;
    }
    ImGuiPlatformIO& pio = ImGui::GetPlatformIO();
    const ImGuiViewport* mv = ImGui::GetMainViewport();
    std::string out = pop_log_;
    out += strfmt("studio at %.0f,%.0f %.0fx%.0f (hidden: a checking shot)\n", mv->Pos.x, mv->Pos.y, mv->Size.x, mv->Size.y);
    for (int i = 0; i < pio.Monitors.Size; i++) {
        const ImGuiPlatformMonitor& m = pio.Monitors[i];
        out += strfmt("screen %d at %.0f,%.0f %.0fx%.0f, work area %.0f,%.0f %.0fx%.0f\n", i, m.MainPos.x, m.MainPos.y, m.MainSize.x,
                      m.MainSize.y, m.WorkPos.x, m.WorkPos.y, m.WorkSize.x, m.WorkSize.y);
    }
    std::vector<ImGuiViewport*> drawn;
    for (int i = 1; i < pio.Viewports.Size; i++) {
        ImGuiViewport* v = pio.Viewports[i];
        if (v->Flags & ImGuiViewportFlags_IsMinimized) continue;
        if (pio.Platform_RenderWindow) pio.Platform_RenderWindow(v, nullptr);
        if (pio.Renderer_RenderWindow) pio.Renderer_RenderWindow(v, nullptr);
        drawn.push_back(v);
        SDL_Window* w = SDL_GetWindowFromID((Uint32)(intptr_t)v->PlatformHandle);
        const ImGuiWindow* iw = ((ImGuiViewportP*)v)->Window;
        const Uint32 sf = w ? SDL_GetWindowFlags(w) : 0;
        int dw = 0, dh = 0;
        if (w) SDL_GL_GetDrawableSize(w, &dw, &dh);
        out += strfmt("window %d '%s': at %.0f,%.0f %.0fx%.0f, screen %d, title '%s', %s, %s, %s; its own %d, no focus on showing %d, owned by the studio %d\n", i,
                      iw ? iw->Name : "?", v->Pos.x, v->Pos.y, v->Size.x, v->Size.y, (int)((ImGuiViewportP*)v)->PlatformMonitor,
                      w ? SDL_GetWindowTitle(w) : "?", (sf & SDL_WINDOW_BORDERLESS) ? "no frame" : "framed",
                      (sf & SDL_WINDOW_RESIZABLE) ? "resizable" : "fixed size", (sf & SDL_WINDOW_SHOWN) ? "shown" : "hidden",
                      (v->Flags & ImGuiViewportFlags_NoAutoMerge) != 0, (v->Flags & ImGuiViewportFlags_NoFocusOnAppearing) != 0,
                      win_owner(v->PlatformHandleRaw) == mv->PlatformHandleRaw);
        if (dw > 0 && dh > 0) {
            std::vector<uint32_t> px((size_t)dw * dh), fl((size_t)dw * dh);
            glReadPixels(0, 0, dw, dh, GL_RGBA, GL_UNSIGNED_BYTE, px.data());
            for (int y = 0; y < dh; y++) memcpy(&fl[(size_t)y * dw], &px[(size_t)(dh - 1 - y) * dw], (size_t)dw * 4);
            for (auto& q : fl) q |= 0xFF000000u;
            write_png(u8path(pop_probe_) / ("pop_" + std::to_string(i) + ".png"), dw, dh, fl.data());
        }
    }
    for (ImGuiViewport* v : drawn) {
        if (pio.Platform_SwapBuffers) pio.Platform_SwapBuffers(v, nullptr);
        if (pio.Renderer_SwapBuffers) pio.Renderer_SwapBuffers(v, nullptr);
    }
    SDL_Window* kf = SDL_GetKeyboardFocus();   // a check takes no focus: none of the studio's windows has the keyboard
    out += strfmt("keyboard focus: %s\n", kf ? SDL_GetWindowTitle(kf) : "none of the studio's windows");
    write_text(u8path(pop_probe_) / "pop.txt", out);
}
}

static void apply_style(float scale) {
    ImGuiStyle& s = ImGui::GetStyle();
    ImGui::StyleColorsDark(&s);
    s.WindowRounding = 6;
    s.FrameRounding = 4;
    s.GrabRounding = 4;
    s.TabRounding = 4;
    s.ChildRounding = 4;
    s.FramePadding = ImVec2(8, 5);
    s.ItemSpacing = ImVec2(8, 6);
    ImVec4* c = s.Colors;
    const ImVec4 accent(0.86f, 0.42f, 0.16f, 1.0f), accent_h(0.95f, 0.52f, 0.22f, 1.0f), accent_d(0.62f, 0.28f, 0.10f, 1.0f);
    c[ImGuiCol_WindowBg] = ImVec4(0.09f, 0.10f, 0.11f, 1);
    c[ImGuiCol_ChildBg] = ImVec4(0.11f, 0.12f, 0.13f, 1);
    c[ImGuiCol_PopupBg] = ImVec4(0.12f, 0.13f, 0.14f, 0.98f);
    c[ImGuiCol_MenuBarBg] = ImVec4(0.13f, 0.14f, 0.15f, 1);
    c[ImGuiCol_FrameBg] = ImVec4(0.18f, 0.19f, 0.21f, 1);
    c[ImGuiCol_FrameBgHovered] = ImVec4(0.24f, 0.25f, 0.27f, 1);
    c[ImGuiCol_FrameBgActive] = ImVec4(0.28f, 0.29f, 0.31f, 1);
    c[ImGuiCol_TitleBgActive] = ImVec4(0.16f, 0.17f, 0.19f, 1);
    // 08.11.2026 (S22f): the buttons, the headers of sections and the tabs orange again, as up to S17 (the player: the grey of S18
    // made the sections and the buttons less noticeable); anything off - one look, BeginDisabled (DisabledAlpha)
    c[ImGuiCol_Button] = accent_d;
    c[ImGuiCol_ButtonHovered] = accent;
    c[ImGuiCol_ButtonActive] = accent_h;
    c[ImGuiCol_Header] = ImVec4(0.55f, 0.26f, 0.10f, 0.55f);
    c[ImGuiCol_HeaderHovered] = ImVec4(0.75f, 0.36f, 0.14f, 0.75f);
    c[ImGuiCol_HeaderActive] = accent;
    c[ImGuiCol_Tab] = ImVec4(0.18f, 0.19f, 0.21f, 1);
    c[ImGuiCol_TabHovered] = accent;
    c[ImGuiCol_TabSelected] = accent_d;
    c[ImGuiCol_TabSelectedOverline] = accent_h;
    c[ImGuiCol_TabDimmed] = c[ImGuiCol_Tab];
    c[ImGuiCol_TabDimmedSelected] = accent_d;
    c[ImGuiCol_TabDimmedSelectedOverline] = accent_h;
    s.TabBarOverlineSize = 2;
    c[ImGuiCol_CheckMark] = accent_h;
    c[ImGuiCol_SliderGrab] = accent;
    c[ImGuiCol_SliderGrabActive] = accent_h;
    c[ImGuiCol_PlotHistogram] = accent;
    c[ImGuiCol_SeparatorHovered] = accent;
    c[ImGuiCol_ResizeGrip] = accent_d;
    c[ImGuiCol_ResizeGripHovered] = accent;
    c[ImGuiCol_TextSelectedBg] = ImVec4(0.86f, 0.42f, 0.16f, 0.35f);
    // 01.11.2026 (review): a ticked box grey and the keyboard's frame orange, not the default blue; a disabled button dimmer,
    // so it reads as off next to an active one
    c[ImGuiCol_CheckboxSelectedBg] = ImVec4(0.22f, 0.23f, 0.25f, 1);
    c[ImGuiCol_NavCursor] = accent;
    // 22.12.2026 (S183, the audit: under any question of the studio its dark screen went light grey): under a box it goes darker
    c[ImGuiCol_ModalWindowDimBg] = ImVec4(0, 0, 0, 0.45f);
    c[ImGuiCol_NavWindowingDimBg] = ImVec4(0, 0, 0, 0.30f);
    s.DisabledAlpha = 0.45f;
    s.ScaleAllSizes(scale);
}

int main(int argc, char** argv) {
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    for (int i = 1; i < argc; i++)
        if (!strcmp(argv[i], "--names")) {   // сборка пакета игры (rebuild.ps1): mods\names.txt без окна
            App app;
            const int r = app.names_only(argc, argv);
            CoUninitialize();
            return r;
        } else if (!strcmp(argv[i], "--lamp-walk")) {   // 25.12.2026 (S197) a check with no window (ui_ride.cpp lamp_walk)
            App app;
            const int r = app.lamp_walk(argc, argv);
            CoUninitialize();
            return r;
        }
    SDL_SetHint(SDL_HINT_WINDOWS_DPI_AWARENESS, "permonitorv2");
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_TIMER) != 0) return 1;
    bool shot = false, pop_probe = false;
    int shot_w = 1600, shot_h = 900;   // 08.11.2026 (S22e): --shot-size WxH - the window of a --shot run
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--shot")) shot = true;
        if (!strcmp(argv[i], "--shot-size") && i + 1 < argc && sscanf(argv[i + 1], "%dx%d", &shot_w, &shot_h) == 2) {
            shot_w = std::clamp(shot_w, 640, 3840);
            shot_h = std::clamp(shot_h, 480, 2160);
        }
        if (!strcmp(argv[i], "--pop-probe")) pop_probe = true;   // 06.11.2026: a check of the views' own windows (ui_view.cpp)
        if (!strcmp(argv[i], "--ui-crawl")) pop_probe = true;    // 08.11.2026 (S22f): real clicks with the studio's own windows on, as the player's
    }
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
    SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);
    float ddpi = 96;
    if (SDL_GetDisplayDPI(0, &ddpi, nullptr, nullptr) != 0 || ddpi <= 0) ddpi = 96;
    float scale = std::max(1.0f, ddpi / 96.0f);
    SDL_Rect usable{0, 0, 1600, 900};
    SDL_GetDisplayUsableBounds(0, &usable);
    int ww = std::min((int)(1440 * scale), usable.w - 40), wh = std::min((int)(900 * scale), usable.h - 60);
    if (shot) { ww = shot_w; wh = shot_h; scale = 1; }
    SDL_Window* win = SDL_CreateWindow("Dino Crisis ME Studio v" DCME_STUDIO_VERSION, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, ww, wh,
                                       SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI | (shot ? SDL_WINDOW_HIDDEN : 0));
    if (!win) return 1;
    SDL_GLContext ctx = SDL_GL_CreateContext(win);
    SDL_GL_MakeCurrent(win, ctx);
    SDL_GL_SetSwapInterval(1);
    gl::load();

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    // 06.11.2026 (player: "the viewport windows can be pulled out: one put on one screen, another maximized on another"): the
    // free view and the game's camera each in a window of its own (Pop out, ui_view.cpp). A checking shot keeps them in its
    // picture (no OS windows), --pop-probe makes them
    if (!shot || pop_probe) io.ConfigFlags |= ImGuiConfigFlags_ViewportsEnable;
    apply_style(scale);
    const char* fonts[] = {"C:\\Windows\\Fonts\\segoeui.ttf", "C:\\Windows\\Fonts\\arial.ttf", nullptr};
    bool font = false;
    for (int i = 0; fonts[i] && !font; i++)
        if (fs::exists(fonts[i])) font = io.Fonts->AddFontFromFileTTF(fonts[i], 17.0f * scale) != nullptr;
    if (!font) io.Fonts->AddFontDefault();
    ImGui_ImplSDL2_InitForOpenGL(win, ctx);
    ImGui_ImplOpenGL3_Init("#version 330");

    App app;
    app.init(win, argc, argv);
    if (!shot) app.window_show();   // 22.12.2026 (S183): where it was left (its place, size, screen, maximized)
    // снимок: рисуем в свою текстуру (окно скрыто — его буфер не годится)
    unsigned sfbo = 0, stex = 0;
    if (shot) {
        gl::GenFramebuffers(1, &sfbo);
        gl::BindFramebuffer(GL_FRAMEBUFFER, sfbo);
        glGenTextures(1, &stex);
        glBindTexture(GL_TEXTURE_2D, stex);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, ww, wh, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
        gl::FramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, stex, 0);
        gl::BindFramebuffer(GL_FRAMEBUFFER, 0);
    }
    while (!app.quit) {
        // 22.12.2026 (S183, the audit: minimized, the studio drew without a stop - 26 % of a core: a minimized window has no vertical
        // sync to wait for): with nothing of it on the screen it looks ten times a second; at work (a build, a bake, a sound) - as often
        // as on the screen
        if (!shot && app.out_of_sight()) SDL_WaitEventTimeout(nullptr, app.at_work() ? 15 : 100);
        SDL_Event e;
        while (SDL_PollEvent(&e)) {
            ImGui_ImplSDL2_ProcessEvent(&e);
            if (e.type == SDL_QUIT) app.request_quit();   // 01.11.2026: changes not saved - a box asks first
            if (e.type == SDL_WINDOWEVENT && e.window.event == SDL_WINDOWEVENT_CLOSE && e.window.windowID == SDL_GetWindowID(win)) app.request_quit();
            if (e.type == SDL_DROPFILE) {
                app.on_drop(e.drop.file);
                SDL_free(e.drop.file);
            }
        }
        ImGui_ImplOpenGL3_NewFrame();
        ImGui_ImplSDL2_NewFrame();
        if (shot) io.DisplaySize = ImVec2((float)ww, (float)wh);
        app.input_probe();   // 14.10.2026: checks that move the mouse themselves (after the backend's own mouse position)
        ImGui::NewFrame();
        // 06.11.2026 (ImGui 1.92.9): a number typed into a field applies while it is typed, as before 1.92.9 (since: on Enter)
        ImGui::PushItemFlag(ImGuiItemFlags_LiveEditOnInputScalar, true);
        app.frame();
        ImGui::PopItemFlag();
        ImGui::Render();
        int dw = ww, dh = wh;
        if (!shot) SDL_GL_GetDrawableSize(win, &dw, &dh);
        gl::BindFramebuffer(GL_FRAMEBUFFER, sfbo);
        glViewport(0, 0, dw, dh);
        glClearColor(0.09f, 0.10f, 0.11f, 1);
        glClear(GL_COLOR_BUFFER_BIT);
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
        auto grab = [&](const std::string& path) {
            std::vector<uint32_t> px((size_t)dw * dh), fl((size_t)dw * dh);
            glReadPixels(0, 0, dw, dh, GL_RGBA, GL_UNSIGNED_BYTE, px.data());
            for (int y = 0; y < dh; y++) memcpy(&fl[(size_t)y * dw], &px[(size_t)(dh - 1 - y) * dw], (size_t)dw * 4);
            for (auto& p : fl) p |= 0xFF000000u;
            write_png(u8path(path), dw, dh, fl.data());
        };
        if (shot && !app.snap_path.empty()) {   // 07.11.2026: a picture of this frame (--panel-probe); the run goes on
            grab(app.snap_path);
            app.snap_path.clear();
        }
        const bool shoot = shot && app.frame_no >= app.shot_after && !app.busy() && app.idle_frames >= 3;
        if (shoot) {
            grab(app.shot_path);
            app.quit = true;
        }
        gl::BindFramebuffer(GL_FRAMEBUFFER, 0);
        // 06.11.2026: the views' own windows (Pop out) after the studio's picture; then the studio's context again
        if (io.ConfigFlags & ImGuiConfigFlags_ViewportsEnable) {
            SDL_Window* bw = SDL_GL_GetCurrentWindow();
            SDL_GLContext bc = SDL_GL_GetCurrentContext();
            ImGui::UpdatePlatformWindows();
            app.pop_render(shoot);
            SDL_GL_MakeCurrent(bw, bc);
        }
        SDL_GL_SwapWindow(win);
    }
    app.shutdown();
    ImGui_ImplOpenGL3_Shutdown();
    ImGui_ImplSDL2_Shutdown();
    ImGui::DestroyContext();
    SDL_GL_DeleteContext(ctx);
    SDL_DestroyWindow(win);
    SDL_Quit();
    CoUninitialize();
    return 0;
}
