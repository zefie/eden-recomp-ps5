# eden - ReXGlue recompiled project (Child of Eden)
cmake_minimum_required(VERSION 3.25)
project(eden LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

add_subdirectory("${REXSDK_DIR}" rexglue-sdk)
rexglue_project(eden OUTPUT_DIR generated/default)

# OBJECT and never STATIC, an archive drops the REX_EXPORT symbols.
add_library(eden_common OBJECT src/eden_hooks.cpp src/logo.cpp src/online.cpp src/online_linux.cpp)
set_source_files_properties(src/logo.cpp PROPERTIES COMPILE_DEFINITIONS "EDEN_LOGO=\"${CMAKE_SOURCE_DIR}/ps5/logo.bin\"" OBJECT_DEPENDS "${CMAKE_SOURCE_DIR}/ps5/logo.bin")
rexglue_setup_host_library(eden_common)
# The leaderboard server's address, from .env (.env.example)
if(EXISTS ${CMAKE_SOURCE_DIR}/.env)
  file(STRINGS ${CMAKE_SOURCE_DIR}/.env EDEN_ENV REGEX "^EDEN_SERVER_URL=\"[^\"]+\"$")
  set_property(SOURCE src/online.cpp APPEND PROPERTY COMPILE_DEFINITIONS ${EDEN_ENV})
endif()

add_executable(eden src/main.cpp)
rexglue_setup_target(eden)
target_link_libraries(eden PRIVATE eden_common)

# The console's first start, tried on the PC: ninja loader_test, see tests/loader_test.cpp
add_executable(loader_test EXCLUDE_FROM_ALL tests/loader_test.cpp ondevice/disc_image.cpp ondevice/stage_loop.cpp
  ondevice/gamecode_build.cpp ondevice/gamecode_generate.cpp ondevice/gamecode_link.cpp ps5/progress_draw.cpp ${CMAKE_BINARY_DIR}/bridge_test.S)
file(STRINGS ondevice/needs-ps5.txt EDEN_NEEDS)
set(EDEN_BRIDGE ".section .rodata\n")
set(EDEN_TABLE ".data\n.balign 8\n.globl eden_exports, eden_exports_end, eden_imports, eden_imports_end\neden_exports:\n")
foreach(n IN LISTS EDEN_NEEDS)
  string(APPEND EDEN_BRIDGE "n_${n}: .asciz \"${n}\"\n")
  string(APPEND EDEN_TABLE ".quad n_${n}, main\n")
endforeach()
file(WRITE ${CMAKE_BINARY_DIR}/bridge_test.S "${EDEN_BRIDGE}${EDEN_TABLE}eden_exports_end:\neden_imports: eden_imports_end: .quad 0\n.section .note.GNU-stack,\"\",@progbits\n")
enable_language(ASM)
target_include_directories(loader_test PRIVATE ondevice ps5 ${REXSDK_DIR}/src ${REXSDK_DIR}/src/codegen ${REXSDK_DIR}/thirdparty/FFmpeg
  ${REXSDK_DIR}/thirdparty/tomlplusplus/include ${REXSDK_DIR}/thirdparty/inja/single_include ${REXSDK_DIR}/thirdparty/inja/third_party/include)
target_compile_definitions(loader_test PRIVATE EDEN_MANIFEST="${CMAKE_SOURCE_DIR}/build/ps5-title/embed/manifest.toml"
  EDEN_PROGRESS_TEXT="${CMAKE_SOURCE_DIR}/ps5/progress_text.bin" EDEN_PROGRESS_PICTURE="${CMAKE_SOURCE_DIR}/ps5/progress_picture.bin")
target_link_libraries(loader_test PRIVATE rexcodegen rexkernel rexfilesystem rexbase libavcodec libavutil)
