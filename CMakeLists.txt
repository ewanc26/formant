cmake_minimum_required(VERSION 3.20)

project(
  formant
  VERSION 0.39.0
  DESCRIPTION "A customisable sine-wave voice synthesis engine"
  LANGUAGES CXX
)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Debug CACHE STRING "Build type" FORCE)
endif()

option(FORMANT_SANITIZE "Enable address and undefined-behaviour sanitizers" OFF)
option(FORMANT_BUILD_TESTS "Build the test suite" ON)
option(FORMANT_INSTALL "Install the library and CLI" ON)

add_library(formant_core STATIC
    src/voice.cpp
    src/voice_file.cpp
    src/villager.cpp
    src/accent.cpp
    src/hash.cpp
    src/transpose.cpp
    src/phoneme.cpp
    src/gibberish.cpp
    src/gibberish_ngram.cpp
    src/language.cpp
    src/lexicon.cpp
    src/area.cpp
    src/ipa.cpp
    src/synthesizer.cpp
    src/schedule.cpp
    src/ssml.cpp
    src/prosody_file.cpp
    src/intonation.cpp
    src/song.cpp
    src/mrt.cpp
    src/nvv.cpp
    src/breath.cpp
    src/affect.cpp
    src/frication.cpp
    src/register.cpp
    src/rhythm.cpp
    src/neural.cpp
    src/timing.cpp
    src/wav.cpp
    src/metrics.cpp
    src/sine_kernel.cpp
)
add_library(formant::formant ALIAS formant_core)
target_include_directories(formant_core PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:include>
)
target_include_directories(formant_core PRIVATE
    ${CMAKE_CURRENT_BINARY_DIR}/generated
)

if(CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU")
    target_compile_options(formant_core PUBLIC -Wall -Wextra -Wpedantic)
endif()

if(FORMANT_SANITIZE)
    target_compile_options(formant_core PUBLIC -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_link_options(formant_core PUBLIC -fsanitize=address,undefined)
endif()

configure_file(
    src/version.h.in
    ${CMAKE_CURRENT_BINARY_DIR}/generated/formant/version.h
    @ONLY
)

# #124: embed the shipped nonverbal-vocalization table so the CLI has no
# runtime data dependency; user overrides are still loaded from a data file.
file(READ data/nvv/nvvs.txt NVV_BUILTIN_DATA)
configure_file(
    src/nvv_data.h.in
    ${CMAKE_CURRENT_BINARY_DIR}/generated/formant/nvv_data.h
    @ONLY
)

# #143: the breath-group policy is also shipped as data, embedded for the same
# reason. User files are layered over this built-in table without code changes.
file(READ data/breath/breath_groups.txt BREATH_BUILTIN_DATA)
configure_file(
    src/breath_data.h.in
    ${CMAKE_CURRENT_BINARY_DIR}/generated/formant/breath_data.h
    @ONLY
)

# #125: affect styles are also shipped as inspectable data. The mapping and
# named presets are embedded; user files layer over them without code changes.
file(READ data/affect/affect_styles.txt AFFECT_BUILTIN_DATA)
configure_file(
    src/affect_data.h.in
    ${CMAKE_CURRENT_BINARY_DIR}/generated/formant/affect_data.h
    @ONLY
)

# #101: frication profiles are inspectable data too. The built-in per-place
# envelopes are embedded at configure time; user tables layer over them.
file(READ data/frication/frication_profiles.txt FRICATION_BUILTIN_DATA)
configure_file(
    src/frication_data.h.in
    ${CMAKE_CURRENT_BINARY_DIR}/generated/formant/frication_data.h
    @ONLY
)

# #140: overtone and subharmonic register presets are inspectable data too.
# The built-in table is embedded; user files layer over it at parse time.
file(READ data/registers/register_presets.txt REGISTER_BUILTIN_DATA)
configure_file(
    src/register_data.h.in
    ${CMAKE_CURRENT_BINARY_DIR}/generated/formant/register_data.h
    @ONLY
)

# #144: rhythm-class target bands are inspectable data too. The built-in table
# is embedded; user language files and rhythm files layer over it at parse time.
file(READ data/rhythm/rhythm_profiles.txt RHYTHM_BUILTIN_DATA)
configure_file(
    src/rhythm_data.h.in
    ${CMAKE_CURRENT_BINARY_DIR}/generated/formant/rhythm_data.h
    @ONLY
)

# #103: Spanish number words are data too. The cardinal, hundreds and ordinal
# spellings are embedded; the front end reads them from this table once.
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS data/language/spanish_numbers.txt)
file(READ data/language/spanish_numbers.txt SPANISH_NUMBER_BUILTIN_DATA)
configure_file(
    src/language_data.h.in
    ${CMAKE_CURRENT_BINARY_DIR}/generated/formant/language_data.h
    @ONLY
)

# Italian number words (v1 text front end) are embedded the same way.
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS data/language/italian_numbers.txt)
file(READ data/language/italian_numbers.txt ITALIAN_NUMBER_BUILTIN_DATA)
configure_file(
    src/italian_data.h.in
    ${CMAKE_CURRENT_BINARY_DIR}/generated/formant/italian_data.h
    @ONLY
)

