cmake_minimum_required(VERSION 3.25)

if(POLICY CMP0177)
    # Policy CMP0177: install() DESTINATION paths are normalized
    # Introduced in CMake 3.31
    cmake_policy(SET CMP0177 NEW)
endif()

if(POLICY CMP0069)
    # Policy CMP0069: INTERPROCEDURAL_OPTIMIZATION is enforced when enabled.  The vendored
    # libmad (code/thirdparty/libmad/CMakeLists.txt:19 and :178) does not set the policy, so
    # every configure printed two CMake dev warnings asking for exactly this line.
    # `cmake_policy(SET)` alone does NOT reach it: the subproject's own
    # cmake_minimum_required() resets the policy scope, which is precisely what
    # CMAKE_POLICY_DEFAULT_CMP0069 is for -- it is inherited through that reset.  Both are
    # set, so this project's own targets and the vendored subprojects agree.
    cmake_policy(SET CMP0069 NEW)
    set(CMAKE_POLICY_DEFAULT_CMP0069 NEW)
endif()

list(APPEND CMAKE_MODULE_PATH ${CMAKE_SOURCE_DIR}/cmake)
include(identity)

project(${PROJECT_NAME} VERSION ${PROJECT_VERSION} LANGUAGES C CXX)

# ---------------------------------------------------------------------------
# THE MULTITHREADING SWITCH (uivk-mt, docs/uivk-mt_design.md T4).
#
# EF2_MULTITHREAD (default ON) builds the worker-pool layer (code/qcommon/
# q_jobs.c) into the client and into the renderer module and turns the
# parallel dispatch on.  EF2_MULTITHREAD=0 compiles the layer away entirely:
# q_jobs.c then answers every call with the inline serial loop, no thread is
# created anywhere and every consumer executes the byte-identical sequential
# code it executed before this change.  That zero-config build is the standing
# proof that the threads are OPTIONAL, and the rollback path if a device
# ever misbehaves.
#
# The simulation is never threaded under either value: fgame, cgame, the
# script interpreter and the server frame stay on the main thread
# unconditionally (the parity law, design doc S0).
# ---------------------------------------------------------------------------
option(EF2_MULTITHREAD "Build the worker-pool threading layer (uivk-mt)" ON)

if(EF2_MULTITHREAD)
    add_compile_definitions(EF2_MULTITHREAD=1)
else()
    add_compile_definitions(EF2_MULTITHREAD=0)
endif()

option(BUILD_SERVER "Build dedicated server" ON)
option(BUILD_CLIENT "Build client" ON)
option(BUILD_RENDERER_VULKAN "Build the Vulkan renderer" ON)
option(BUILD_GAME_LIBRARIES "Build game module libraries" ON)
option(BUILD_GAME_QVMS "Build game module qvms" ON)
option(BUILD_STANDALONE "Build binaries for standalone games" OFF)

set(EF2_DEFAULT_RENDERER "vulkan" CACHE STRING
    "cl_renderer's compiled default")

option(USE_RENDERER_DLOPEN "Dynamically load the renderer(s)" ON)
option(USE_OPENAL "OpenAL audio" ON)
option(USE_OPENAL_DLOPEN "Dynamically load OpenAL" ON)
option(USE_CODEC_MAD "MP3 support" ON)
option(USE_FREETYPE "Freetype font rendering" OFF)

option(USE_INTERNAL_LIBS "Use internally packaged libraries" ON)
option(USE_INTERNAL_SDL "Use internal SDL binary (if available)" ${USE_INTERNAL_LIBS})
option(USE_INTERNAL_ZLIB "Use internal copy of zlib" ${USE_INTERNAL_LIBS})
option(USE_INTERNAL_JPEG "Use internal copy of libjpeg" ${USE_INTERNAL_LIBS})
option(USE_INTERNAL_MAD "Use internal copy of libmad" ${USE_INTERNAL_LIBS})

# Release build by default, set externally if you want something else
if(NOT CMAKE_CONFIGURATION_TYPES AND NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

# Try to enable LTO by default (skip MSVC where /GL triggers LNK2005 on _Avx2WmemEnabledWeakValue in VS 17.14)
include(CheckIPOSupported)
check_ipo_supported(RESULT IPO_SUPPORTED)
if(IPO_SUPPORTED AND NOT MSVC)
    set(CMAKE_INTERPROCEDURAL_OPTIMIZATION TRUE)
    set(CMAKE_INTERPROCEDURAL_OPTIMIZATION_DEBUG FALSE)
endif()

set(CMAKE_C_STANDARD 17)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_SHARED_LIBRARY_PREFIX "")

set(SOURCE_DIR ${CMAKE_SOURCE_DIR}/code)

# Enable unit testing
include(CTest)

if(DEFINED ENV{SOURCE_DATE_EPOCH})
    string(TIMESTAMP PRODUCT_DATE "%b %d %Y" UTC)
    add_compile_definitions(PRODUCT_DATE="${PRODUCT_DATE}")
endif()

include(compilers/all)
include(platforms/all)
include(libraries/all)
include(deploy/all)

include(version)

include(server)
include(renderer_vulkan)
include(client)
include(basegame)
#include(missionpack)
# OpenMoHAA's multi-game launcher (launch_provenanceef2_{base,spearhead,breakthrough})
# is gone: retail EF2 ships a single executable and the three launcher binaries
# differed only in the `+set com_target_game N` argument they injected, which
# selects a targeting layer this tree no longer has.

include(post_configure)
#include(installer)
