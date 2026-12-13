# dp_time -- timing primitives (L0). Pure C++, no deps.

add_library(dp_time STATIC
    src/time.cpp
    src/time_map.cpp)

target_include_directories(dp_time PUBLIC include)
target_compile_features(dp_time PUBLIC cxx_std_17)

if (DP_BUILD_TESTS)
    find_package(Threads REQUIRED)
    add_executable(dp_time_tests tests/time_test.cpp tests/time_map_test.cpp)
    target_link_libraries(dp_time_tests PRIVATE dp_time Catch2::Catch2WithMain Threads::Threads)
    catch_discover_tests(dp_time_tests PROPERTIES LABELS core)
endif()
