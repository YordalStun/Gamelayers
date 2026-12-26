# Lobby Tapes Windows client (LobbyTapes.exe). Cross-compiles with MinGW-w64.
set(GL_FFMPEG_DIR "${CMAKE_SOURCE_DIR}/third_party/ffmpeg-win64" CACHE PATH "Trimmed FFmpeg build (tools/build-ffmpeg-win64.sh)")
if(NOT EXISTS "${GL_FFMPEG_DIR}/include/libavcodec/avcodec.h")
  message(FATAL_ERROR "FFmpeg not found in ${GL_FFMPEG_DIR}. Run tools/build-ffmpeg-win64.sh first.")
endif()

add_library(gl_ffmpeg INTERFACE)
target_include_directories(gl_ffmpeg SYSTEM INTERFACE "${GL_FFMPEG_DIR}/include")
foreach(lib avformat avcodec swscale swresample avutil)
  target_link_libraries(gl_ffmpeg INTERFACE "${GL_FFMPEG_DIR}/lib/lib${lib}.dll.a")
endforeach()

add_executable(LobbyTapes WIN32
  src/app.cpp
  src/app_sound.cpp
  src/archive.cpp
  src/clip_render.cpp
  src/clip_sound.cpp
  src/matches.cpp
  src/crew.cpp
  src/crew_hub.cpp
  src/demo_crew.cpp
  src/cs2_adapter.cpp
  src/local_posts.cpp
  src/pack_adapter.cpp
  src/pack_store.cpp
  src/after_match.cpp
  src/audio_capture.cpp
  src/benchmark.cpp
  src/audio_encoder.cpp
  src/capture_wgc.cpp
  src/hdr.cpp
  src/lan.cpp
  src/scaler.cpp
  src/d3d.cpp
  src/film.cpp
  src/game_detect.cpp
  src/hotkeys.cpp
  src/http.cpp
  src/league_adapter.cpp
  src/multicam.cpp
  src/muxer.cpp
  src/recording_file.cpp
  src/online.cpp
  src/paths.cpp
  src/pictures.cpp
  src/recorder.cpp
  src/screenshots.cpp
  src/selftest.cpp
  src/selftest_clip.cpp
  src/selftest_packs.cpp
  src/selftest_themes.cpp
  src/server_link.cpp
  src/sync.cpp
  src/theme_store.cpp
  src/thumbs.cpp
  src/update_fetch.cpp
  src/updater.cpp
  src/video_encoder.cpp
  src/ui/ambience.cpp
  src/ui/backdrop.cpp
  src/ui/canvas.cpp
  src/ui/look.cpp
  src/ui/look_picker.cpp
  src/ui/gfx.cpp
  src/ui/mark.cpp
  src/ui/library.cpp
  src/ui/match_crew.cpp
  src/ui/match_clip.cpp
  src/ui/match_clip_crew.cpp
  src/ui/clip_save.cpp
  src/ui/clip_tryout.cpp
  src/ui/clip_frames.cpp
  src/ui/clip_wait.cpp
  src/ui/clip_waves.cpp
  src/ui/overlay.cpp
  src/ui/packs_view.cpp
  src/ui/player.cpp
  src/ui/crew_view.cpp
  src/ui/crew_join.cpp
  src/ui/crew_pages.cpp
  src/ui/crew_admin.cpp
  src/ui/settings.cpp
  src/ui/splash.cpp
  src/ui/splash_film.cpp
  src/ui/stage.cpp
  src/ui/film_strip.cpp
  src/ui/edit_line.cpp
  src/ui/svg_path.cpp
  src/ui/setup.cpp
  res/app.rc
)
add_dependencies(LobbyTapes gl_version)
target_include_directories(LobbyTapes PRIVATE src)
set_source_files_properties(res/app.rc PROPERTIES INCLUDE_DIRECTORIES "${GL_GEN_DIR};${CMAKE_CURRENT_SOURCE_DIR}/res")
target_compile_options(LobbyTapes PRIVATE -Wall -Wextra -Wno-unused-parameter -Wno-missing-field-initializers)
target_link_options(LobbyTapes PRIVATE -municode)
target_link_libraries(LobbyTapes PRIVATE gl_common gl_ffmpeg
  d3d11 dxgi d2d1 dxguid dwrite windowscodecs runtimeobject
  mmdevapi ole32 oleaut32 uuid avrt ksuser winmm
  winhttp bcrypt ncrypt version psapi mfplat mfplay mfreadwrite mfuuid propsys crypt32 comctl32 comdlg32 uxtheme dwmapi shcore shell32 user32 gdi32 advapi32 iphlpapi ws2_32)

