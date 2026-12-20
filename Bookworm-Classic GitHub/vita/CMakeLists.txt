cmake_minimum_required(VERSION 3.10)
if(NOT DEFINED CMAKE_TOOLCHAIN_FILE)
  if(DEFINED ENV{VITASDK})
    set(CMAKE_TOOLCHAIN_FILE "$ENV{VITASDK}/share/vita.toolchain.cmake" CACHE PATH "toolchain file")
  else()
    message(FATAL_ERROR "VITASDK is not defined")
  endif()
endif()
project(BookwormVita CXX C)

# the version lives in platform/bookworm_version.h: "0.00.NN" (test builds) -> VPK version "00.NN"; "1.00" (release) -> VPK version "01.00"
file(STRINGS ${CMAKE_SOURCE_DIR}/../platform/bookworm_version.h _verline REGEX "BOOKWORM_VITA_VERSION")
string(REGEX MATCH "\"([0-9]+)\\.([0-9]+)\"" _v2 "${_verline}")
if(_v2)
  set(_major ${CMAKE_MATCH_1})
  set(_minor ${CMAKE_MATCH_2})
  string(LENGTH "${_major}" _ml)
  if(_ml LESS 2)
    set(_major "0${_major}")
  endif()
  string(LENGTH "${_minor}" _nl)
  if(_nl LESS 2)
    set(_minor "0${_minor}")
  endif()
  set(APP_VERSION "${_major}.${_minor}")
else()
  string(REGEX MATCH "\"[0-9]+\\.([0-9]+)\\.([0-9]+)\"" _vm "${_verline}")
  if(_vm)
    set(APP_VERSION "${CMAKE_MATCH_1}.${CMAKE_MATCH_2}")
  else()
    set(APP_VERSION "00.20")
  endif()
endif()

# Release by default: no diagnostics in log.txt and no allocation profiler (see platform/zuma_log.h).
#   BOOKWORM_DEBUG=ON sh vita/build.sh   -> debug build (all [tags] lines, watchdog, 300-frame stats, heap profiler)
option(BOOKWORM_DEBUG "Verbose diagnostics + heap profiler in log.txt" OFF)
set(TITLE_ID "BKWMCLSIC")
set(APP_NAME "Bookworm Classic")
include("$ENV{VITASDK}/share/vita.cmake" REQUIRED)

# OUT_DIR = the translator output folder (default out_all), relative to the project root (the parent of vita/)
if(NOT DEFINED OUT_DIR)
  set(OUT_DIR out_all)
endif()
get_filename_component(ROOT "${CMAKE_SOURCE_DIR}/.." ABSOLUTE)
set(GEN "${ROOT}/${OUT_DIR}")

# every translated .cpp (the translator is not given BookwormClassic, the Android host, so there is nothing to exclude)
file(GLOB GEN_SRC "${GEN}/*.cpp")

set(PLATFORM_SRC
  ${ROOT}/platform/bookworm_main.cpp
  ${ROOT}/platform/intro_video.c
  ${ROOT}/platform/bookworm_platform.cpp
  ${ROOT}/platform/bookworm_native.cpp
  ${ROOT}/platform/bookworm_texpack.cpp
  ${ROOT}/platform/bookworm_music.cpp
  ${ROOT}/platform/xna_shim.cpp
  ${ROOT}/platform/vita_gfx.cpp
  ${ROOT}/platform/vita_audio.cpp
  ${ROOT}/platform/vita_input.cpp
  ${ROOT}/platform/vita_memtrack.cpp
)

set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} -Wl,-q -O2 -mfpu=neon -Wall -Wno-unused-function -std=gnu11")
set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -Wl,-q -O2 -mfpu=neon -w -std=gnu++17 -fexceptions -frtti -Wno-trigraphs -g1")

# vita-elf-create needs ~1.4 KB of free room after segment 0 (code+rodata) for the SCE import tables; when the text
# segment happens to end right at the next page, it fails with "Cannot allocate N bytes for SCE data at end of segment 0".
# build.sh retries with a bigger ZUMA_TEXT_PAD (bytes of dead padding placed in the text segment) until it fits.
if(NOT DEFINED ZUMA_TEXT_PAD)
  set(ZUMA_TEXT_PAD 0)
