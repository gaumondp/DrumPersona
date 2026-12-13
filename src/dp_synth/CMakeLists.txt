# dp_synth -- the internal sound (L3b). Pure C++, no JUCE: the voice bank, the
# engines and the effects, unit-tested on their own.

add_library(dp_synth STATIC
    src/sound_board.cpp
    src/pad_mix.cpp
    src/patch_edit.cpp
    src/sound_measure.cpp
    src/reverb.cpp
    src/master_bus.cpp
    src/fm_engine.cpp
    src/fm_sysex.cpp
    src/soundfont.cpp
    src/sfz.cpp
    src/sfz_kit.cpp
    src/kit_recipe.cpp)
target_include_directories(dp_synth PUBLIC include)
# SYSTEM: the upstream headers' warnings are not ours to fix.
target_include_directories(dp_synth SYSTEM PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/third_party)
target_compile_features(dp_synth PUBLIC cxx_std_17)
target_link_libraries(dp_synth PUBLIC dp_model)

# Freeverb3 (GPL-2.0-or-later, see NOTICE): only the files of the plate, room and hall,
# built the way Dragonfly Reverb builds them (float, LIBFV3_FLOAT).
set(DP_FV3 ${CMAKE_CURRENT_SOURCE_DIR}/third_party/freeverb3)
add_library(dp_freeverb3 STATIC
    ${DP_FV3}/freeverb/allpass.cpp ${DP_FV3}/freeverb/biquad.cpp ${DP_FV3}/freeverb/comb.cpp
    ${DP_FV3}/freeverb/delay.cpp ${DP_FV3}/freeverb/delayline.cpp ${DP_FV3}/freeverb/earlyref.cpp
    ${DP_FV3}/freeverb/efilter.cpp ${DP_FV3}/freeverb/nrev.cpp ${DP_FV3}/freeverb/nrevb.cpp
    ${DP_FV3}/freeverb/progenitor.cpp ${DP_FV3}/freeverb/progenitor2.cpp ${DP_FV3}/freeverb/revbase.cpp
    ${DP_FV3}/freeverb/slot.cpp ${DP_FV3}/freeverb/strev.cpp ${DP_FV3}/freeverb/utils.cpp
    ${DP_FV3}/freeverb/zrev.cpp ${DP_FV3}/freeverb/zrev2.cpp)
target_include_directories(dp_freeverb3 SYSTEM PUBLIC ${DP_FV3})
target_compile_definitions(dp_freeverb3 PUBLIC LIBFV3_FLOAT)
# Their warnings are not ours to fix. MSVC: /W0, the level its Visual Studio generator writes as a
# project setting (with /w, cl warns that /w overrides the default /W1).
target_compile_options(dp_freeverb3 PRIVATE $<IF:$<CXX_COMPILER_ID:MSVC>,/W0,-w>) # kept as published
target_link_libraries(dp_synth PUBLIC dp_freeverb3)

# msfa (Apache-2.0, see NOTICE): Google's DX7 emulation, only what a note needs.
set(DP_MSFA ${CMAKE_CURRENT_SOURCE_DIR}/third_party/msfa)
add_library(dp_msfa STATIC
    ${DP_MSFA}/dx7note.cc ${DP_MSFA}/env.cc ${DP_MSFA}/exp2.cc ${DP_MSFA}/fm_core.cc
    ${DP_MSFA}/fm_op_kernel.cc ${DP_MSFA}/freqlut.cc ${DP_MSFA}/patch.cc ${DP_MSFA}/pitchenv.cc ${DP_MSFA}/sin.cc)
target_include_directories(dp_msfa SYSTEM PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/third_party)
# Its own files include their siblings without the folder ("synth.h").
target_include_directories(dp_msfa PRIVATE ${DP_MSFA})
target_compile_options(dp_msfa PRIVATE $<IF:$<CXX_COMPILER_ID:MSVC>,/W0,-w>) # kept as published: its warnings are not ours to fix
# Its phase accumulators wrap a signed 32-bit integer on purpose (fm_op_kernel.cc, fm_core.cc):
# -fwrapv makes that wrap defined, so no optimiser may assume it away (UBSan found it).
target_compile_options(dp_msfa PRIVATE $<$<NOT:$<CXX_COMPILER_ID:MSVC>>:-fwrapv>)
# msfa's synth.h has a #warning (no memory barrier: msfa never calls one) that MSVC refuses before
# C++23; naming the macro skips it, the file stays as published.
target_compile_definitions(dp_msfa PUBLIC $<$<CXX_COMPILER_ID:MSVC>:SynthMemoryBarrier>)
# msfa uses M_PI, which MSVC only defines when asked.
target_compile_definitions(dp_msfa PRIVATE $<$<CXX_COMPILER_ID:MSVC>:_USE_MATH_DEFINES>)
target_link_libraries(dp_synth PUBLIC dp_msfa)

# The numbers of every shipped sound, and the fingerprint file the shipped-sound test reads.
add_executable(dp_synth_measure tools/synth_measure.cpp)
target_link_libraries(dp_synth_measure PRIVATE dp_synth)

if (DP_BUILD_TESTS)
    add_executable(dp_synth_tests tests/voice_bank_test.cpp tests/wav_test.cpp tests/sound_board_test.cpp tests/pad_mix_test.cpp tests/shipped_sounds_test.cpp tests/reverb_test.cpp tests/master_test.cpp tests/fm_test.cpp tests/fm_sysex_test.cpp tests/soundfont_test.cpp tests/sfz_test.cpp tests/sfz_kit_test.cpp tests/kit_recipe_test.cpp tests/patch_edit_test.cpp tests/sound_measure_test.cpp tests/sound_quality_test.cpp tests/alloc_counter.cpp)
    target_compile_definitions(dp_synth_tests PRIVATE DP_ASSETS_XML_DIR="${CMAKE_SOURCE_DIR}/../assets-xml"
        DP_SOUND_FINGERPRINTS="${CMAKE_CURRENT_SOURCE_DIR}/tests/data/sound_fingerprints.tsv")
    target_link_libraries(dp_synth_tests PRIVATE dp_synth Catch2::Catch2WithMain)
    catch_discover_tests(dp_synth_tests PROPERTIES LABELS core)
endif()
