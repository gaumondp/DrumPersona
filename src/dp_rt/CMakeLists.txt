# dp_rt -- realtime plumbing (L4): the lock-free bar cache + compose worker.
# Depends on dp_compose; pure C++ + std::thread (no JUCE).

find_package(Threads REQUIRED)

add_library(dp_rt STATIC
    src/bar_cache.cpp
    src/export_timeline.cpp)

target_include_directories(dp_rt PUBLIC include)
target_compile_features(dp_rt PUBLIC cxx_std_17)
target_link_libraries(dp_rt PUBLIC dp_compose dp_model dp_engine Threads::Threads)

if (DP_BUILD_TESTS)
    add_executable(dp_rt_tests tests/bar_cache_test.cpp tests/emit_test.cpp tests/rt_snapshot_test.cpp
                               tests/export_timeline_test.cpp tests/play_clock_test.cpp
                               tests/shipped_moods_test.cpp)
    # dp_model comes through dp_rt (PUBLIC); listing it again duplicates it on the link line.
    target_link_libraries(dp_rt_tests PRIVATE dp_rt Catch2::Catch2WithMain)
    target_compile_definitions(dp_rt_tests PRIVATE
        DP_ASSETS_XML_DIR="${CMAKE_SOURCE_DIR}/../assets-xml")
    catch_discover_tests(dp_rt_tests PROPERTIES LABELS core)
endif()
