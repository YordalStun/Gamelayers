cmake_minimum_required(VERSION 3.24)
project(LobbyTapes LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

option(GL_CLIENT "Build the Windows client" ${WIN32})
option(GL_SERVER "Build the friend server" ON)
option(GL_TESTS  "Build unit tests" ON)

# ---- Version: one build number for client and server -----------------------
set(GL_GEN_DIR "${CMAKE_BINARY_DIR}/generated")
file(MAKE_DIRECTORY "${GL_GEN_DIR}/gl")
add_custom_target(gl_version ALL
  COMMAND ${CMAKE_COMMAND} -DSRC_DIR=${CMAKE_SOURCE_DIR} -DOUT_FILE=${GL_GEN_DIR}/gl/build_info.h
          -P ${CMAKE_SOURCE_DIR}/cmake/GenerateVersion.cmake
  BYPRODUCTS ${GL_GEN_DIR}/gl/build_info.h
  COMMENT "Stamping build number")
execute_process(COMMAND ${CMAKE_COMMAND} -DSRC_DIR=${CMAKE_SOURCE_DIR} -DOUT_FILE=${GL_GEN_DIR}/gl/build_info.h
                -P ${CMAKE_SOURCE_DIR}/cmake/GenerateVersion.cmake)

if(MINGW)
  add_compile_definitions(WIN32_LEAN_AND_MEAN NOMINMAX UNICODE _UNICODE _WIN32_WINNT=0x0A00 WINVER=0x0A00)
  # Ship without MinGW runtime DLLs.
  add_link_options(-static -static-libgcc -static-libstdc++)
endif()
# Release binaries are stripped (see gl_strip); the test runner keeps symbols
# so a crash on CI can be traced to a line.
set(GL_STRIP OFF)
if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU" AND CMAKE_BUILD_TYPE STREQUAL "Release")
  set(GL_STRIP ON)
  add_compile_options(-g1)
endif()
function(gl_strip target)
  if(GL_STRIP)
    target_link_options(${target} PRIVATE -s)
  endif()
endfunction()

# ---- Third party -----------------------------------------------------------
add_library(nlohmann_json INTERFACE)
target_include_directories(nlohmann_json SYSTEM INTERFACE ${CMAKE_SOURCE_DIR}/third_party)

include(FetchContent)
FetchContent_Declare(sqlite3
  URL https://www.sqlite.org/2025/sqlite-amalgamation-3500400.zip
  URL_HASH SHA256=1d3049dd0f830a025a53105fc79fd2ab9431aea99e137809d064d8ee8356b032
  DOWNLOAD_EXTRACT_TIMESTAMP TRUE)

# ---- Common (portable, shared by client, server and tests) -----------------
add_subdirectory(common)
if(GL_SERVER)
  add_subdirectory(server)
endif()
if(GL_CLIENT)
  add_subdirectory(client)
endif()
if(GL_TESTS)
  enable_testing()
  add_subdirectory(tests)
endif()
