#pragma once

// Golden files of the engine tests: committed text in tests/fixtures/ that a test compares its output with byte for
// byte. Shared by test_fixtures.cpp (the JSON of the UI contract) and test_generate.cpp (every bass take).
//
// To regenerate a golden after a deliberate change, name exactly its test case:
//     CHORDLAB_UPDATE_FIXTURES=1 build/engine_tests -tc="<the test case>"
// Update mode truncates and rewrites every golden the filter selects and skips the comparison; a second run without
// the variable proves equality.

#include "doctest.h"

#include <cstdlib>
#include <fstream>
#include <ios>
#include <iterator>
#include <string>

namespace chordlab_golden {

/// The directory of the golden files (tests/fixtures/, set by CMake).
inline const std::string kFixtureDir = CHORDLAB_FIXTURE_DIR;

/// Whether the run rewrites goldens instead of comparing them: CHORDLAB_UPDATE_FIXTURES is exactly "1".
inline bool updateMode() {
    const char* v = std::getenv("CHORDLAB_UPDATE_FIXTURES");
    return v != nullptr && std::string(v) == "1";
}

/// Reads the fixture `name` (relative to `kFixtureDir`) into `out`, bytes as they are; false when it cannot be opened.
inline bool readFile(const std::string& name, std::string& out) {
    std::ifstream in(kFixtureDir + "/" + name, std::ios::binary);
    if (!in) {
        return false;
    }
    out.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    return true;
}

/// Compares `actual` with the committed file `name` byte for byte, or rewrites the file in update mode.
inline void checkGolden(const std::string& name, const std::string& actual) {
    CAPTURE(name);
    if (updateMode()) {
        std::ofstream out(kFixtureDir + "/" + name, std::ios::binary | std::ios::trunc);
        REQUIRE_MESSAGE(out.good(), "cannot write fixture " << name);
        out.write(actual.data(), static_cast<std::streamsize>(actual.size()));
        out.close();
        REQUIRE_MESSAGE(!out.fail(), "writing fixture " << name << " failed; the file may be truncated");
        return;
    }
    std::string expected;
    REQUIRE_MESSAGE(readFile(name, expected), "fixture missing: " << kFixtureDir << "/" << name
                                                  << " (run with CHORDLAB_UPDATE_FIXTURES=1 to create it)");
    CHECK_MESSAGE(expected == actual, "fixture " << name << " differs from the engine's output; if the change is "
                                                 << "deliberate, regenerate with CHORDLAB_UPDATE_FIXTURES=1");
}

}  // namespace chordlab_golden