# Welsh number words (v1 text front end) are embedded the same way.
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS data/language/welsh_numbers.txt)
file(READ data/language/welsh_numbers.txt WELSH_NUMBER_BUILTIN_DATA)
configure_file(
    src/welsh_data.h.in
    ${CMAKE_CURRENT_BINARY_DIR}/generated/formant/welsh_data.h
    @ONLY
)

# Scottish Gaelic number words (v1 text front end) are embedded the same way.
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS data/language/gaelic_numbers.txt)
file(READ data/language/gaelic_numbers.txt GAELIC_NUMBER_BUILTIN_DATA)
configure_file(
    src/gaelic_data.h.in
    ${CMAKE_CURRENT_BINARY_DIR}/generated/formant/gaelic_data.h
    @ONLY
)

# Irish number words and exceptions lexicon (text front end v1) are embedded the same way.
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS data/language/irish_numbers.txt)
file(READ data/language/irish_numbers.txt IRISH_NUMBER_BUILTIN_DATA)
configure_file(
    src/irish_data.h.in
    ${CMAKE_CURRENT_BINARY_DIR}/generated/formant/irish_data.h
    @ONLY
)

# #135: foreign-accent profiles are inspectable data too. The built-in table
# is embedded; user accent files layer individual profiles over it at parse
# time.
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS data/accent/accent_profiles.txt)
file(READ data/accent/accent_profiles.txt ACCENT_BUILTIN_DATA)
configure_file(
    src/accent_data.h.in
    ${CMAKE_CURRENT_BINARY_DIR}/generated/formant/accent_data.h
    @ONLY
)

# #123: the demo song and scale tables are inspectable data, embedded so the
# CLI keeps its no-runtime-dependency contract. User files are parsed with the
# same versioned format and checksum rules.
file(READ data/songs/twinkle.song TWINKLE_SONG_DATA)
file(READ data/scales/chromatic.scl CHROMATIC_SCALE_DATA)
file(READ data/scales/quarter.scl QUARTER_SCALE_DATA)
configure_file(
    src/song_data.h.in
    ${CMAKE_CURRENT_BINARY_DIR}/generated/formant/song_data.h
    @ONLY
)

add_executable(formant src/cli/main.cpp benchmark/benchmark.cpp)
target_link_libraries(formant PRIVATE formant_core)
target_include_directories(formant PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_CURRENT_BINARY_DIR}/generated
)

add_executable(formant_game_embedding_example
    examples/game_embedding/main.cpp)
target_link_libraries(formant_game_embedding_example PRIVATE formant_core)

