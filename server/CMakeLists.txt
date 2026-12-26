FetchContent_MakeAvailable(sqlite3)
add_library(gl_sqlite3 STATIC ${sqlite3_SOURCE_DIR}/sqlite3.c)
target_include_directories(gl_sqlite3 PUBLIC ${sqlite3_SOURCE_DIR})
target_compile_definitions(gl_sqlite3 PRIVATE SQLITE_THREADSAFE=1 SQLITE_OMIT_LOAD_EXTENSION SQLITE_DQS=0)

if(WIN32)
  # Static OpenSSL built by tools/build-openssl-win64.sh
  set(_ossl ${CMAKE_SOURCE_DIR}/third_party/openssl-win64)
  if(NOT EXISTS ${_ossl}/lib64/libssl.a)
    message(FATAL_ERROR "OpenSSL for Windows not found. Run tools/build-openssl-win64.sh first.")
  endif()
  add_library(OpenSSL::Crypto STATIC IMPORTED)
  set_target_properties(OpenSSL::Crypto PROPERTIES IMPORTED_LOCATION ${_ossl}/lib64/libcrypto.a
    INTERFACE_INCLUDE_DIRECTORIES ${_ossl}/include INTERFACE_LINK_LIBRARIES "ws2_32;crypt32;bcrypt;user32;advapi32")
  add_library(OpenSSL::SSL STATIC IMPORTED)
  set_target_properties(OpenSSL::SSL PROPERTIES IMPORTED_LOCATION ${_ossl}/lib64/libssl.a
    INTERFACE_INCLUDE_DIRECTORIES ${_ossl}/include INTERFACE_LINK_LIBRARIES OpenSSL::Crypto)
else()
  find_package(OpenSSL 3 REQUIRED)
endif()

add_library(gl_server_lib STATIC src/crypto.cpp src/db.cpp src/server.cpp src/join.cpp src/routes.cpp
  src/admin.cpp src/settings.cpp src/transfers.cpp src/sysinfo.cpp src/proc.cpp src/encoder.cpp src/lan.cpp src/gate.cpp
  src/versions.cpp src/updater.cpp)
target_include_directories(gl_server_lib PUBLIC src ${CMAKE_SOURCE_DIR}/third_party)
target_compile_definitions(gl_server_lib PUBLIC CPPHTTPLIB_OPENSSL_SUPPORT)
target_link_libraries(gl_server_lib PUBLIC gl_common gl_sqlite3 OpenSSL::SSL OpenSSL::Crypto)
if(WIN32)
  target_link_libraries(gl_server_lib PUBLIC ws2_32 crypt32 bcrypt user32 advapi32 shell32 psapi)
else()
  target_link_libraries(gl_server_lib PUBLIC ${CMAKE_DL_LIBS})
endif()

add_executable(gl_server src/main.cpp)
if(WIN32)  # its name, version and icon, so Windows can say what it is
  enable_language(RC)
  target_sources(gl_server PRIVATE res/server.rc)
  set_source_files_properties(res/server.rc PROPERTIES INCLUDE_DIRECTORIES "${GL_GEN_DIR};${CMAKE_SOURCE_DIR}/client/res"
    OBJECT_DEPENDS "${GL_GEN_DIR}/gl/build_info.h")
endif()
target_link_libraries(gl_server PRIVATE gl_server_lib)
install(TARGETS gl_server RUNTIME DESTINATION .)

gl_strip(gl_server)
