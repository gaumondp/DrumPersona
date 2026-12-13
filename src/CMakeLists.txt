cmake_minimum_required(VERSION 3.22)
project(DrumPersona VERSION 0.0.1 LANGUAGES C CXX)

# A single-config build (Ninja/Make) with no type compiles with no -O at all.
# Default to Release so what is heard in a DAW is what CI builds.
if (NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

# The C++/JUCE build of DrumPersona. Pure
# core modules (dp_time, dp_model, dp_compose, dp_engine) have no audio/JUCE
# dependency and are unit-tested on their own; the plugin target wires them to
# JUCE.

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
# The core libraries are linked into the plug-in's shared object (Linux needs -fPIC).
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

option(DP_BUILD_TESTS "Build the pure-core unit tests (Catch2)" ON)
option(DP_BUILD_PLUGIN "Build the JUCE plugin target" OFF)
option(DP_WERROR "Treat the compiler's warnings on our own code as errors (CI)" OFF)

# The warnings our own code is held to, linked PRIVATE to each of our targets: never to the
# vendored code under third_party/ (its own targets, built with -w as published).
# missing-field-initializers is off: a partial aggregate initialiser ({ kind, bars }) is how
# this code fills a struct whose other members have defaults.
add_library(dp_warnings INTERFACE)
if (MSVC)
    target_compile_options(dp_warnings INTERFACE /W4 $<$<BOOL:${DP_WERROR}>:/WX>)
else()
    target_compile_options(dp_warnings INTERFACE -Wall -Wextra -Wpedantic -Wno-missing-field-initializers
                                                 $<$<BOOL:${DP_WERROR}>:-Werror>)
endif()

# The fetched sources (Catch2, JUCE, clap-juce-extensions) are downloaded once, into DP_FETCH_CACHE,
# and shared by every build tree. Each tree keeps its own sub-build and build: they depend on its
# generator and configuration, so two trees sharing them (a Makefiles one and a Ninja one, a Debug
# and a Release) would break each other.
include(FetchContent)
set(DP_FETCH_CACHE "$ENV{HOME}/.juce_cache" CACHE PATH "Where the fetched sources are kept, for every build")

if (DP_BUILD_TESTS)
    FetchContent_Declare(Catch2
        GIT_REPOSITORY https://github.com/catchorg/Catch2.git
        # v3.7.1, pinned by commit (a tag can be moved; no GIT_SHALLOW with a commit).
        GIT_TAG fa43b77429ba76c462b1898d6cd2f2d7a9416b14
        SOURCE_DIR "${DP_FETCH_CACHE}/catch2-src")
    FetchContent_MakeAvailable(Catch2)
    list(APPEND CMAKE_MODULE_PATH ${catch2_SOURCE_DIR}/extras)
    include(CTest)
    include(Catch)
endif()

add_subdirectory(dp_time)
add_subdirectory(dp_model)
add_subdirectory(dp_compose)
add_subdirectory(dp_engine)
add_subdirectory(dp_rt)
add_subdirectory(dp_synth)
add_subdirectory(dp_tools)

foreach (target dp_time dp_model dp_compose dp_engine dp_rt dp_synth dp_synth_measure dp_render)
    target_link_libraries(${target} PRIVATE dp_warnings)
endforeach()
if (DP_BUILD_TESTS)
    foreach (target dp_time_tests dp_model_tests dp_compose_tests dp_engine_tests dp_rt_tests dp_synth_tests)
        target_link_libraries(${target} PRIVATE dp_warnings)
    endforeach()
endif()

# Plugin target (JUCE). Off by default so the pure core builds and tests
# without fetching JUCE; enable with -DDP_BUILD_PLUGIN=ON.
if (DP_BUILD_PLUGIN)
    add_subdirectory(plugin)
endif()
