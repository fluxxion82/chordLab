cmake_minimum_required(VERSION 3.20)
project(chordlab_engine CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
file(GLOB ENGINE_SRC CONFIGURE_DEPENDS src/*.cpp)
add_library(chordlab_engine STATIC ${ENGINE_SRC})
target_include_directories(chordlab_engine PUBLIC include PRIVATE third_party)
target_compile_options(chordlab_engine PRIVATE -Wall -Wextra -Wpedantic)
enable_testing()
file(GLOB TEST_SRC CONFIGURE_DEPENDS tests/*.cpp)
add_executable(engine_tests ${TEST_SRC})
find_package(Threads REQUIRED)
target_link_libraries(engine_tests PRIVATE chordlab_engine Threads::Threads)  # test_triple_buffer.cpp spawns a producer
target_include_directories(engine_tests PRIVATE tests third_party)  # test_json_api.cpp parses with nlohmann
add_test(NAME engine_tests COMMAND engine_tests)
target_compile_definitions(engine_tests PRIVATE CHORDLAB_FIXTURES_DIR="${CMAKE_CURRENT_SOURCE_DIR}/fixtures"
                                                 CHORDLAB_FIXTURE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures")  # test_fixtures.cpp: golden JSON for the UI contract
# Its own process: it replaces the global operator new/delete to count allocations on the real-time surface.
add_executable(engine_rt_alloc_test tests/rt_alloc/test_rt_alloc.cpp)
target_link_libraries(engine_rt_alloc_test PRIVATE chordlab_engine)
target_include_directories(engine_rt_alloc_test PRIVATE tests)
target_compile_options(engine_rt_alloc_test PRIVATE -Wall -Wextra -Wpedantic)
add_test(NAME engine_rt_alloc_test COMMAND engine_rt_alloc_test)
# Not a test: the weight grid search behind src/suggest.cpp's constants (see tools/suggest_tune.cpp).
add_executable(suggest_tune tools/suggest_tune.cpp)
target_link_libraries(suggest_tune PRIVATE chordlab_engine)
target_compile_options(suggest_tune PRIVATE -Wall -Wextra -Wpedantic)
# Not a test: the tracks design's D6 latency gate, meant for a Release build of its own (see tools/latency_bench/).
add_executable(latency_bench tools/latency_bench/latency_bench.cpp)
target_link_libraries(latency_bench PRIVATE chordlab_engine)
target_compile_options(latency_bench PRIVATE -Wall -Wextra -Wpedantic)
target_compile_definitions(latency_bench PRIVATE CHORDLAB_HAS_VARIATIONS=1)  # this revision has section variations (D20)
target_compile_definitions(latency_bench PRIVATE CHORDLAB_HAS_PRESET_FOLLOW=1)
# Prints the shared manifest used to review the preset-follow rules.
add_executable(follow_table tools/follow_table/follow_table.cpp)
target_link_libraries(follow_table PRIVATE chordlab_engine)
target_include_directories(follow_table PRIVATE tests)
target_compile_options(follow_table PRIVATE -Wall -Wextra -Wpedantic)
# Prints the worked chord-alternatives lists and the review sweep.
add_executable(alternatives_table tools/alternatives_table/alternatives_table.cpp)
target_link_libraries(alternatives_table PRIVATE chordlab_engine)
target_include_directories(alternatives_table PRIVATE tests)
target_compile_options(alternatives_table PRIVATE -Wall -Wextra -Wpedantic)
# Prints the Keep a note preset sweep and the worked guard and ordering cases.
add_executable(keep_note_table tools/keep_note_table/keep_note_table.cpp)
target_link_libraries(keep_note_table PRIVATE chordlab_engine)
target_include_directories(keep_note_table PRIVATE tests)
target_compile_options(keep_note_table PRIVATE -Wall -Wextra -Wpedantic)
