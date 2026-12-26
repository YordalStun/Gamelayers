add_library(gl_common STATIC
  src/version.cpp
  src/log.cpp
  src/config.cpp
  src/session.cpp
  src/clip_edit.cpp
  src/games.cpp
  src/game_lines.cpp
  src/highlights.cpp
  src/deadlock.cpp
  src/storage_policy.cpp
  src/schedule.cpp
  src/invite.cpp
  src/lan.cpp
  src/league.cpp
  src/cs2.cpp
  src/packs.cpp
  src/pack_expr.cpp
  src/pack_engine.cpp
  src/pack_io.cpp
  src/pack_replay.cpp
  src/unpack.cpp
  src/pack_index.cpp src/look_change.cpp src/themes.cpp
  src/match.cpp
  src/util.cpp
  src/background.cpp
  src/audio_match.cpp
  src/benchmark.cpp
  src/first_setup.cpp
  src/update.cpp
  src/release_key.cpp
)
add_dependencies(gl_common gl_version)
if(WIN32)
  target_link_libraries(gl_common PUBLIC ws2_32)
endif()
target_include_directories(gl_common PUBLIC include ${GL_GEN_DIR})
target_link_libraries(gl_common PUBLIC nlohmann_json)
if(NOT WIN32)
  find_package(Threads REQUIRED)
  target_link_libraries(gl_common PUBLIC Threads::Threads)
endif()
