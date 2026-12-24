add_executable(gl_tests main.cpp test_common.cpp
  test_clip_edit.cpp test_league.cpp test_cs2.cpp test_benchmark.cpp test_invite.cpp test_update.cpp test_first_setup.cpp)
target_link_libraries(gl_tests PRIVATE gl_common)
if(GL_SERVER)
  target_sources(gl_tests PRIVATE test_server.cpp)
  target_link_libraries(gl_tests PRIVATE gl_server_lib)
endif()
add_test(NAME gl_tests COMMAND gl_tests)
