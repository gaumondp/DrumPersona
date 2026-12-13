# dp_tools -- headless developer tools (no JUCE). dp_render renders a song
# through the exact playback path and checks musical invariants; it also runs
# as a CI gate over every style x drummer.

add_executable(dp_render dp_render.cpp)
target_link_libraries(dp_render PRIVATE dp_rt dp_engine dp_compose dp_model dp_time)
target_compile_definitions(dp_render PRIVATE
    DP_ASSETS_XML_DIR="${CMAKE_SOURCE_DIR}/../assets-xml")

if (DP_BUILD_TESTS)
    # 3b: every shipped style x every shipped drummer, demo song, hard invariants.
    add_test(NAME render_invariants_all COMMAND dp_render --style all --drummer all --check)
    # Same at full power: escalation (accents, ghosts, busier lanes) and the
    # Lead hand must keep every invariant too.
    add_test(NAME render_invariants_full_power COMMAND dp_render --style all --drummer all --power 1.0 --check)
    add_test(NAME render_invariants_low_power COMMAND dp_render --style all --drummer all --power 0.15 --check)
    # Fast tempo at full power: feel jitter must never push one limb's strokes
    # closer than a hand or foot can play (invariant 10).
    add_test(NAME render_invariants_fast COMMAND dp_render --style all --drummer all --power 1.0 --bpm 180 --check)
    # Racing tempi: each limb drops to what it can sustain (16th hats become 8ths)
    # and feel never squeezes it under human speed.
    add_test(NAME render_invariants_very_fast COMMAND dp_render --style all --drummer all --power 1.0 --bpm 240 --check)
    add_test(NAME render_invariants_racing COMMAND dp_render --style all --drummer all --power 1.0 --bpm 300 --check)
    # Around 200 bpm a swung last stroke used to land too close to the next bar's downbeat.
    add_test(NAME render_invariants_swing_200 COMMAND dp_render --style all --drummer all --power 1.0 --bpm 200 --check)
    # A phrase over the bar: a 2/4 cell over a 5/4 loop, a 3/8 cell over 7/8, slow and fast.
    add_test(NAME render_invariants_phrase_5_4
             COMMAND dp_render --style all --drummer all --sig 5/4 --phrase 2/4 --check)
    add_test(NAME render_invariants_phrase_fast
             COMMAND dp_render --style all --drummer all --sig 7/8 --phrase 3/8 --power 1.0 --bpm 200 --check)
    # Every drummer in each of its song moods, quiet, loud and fast, and away from home in 7/8.
    add_test(NAME render_invariants_moods COMMAND dp_render --style all --drummer all --mood all --check)
    add_test(NAME render_invariants_moods_low_power
             COMMAND dp_render --style all --drummer all --mood all --power 0.15 --check)
    add_test(NAME render_invariants_moods_fast
             COMMAND dp_render --style all --drummer all --mood all --power 1.0 --bpm 240 --check)
    add_test(NAME render_invariants_moods_7_8
             COMMAND dp_render --style all --drummer all --mood all --sig 7/8 --check --require-groove)
    # Through each shipped kit: never a piece the kit does not play, and the
    # other invariants (one stroke per limb per tick, no silence) still hold.
    foreach (k standard basic jazz_minimal compact metal full_gm percussion)
        add_test(NAME render_kit_${k}
                 COMMAND dp_render --style all --drummer all --kit ${k} --power 1.0 --check)
        # 70%: a style's reach and the drummer's escalating doses are part-way in.
        add_test(NAME render_kit_${k}_70
                 COMMAND dp_render --style all --drummer all --kit ${k} --power 0.7 --check)
    endforeach()
    # every required meter (x/4 1..9, x/8 1..18) renders and passes.
    foreach (n RANGE 1 9)
        list(APPEND DP_METERS "${n}/4")
    endforeach()
    foreach (n RANGE 1 18)
        list(APPEND DP_METERS "${n}/8")
    endforeach()
    foreach (m ${DP_METERS})
        string(REPLACE "/" "_" mname "${m}")
        # Every style: one that supports the meter composes it, the others are
        # re-laid on it (meter_fit) -- never a bar of another meter.
        add_test(NAME render_meter_${mname}
                 COMMAND dp_render --style all --drummer marge --sig ${m} --check --require-notes)
    endforeach()
    # Any style in any meter: played in a host meter it does not declare, a
    # style keeps its fills, its snare and a kick that moves (the "9/8 math
    # rock plays one kick, one snare, no fill" bug). Every drummer, plain,
    # odd, compound, long and x/16 meters.
    foreach (m 2/4 3/4 5/4 7/4 6/8 7/8 9/8 11/8 13/8 15/16 17/16)
        string(REPLACE "/" "_" mname "${m}")
        add_test(NAME render_groove_${mname}
                 COMMAND dp_render --style all --drummer all --sig ${m} --check --require-groove)
    endforeach()
    # Every part kind in one song (a stop-time bar strikes only the voices the style plays, and
    # never for the silent drummer), in a plain and an odd meter.
    foreach (m 4/4 7/8)
        string(REPLACE "/" "_" mname "${m}")
        add_test(NAME render_part_kinds_${mname}
                 COMMAND dp_render --style all --drummer all --sig ${m} --check
                         --structure Intro:2x1,Verse:4x2,StopTime:2x1,Interlude:4x1,Transition:2x1,Chorus:4x2,Breakdown:4x1,DrumSolo:2x1,Generic:2x1,Outro:2x1)
    endforeach()
    # Every invariant of the whole library: ctest -L render (see AGENTS.md, "Before you commit").
    # No two styles play the same part for one drummer (a pair 0.98 alike or more is the same
    # groove with a few notes moved): tools/variety_report.py through dp_render.
    find_package (Python3 COMPONENTS Interpreter)
    if (Python3_Interpreter_FOUND)
        add_test(NAME render_style_variety
                 COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/../tools/variety_report.py --drummer marge
                         --check 0.98 --render $<TARGET_FILE:dp_render>)
    endif()
    get_property(dp_render_tests DIRECTORY PROPERTY TESTS)
    set_tests_properties(${dp_render_tests} PROPERTIES LABELS render)
endif()
