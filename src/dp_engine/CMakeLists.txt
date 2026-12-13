# dp_engine -- Kit->Bridge MIDI pipeline + arrangement (L3). Depends on
# dp_model/dp_compose; pure C++, no JUCE.

add_library(dp_engine STATIC
    src/bridge.cpp
    src/polygon.cpp
    src/rhythm_view.cpp
    src/smf.cpp)

target_include_directories(dp_engine PUBLIC include)
target_compile_features(dp_engine PUBLIC cxx_std_17)
target_link_libraries(dp_engine PUBLIC dp_model dp_compose)

if (DP_BUILD_TESTS)
    add_executable(dp_engine_tests tests/bridge_test.cpp tests/polygon_test.cpp tests/rhythm_view_test.cpp tests/smf_test.cpp)
    target_link_libraries(dp_engine_tests PRIVATE dp_engine Catch2::Catch2WithMain)
    catch_discover_tests(dp_engine_tests PROPERTIES LABELS core)
endif()
