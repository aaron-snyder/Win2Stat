cmake_minimum_required(VERSION 3.21)
project(Win2Stat VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

include(FetchContent)
set(BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(BUILD_GAMES OFF CACHE BOOL "" FORCE)
set(SUPPORT_MODULE_RMODELS OFF CACHE BOOL "" FORCE)
set(SUPPORT_MODULE_RAUDIO OFF CACHE BOOL "" FORCE)
FetchContent_Declare(
  raylib
  GIT_REPOSITORY https://github.com/raysan5/raylib.git
  GIT_TAG 5.5
  GIT_SHALLOW TRUE
)
FetchContent_MakeAvailable(raylib)

add_executable(win2stat WIN32 src/main.cpp)
target_link_libraries(win2stat PRIVATE raylib shell32)
target_compile_definitions(win2stat PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)

if(MSVC)
  target_compile_options(win2stat PRIVATE /W4 /permissive- /utf-8)
else()
  target_compile_options(win2stat PRIVATE -Wall -Wextra -Wpedantic)
  target_link_options(win2stat PRIVATE -static-libgcc -static-libstdc++)
endif()

set_target_properties(win2stat PROPERTIES
  OUTPUT_NAME "Win2Stat"
  VS_DEBUGGER_WORKING_DIRECTORY "$<TARGET_FILE_DIR:win2stat>"
)

add_custom_command(TARGET win2stat POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E copy_directory
          "${CMAKE_CURRENT_SOURCE_DIR}/assets"
          "$<TARGET_FILE_DIR:win2stat>/assets"
  COMMENT "Copying Win2Stat font assets"
)

install(TARGETS win2stat RUNTIME DESTINATION .)

option(WIN2STAT_BUILD_TESTS "Build Windows filesystem and rendered UI regression tests" OFF)
if(WIN2STAT_BUILD_TESTS)
  enable_testing()
  add_executable(win2stat_tests tests/app_tests.cpp)
  target_link_libraries(win2stat_tests PRIVATE raylib shell32)
  target_compile_definitions(win2stat_tests PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
  if(MSVC)
    target_compile_options(win2stat_tests PRIVATE /W4 /permissive- /utf-8)
  else()
    target_compile_options(win2stat_tests PRIVATE -Wall -Wextra -Wpedantic)
    target_link_options(win2stat_tests PRIVATE -static-libgcc -static-libstdc++)
  endif()
  add_dependencies(win2stat_tests win2stat)
  add_test(NAME win2stat_regression COMMAND win2stat_tests)
  set_tests_properties(win2stat_regression PROPERTIES TIMEOUT 60)
endif()