if(FORMANT_BUILD_TESTS)
    include(CTest)
    if(BUILD_TESTING)
        add_executable(formant_tests tests/formant_tests.cpp)
        target_link_libraries(formant_tests PRIVATE formant_core)
        add_test(NAME formant_unit_tests COMMAND formant_tests)

        # #98: PHOIBLE conformance. Reads the committed segment table and
        # coverage summary; PHOIBLE itself is a development-time data source.
        add_executable(formant_phoible_tests tests/formant_phoible_tests.cpp)
        target_link_libraries(formant_phoible_tests PRIVATE formant_core)
        target_compile_definitions(formant_phoible_tests PRIVATE
            FORMANT_PHOIBLE_TABLE="${CMAKE_CURRENT_SOURCE_DIR}/data/phoible/segments.tsv"
            FORMANT_PHOIBLE_COVERAGE="${CMAKE_CURRENT_SOURCE_DIR}/data/phoible/coverage.txt")
        add_test(NAME formant_phoible_conformance COMMAND formant_phoible_tests)

        add_executable(formant_formant_verification
            tests/formant_verification.cpp)
        target_link_libraries(formant_formant_verification PRIVATE formant_core)
        target_compile_definitions(formant_formant_verification PRIVATE
            FORMANT_METRICS_BASELINE="${CMAKE_CURRENT_SOURCE_DIR}/tests/metrics_baseline.txt")
        add_test(NAME formant_formant_verification
            COMMAND formant_formant_verification
                --report ${CMAKE_CURRENT_BINARY_DIR}/metrics-report.txt)

        add_test(NAME formant_metrics_regression
            COMMAND formant_formant_verification --regression-check)

        add_executable(formant_sine_kernel tests/formant_sine_kernel.cpp)
        target_link_libraries(formant_sine_kernel PRIVATE formant_core)
        target_include_directories(formant_sine_kernel PRIVATE
            ${CMAKE_CURRENT_SOURCE_DIR}/src)
        add_test(NAME formant_sine_kernel COMMAND formant_sine_kernel)

        add_test(NAME formant_cli_help COMMAND formant --help)
        if(UNIX)
            add_test(NAME formant_self_update
                COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/tests/update_test.sh)
        endif()
        add_test(NAME formant_cli_voices COMMAND formant --list-voices)
        add_test(NAME formant_game_embedding_example COMMAND
            formant_game_embedding_example
                ${CMAKE_CURRENT_SOURCE_DIR}/examples/velta.lang
                "Velta shael, toran.")
        add_test(NAME formant_cli_render COMMAND
            ${CMAKE_COMMAND}
            -DFORMANT_CLI=$<TARGET_FILE:formant>
            -DFORMANT_OUTPUT=${CMAKE_CURRENT_BINARY_DIR}/smoke.wav
            -DFORMANT_EXPECTED_VERSION=${PROJECT_VERSION}
            -DFORMANT_EXAMPLES_DIR=${CMAKE_CURRENT_SOURCE_DIR}/examples
            -DFORMANT_SOURCE_DIR=${CMAKE_CURRENT_SOURCE_DIR}
            -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/cli_smoke.cmake)

        add_test(NAME formant_benchmark COMMAND
            ${CMAKE_COMMAND}
            -DFORMANT_CLI=$<TARGET_FILE:formant>
            -DFORMANT_REPORT=${CMAKE_CURRENT_BINARY_DIR}/benchmark-report.tsv
            -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/benchmark_smoke.cmake)

        add_test(NAME formant_checksum_corpus COMMAND
            ${CMAKE_COMMAND}
            -DFORMANT_CLI=$<TARGET_FILE:formant>
            -DFORMANT_SOURCE_DIR=${CMAKE_CURRENT_SOURCE_DIR}
            -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/checksum_corpus.cmake)

        add_executable(formant_property_tests tests/formant_property_tests.cpp)
        target_link_libraries(formant_property_tests PRIVATE formant_core)
        # Instrumented renders are ~25x slower, so keep the sanitizer job well
        # inside ctest's 300s per-test timeout while still exercising all five
        # properties on Linux.
        if(FORMANT_SANITIZE)
            add_test(NAME formant_property_tests COMMAND formant_property_tests
                --seeds 24)
        else()
            add_test(NAME formant_property_tests COMMAND formant_property_tests)
        endif()

        # The long campaign is built by default (nightly.yml invokes it
        # directly); a small slice also runs in the fast PR gate.
        add_executable(formant_fuzz tests/formant_fuzz.cpp)
        target_link_libraries(formant_fuzz PRIVATE formant_core)
        if(FORMANT_SANITIZE)
            add_test(NAME formant_fuzz_smoke COMMAND formant_fuzz
                --scripts 20 --seed-base 1)
        else()
            add_test(NAME formant_fuzz_smoke COMMAND formant_fuzz
                --scripts 200 --seed-base 1)
        endif()
    endif()
endif()

# Offline formant-trajectory verification (issue #104). Deliberately opt-in:
# EXCLUDE_FROM_ALL keeps the default build unchanged, there is no add_test, and
# the golden fixture is only rewritten by an explicit --write-golden run.
add_executable(formant_verify_tool EXCLUDE_FROM_ALL tests/formant_verify.cpp)
target_link_libraries(formant_verify_tool PRIVATE formant_core)
target_include_directories(formant_verify_tool PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_compile_definitions(formant_verify_tool PRIVATE
    FORMANT_TRAJECTORY_GOLDEN="${CMAKE_CURRENT_SOURCE_DIR}/tests/formant_trajectory_golden.txt")
add_custom_target(formant_verify
    COMMAND $<TARGET_FILE:formant_verify_tool>
            --report ${CMAKE_CURRENT_BINARY_DIR}/formant-verify-report.txt
    DEPENDS formant_verify_tool
    WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
    COMMENT "Offline formant-trajectory drift report")

if(FORMANT_INSTALL)
    include(GNUInstallDirs)
    install(TARGETS formant_core formant
        RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
        ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
        LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
    )
    if(UNIX)
        install(PROGRAMS scripts/formant-update.sh
            DESTINATION ${CMAKE_INSTALL_BINDIR} RENAME formant-update)
    endif()
    install(DIRECTORY include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
    install(DIRECTORY data/phoible/ DESTINATION ${CMAKE_INSTALL_DATADIR}/formant/phoible)
    install(DIRECTORY data/nvv/ DESTINATION ${CMAKE_INSTALL_DATADIR}/formant/nvv)
    install(DIRECTORY data/breath/ DESTINATION ${CMAKE_INSTALL_DATADIR}/formant/breath)
    install(DIRECTORY data/affect/ DESTINATION ${CMAKE_INSTALL_DATADIR}/formant/affect)
    install(DIRECTORY data/frication/ DESTINATION ${CMAKE_INSTALL_DATADIR}/formant/frication)
    install(DIRECTORY data/registers/ DESTINATION ${CMAKE_INSTALL_DATADIR}/formant/registers)
    install(DIRECTORY data/rhythm/ DESTINATION ${CMAKE_INSTALL_DATADIR}/formant/rhythm)
    install(DIRECTORY data/accent/ DESTINATION ${CMAKE_INSTALL_DATADIR}/formant/accent)
    install(DIRECTORY data/songs/ DESTINATION ${CMAKE_INSTALL_DATADIR}/formant/songs)
    install(DIRECTORY data/scales/ DESTINATION ${CMAKE_INSTALL_DATADIR}/formant/scales)
endif()
