cmake_minimum_required(VERSION 3.20)
project(DCME_Studio C CXX RC)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
# статическая библиотека C++: приложению не нужен VC++ Redistributable на машине игрока
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

set(SDL2_DIR_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../sdl2-msvc/SDL2-2.30.3" CACHE PATH "SDL2 MSVC development package")

set(IMGUI deps/imgui)
set(CORE_SRC src/i18n.cpp src/disc.cpp src/dat.cpp src/mesh.cpp src/room.cpp src/sound.cpp src/synth.cpp src/str.cpp src/mp4.cpp src/script.cpp src/script_edit.cpp
    src/content.cpp src/library.cpp src/gltf.cpp src/gltf_read.cpp src/motions.cpp src/meshsig.cpp src/placement.cpp src/export.cpp src/model_out.cpp src/anim_packs.cpp src/convert.cpp src/pieces.cpp src/species.cpp src/zip.cpp src/packs.cpp src/pack_merge.cpp src/scenario.cpp src/scn_ops.cpp src/scn_scenes.cpp src/room_states.cpp src/texts_csv.cpp src/hd_import.cpp src/unpack.cpp src/wic.cpp src/modcheck.cpp
    src/cheats.cpp src/cheatpacks.cpp src/hero_walks.cpp src/roombake.cpp src/roomtwin.cpp src/shade.cpp src/room_vm.cpp src/camcoll.cpp src/camauto.cpp src/lights.cpp src/twosided.cpp src/polyuv.cpp src/relight.cpp
    src/iface_map.cpp   # 21.11.2026: the section Interface's core (the map screen)
    src/png.cpp src/convert_out.cpp src/convert_tex.cpp src/iface_map_tex.cpp src/hd_import_arc.cpp src/library_more.cpp
    src/faces.cpp   # 25.12.2026 (S191): the contours of the animated faces (faces.h)
    src/face_shape.cpp src/face_play.cpp   # 25.12.2026 (S192): the contours as they are edited, the face alive (the section Faces)
    src/texpacks.cpp src/dcme_texpacks.cpp   # 07.12.2026 (S109): the texture pack import apart (texpacks.h; the game builds it in)
    src/workers.cpp   # 08.12.2026 (S110): its threads, memory, disk and progress (workers.h)
    src/rides.cpp   # 25.12.2026 (S193): the rides of a room - a lift's walls, a tunnel running past (rides.h)
    src/smooth.cpp   # 09.12.2026 (S113): the bake key "smooth" - faceted round objects by one rule for every room (smooth.h)
    src/editmesh.cpp)   # 10.12.2026 (S118): a mod's edits of a room over his bake - mods\<pack>\rooms\STxxx\edit_mesh.json (editmesh.h)
# 25.12.2026 (S192): the frames of an HD face - the game's own code (dc_facehd.h, dc_facehd.cpp), copies byte for byte: with the game's
# sources beside it a build stops when they are not the same (the public source has no such folder)
set(DC_GAME_SRC "${CMAKE_CURRENT_SOURCE_DIR}/../../Dev_Clean/psxrecomp_v0823/runtime/src")
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/src/dc_facehd.cpp")
    list(APPEND CORE_SRC src/dc_facehd.cpp)
    if(EXISTS "${DC_GAME_SRC}/dc_facehd.cpp")
        add_custom_target(facehd_same
            COMMAND ${CMAKE_COMMAND} -E compare_files "${DC_GAME_SRC}/dc_facehd.cpp" "${CMAKE_CURRENT_SOURCE_DIR}/src/dc_facehd.cpp"
            COMMAND ${CMAKE_COMMAND} -E compare_files "${DC_GAME_SRC}/dc_facehd.h" "${CMAKE_CURRENT_SOURCE_DIR}/src/dc_facehd.h"
            COMMAND ${CMAKE_COMMAND} -E compare_files "${DC_GAME_SRC}/dc_aobake.h" "${CMAKE_CURRENT_SOURCE_DIR}/src/dc_aobake.h"   # 26.12.2026 (S199): the contact shadows' law
            COMMENT "dc_facehd.*, dc_aobake.h: as in the game")
    endif()
endif()
set(CORE_LIBS mfplat mfreadwrite mfuuid ole32 windowscodecs)

# консольная версия: экспорт, конвертация, проверки (для автотестов и для тех, кто любит командную строку)
# 06.11.2026: room_vm.cpp (the engine of R5/R6) is in CORE_SRC since its fixes landed
add_executable(DCME_Cli src/cli_main.cpp ${CORE_SRC})
target_include_directories(DCME_Cli PRIVATE src)
target_link_libraries(DCME_Cli PRIVATE ${CORE_LIBS})
target_compile_definitions(DCME_Cli PRIVATE _CRT_SECURE_NO_WARNINGS NOMINMAX)
# 16.12.2026 (S149, a tooltip of Keypad codes printed garbage): a class object (std::string) passed into the "..." of a
# printf-style call (ImGui::Text, SetTooltip, strfmt) gives the function the object, not its text - C4840 on and an error
target_compile_options(DCME_Cli PRIVATE /utf-8 /MP /W3 /wd4244 /wd4267 /wd4305 /w14840 /we4840)
set_target_properties(DCME_Cli PROPERTIES OUTPUT_NAME "DinoCrisisME_Studio_cli")
if(TARGET facehd_same)
    add_dependencies(DCME_Cli facehd_same)
endif()

if(EXISTS "${CMAKE_SOURCE_DIR}/src/main.cpp")
add_executable(DCME_Studio WIN32
    src/main.cpp
    src/ui.cpp
    src/ui_tree.cpp
    src/ui_edit.cpp
    src/ui_view.cpp
    src/ui_packs.cpp
    src/ui_modes.cpp
    src/ui_test.cpp
    src/ui_scenario.cpp
    src/ui_probe_manip.cpp
    src/manip.cpp
    src/ui_texts.cpp
    src/ui_look.cpp
    src/ui_textures.cpp
    src/ui_history.cpp
    src/ui_tables.cpp
    src/ui_limits.cpp
    src/ui_doors.cpp
    src/ui_map.cpp
    src/ui_level.cpp
    src/ui_flags.cpp
    src/ui_cams.cpp
    src/ui_rooms.cpp
    src/ui_coll.cpp
    src/ui_camcoll.cpp
    src/ui_lights.cpp
    src/ui_pick.cpp
    src/ui_ride.cpp   # 25.12.2026 (S193): the rides on the Light sources page
    src/ui_polyuv.cpp
    src/ui_yours.cpp
    src/ui_replace.cpp
    src/ui_repcheck.cpp
    src/modelcheck.cpp
    src/retarget.cpp
    src/ui_retarget.cpp
    src/collroom.cpp
    deps/ufbx/ufbx.c
    src/ui_mymod.cpp
    src/mymod.cpp
    src/gamefind.cpp
    src/ui_find.cpp
    src/ui_tstate.cpp
    src/ui_pos.cpp
    src/ui_cheats.cpp
    src/ui_mods.cpp
    src/ui_mods_media.cpp
    src/mods_view.cpp
    src/mods_scan.cpp
    src/view3d.cpp
    src/roomcalc.cpp
    src/ui_script_vm.cpp
    src/ui_scn_timeline.cpp
    src/ui_crawl.cpp
    src/ui_iface.cpp
    src/ui_faces.cpp
    ${CORE_SRC}
    ${IMGUI}/imgui.cpp
    ${IMGUI}/imgui_draw.cpp
    ${IMGUI}/imgui_tables.cpp
    ${IMGUI}/imgui_widgets.cpp
    ${IMGUI}/imgui_impl_sdl2.cpp
    ${IMGUI}/imgui_impl_opengl3.cpp
    src/app.rc
)
target_include_directories(DCME_Studio PRIVATE src ${IMGUI} ${SDL2_DIR_ROOT}/include)
target_link_directories(DCME_Studio PRIVATE ${SDL2_DIR_ROOT}/lib/x64)
target_link_libraries(DCME_Studio PRIVATE SDL2 SDL2main opengl32 shell32 ole32 comdlg32 uuid ${CORE_LIBS})
target_compile_definitions(DCME_Studio PRIVATE _CRT_SECURE_NO_WARNINGS NOMINMAX UNICODE _UNICODE IMGUI_ENABLE_TEST_ENGINE)   # 08.11.2026 (S22f): the hooks of --ui-crawl (off unless it runs)
target_compile_options(DCME_Studio PRIVATE /utf-8 /MP /W3 /wd4244 /wd4267 /wd4305 /w14840 /we4840)   # (S149) C4840 as DCME_Cli
set_target_properties(DCME_Studio PROPERTIES OUTPUT_NAME "DinoCrisisME_Studio")
if(TARGET facehd_same)
    add_dependencies(DCME_Studio facehd_same)
endif()
add_custom_command(TARGET DCME_Studio POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${SDL2_DIR_ROOT}/lib/x64/SDL2.dll" "$<TARGET_FILE_DIR:DCME_Studio>")
endif()