# The add-on for Euro Truck Simulator 2 (see truck/plugin.cpp). It's on its own: the game loads it.
add_library(LobbyTapesTruck MODULE truck/plugin.cpp)
set_target_properties(LobbyTapesTruck PROPERTIES PREFIX "" OUTPUT_NAME LobbyTapesTruck)
target_include_directories(LobbyTapesTruck SYSTEM PRIVATE "${CMAKE_SOURCE_DIR}/third_party/scs-sdk/include")
target_compile_options(LobbyTapesTruck PRIVATE -Wall -Wextra -Os)
target_link_options(LobbyTapesTruck PRIVATE -s)
target_link_libraries(LobbyTapesTruck PRIVATE ws2_32)
add_dependencies(LobbyTapes LobbyTapesTruck)
target_include_directories(LobbyTapes SYSTEM PRIVATE "${CMAKE_SOURCE_DIR}/third_party/scs-sdk/include")  # the self-test plays the game

# FFmpeg DLLs next to the exe, so it runs straight from the build folder.
add_custom_command(TARGET LobbyTapes POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E copy_if_different ${GL_FFMPEG_DIR}/bin/avcodec-62.dll ${GL_FFMPEG_DIR}/bin/avformat-62.dll
          ${GL_FFMPEG_DIR}/bin/avutil-60.dll ${GL_FFMPEG_DIR}/bin/swresample-6.dll ${GL_FFMPEG_DIR}/bin/swscale-9.dll
          $<TARGET_FILE_DIR:LobbyTapes>)

# Ship a stripped exe, keep the symbols next to it (LobbyTapes.dbg, not shipped)
# so offsets in a user's crash.log map to source lines.
if(GL_STRIP)
  add_custom_command(TARGET LobbyTapes POST_BUILD
    COMMAND ${CMAKE_OBJCOPY} --only-keep-debug $<TARGET_FILE:LobbyTapes> $<TARGET_FILE_DIR:LobbyTapes>/LobbyTapes.dbg
    COMMAND ${CMAKE_OBJCOPY} --strip-all $<TARGET_FILE:LobbyTapes>)
endif()

# The small setup people download first: the splash, then everything else from GitHub. Updates use it too.
add_executable(LobbyTapesSetup WIN32
  setup/main.cpp
  src/http.cpp
  src/update_fetch.cpp
  src/ui/gfx.cpp
  src/ui/mark.cpp
  src/ui/splash.cpp
  src/ui/svg_path.cpp
  setup/setup.rc
)
set_target_properties(LobbyTapesSetup PROPERTIES OUTPUT_NAME "Lobby-Tapes-Setup")
add_dependencies(LobbyTapesSetup gl_version)
target_include_directories(LobbyTapesSetup PRIVATE src)
set_source_files_properties(setup/setup.rc PROPERTIES INCLUDE_DIRECTORIES "${GL_GEN_DIR};${CMAKE_CURRENT_SOURCE_DIR}/res")
target_compile_options(LobbyTapesSetup PRIVATE -Wall -Wextra -Wno-unused-parameter -Wno-missing-field-initializers)
target_link_options(LobbyTapesSetup PRIVATE -municode)
target_link_libraries(LobbyTapesSetup PRIVATE gl_common
  d2d1 dwrite winhttp bcrypt crypt32 version ole32 uuid shell32 user32 gdi32 advapi32 shcore)
gl_strip(LobbyTapesSetup)