endif()
file(WRITE "${CMAKE_BINARY_DIR}/zuma_pad.c" "__attribute__((used, section(\".text.zumapad\"))) const char zuma_text_pad[${ZUMA_TEXT_PAD} + 4] = {1};\n")
set(VORBIS_SRC ${CMAKE_SOURCE_DIR}/third_party/stb_vorbis.c)
if(EXISTS ${VORBIS_SRC})
  set_source_files_properties(${VORBIS_SRC} PROPERTIES COMPILE_FLAGS "-O2 -w")
  list(APPEND PLATFORM_SRC ${VORBIS_SRC})
  set(HAVE_VORBIS TRUE)
endif()
set_source_files_properties(${ROOT}/platform/bookworm_native.cpp ${ROOT}/platform/bookworm_texpack.cpp PROPERTIES COMPILE_FLAGS "-O3")   # image decoding, pixel loops, compression
add_executable(BookwormVita ${GEN_SRC} ${PLATFORM_SRC} ${CMAKE_BINARY_DIR}/zuma_pad.c)
if(HAVE_VORBIS)
  target_compile_definitions(BookwormVita PRIVATE BOOKWORM_HAVE_VORBIS=1)
endif()
# platform/ first: a hand-written X.h replaces a generated X.h
if(BOOKWORM_DEBUG)
  target_compile_definitions(BookwormVita PRIVATE ZUMA_DEBUG=1)   # the C++ sources keep the old macro name
else()
  target_compile_definitions(BookwormVita PRIVATE ZUMA_RELEASE=1)
endif()
target_include_directories(BookwormVita BEFORE PRIVATE ${ROOT}/platform ${ROOT}/runtime ${GEN})
target_include_directories(BookwormVita PRIVATE ${CMAKE_SOURCE_DIR}/third_party)   # stb_image.h, minimp3.h (see build.sh)

target_link_libraries(BookwormVita
  vitaGL vitashark mathneon SceShaccCgExt taihen_stub SceShaccCg_stub
  SceGxm_stub SceDisplay_stub SceCtrl_stub SceMotion_stub SceTouch_stub SceAudio_stub SceAppMgr_stub SceSysmodule_stub
  SceAppUtil_stub SceNpManager_stub SceRegistryMgr_stub SceCommonDialog_stub SceKernelDmacMgr_stub ScePower_stub SceSysmem_stub SceAvPlayer_stub SceRtc_stub
  pthread stdc++ m c
)

vita_create_self(eboot.bin BookwormVita)
set(VITA_MKSFOEX_FLAGS "${VITA_MKSFOEX_FLAGS} -d ATTRIBUTE2=12")
# Intro videos: put popcap_logo.mp4 and soe_logo.mp4 in vita/USRDIR/movies/ -> bundled as app0:USRDIR/movies/ (same layout as Insaniquarium).
# If absent the game falls back to ux0:data/bookworm-classic/movies/.
set(INTRO_FILES "")
foreach(m popcap_logo.mp4 soe_logo.mp4)
  if(EXISTS ${CMAKE_SOURCE_DIR}/USRDIR/movies/${m})
    list(APPEND INTRO_FILES ${CMAKE_SOURCE_DIR}/USRDIR/movies/${m} USRDIR/movies/${m})
    message(STATUS "Bundling intro video ${m}")
  else()
    message(WARNING "vita/USRDIR/movies/${m} not found - NOT bundled into the VPK")
  endif()
endforeach()
vita_create_vpk(BookwormVita.vpk ${TITLE_ID} eboot.bin
  VERSION "${APP_VERSION}"
  NAME "${APP_NAME}"
  FILE
    ${CMAKE_SOURCE_DIR}/sce_sys/icon0.png sce_sys/icon0.png
    ${CMAKE_SOURCE_DIR}/sce_sys/pic0.png sce_sys/pic0.png
    ${CMAKE_SOURCE_DIR}/sce_sys/livearea/contents/bg0.png sce_sys/livearea/contents/bg0.png
    ${CMAKE_SOURCE_DIR}/sce_sys/livearea/contents/startup.png sce_sys/livearea/contents/startup.png
    ${CMAKE_SOURCE_DIR}/sce_sys/livearea/contents/template.xml sce_sys/livearea/contents/template.xml
    ${INTRO_FILES}
)
