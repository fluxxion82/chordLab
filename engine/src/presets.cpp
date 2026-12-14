#include "chordlab/presets.h"

#include "chordlab/document.h"
#include "chordlab/scale.h"
#include "chordlab/symbol.h"

#include <algorithm>
#include <array>
#include <cassert>
#include <cstddef>

namespace chordlab {

namespace {

/// Wire names in enum order.
constexpr std::array<const char*, 3> kTonalityNames{{"Major", "Minor", "Any"}};

constexpr double kBar = 4.0;   // the default step length (P8)
constexpr double kHalf = 2.0;  // the records marked "2-beat"

/// Separator of `presetNumerals`: an en dash between spaces.
constexpr const char* kNumeralSeparator = " \xE2\x80\x93 ";

}  // namespace

const char* tonalityName(Tonality tonality) {
    const auto i = static_cast<std::size_t>(tonality);
    assert(i < kTonalityNames.size() && "Tonality outside the enum");
    return i < kTonalityNames.size() ? kTonalityNames[i] : "";
}

const std::vector<Preset>& allPresets() {
    // Function-local static: initialised once, lives for the program, so pointers into it are stable.
    // Each step is {degree 1..7, alter, type id, beats} against the parallel major (P1); the minor
    // presets' VI, III and VII are therefore bVI, bIII and bVII.
    static const std::vector<Preset> kPresets{
        // House
        {"deep-house", "Deep house", "House", Tonality::Minor,
         {{1, 0, "m9", kBar}, {4, 0, "m9", kBar}}},
        {"deep-elevens", "Deep elevenths", "House", Tonality::Minor,
         {{1, 0, "m11", kBar}, {6, -1, "maj9", kBar}, {4, 0, "m9", kBar}, {7, -1, "13", kBar}}},
        {"dorian-house", "Dorian house", "House", Tonality::Minor,
         {{1, 0, "m7", kBar}, {4, 0, "9", kBar}}},
        {"parallel-ninths", "Parallel ninths", "House", Tonality::Minor,
         {{1, 0, "m9", kBar}, {3, -1, "m9", kBar}, {4, 0, "m9", kBar}, {3, -1, "m9", kBar}}},
        {"sus-stabs", "Sus stabs", "House", Tonality::Minor,
         {{1, 0, "11", kBar}, {3, -1, "11", kBar}, {7, -1, "11", kBar}, {4, 0, "11", kBar}}},
        {"chicago-house", "Chicago house", "House", Tonality::Minor,
         {{1, 0, "m7", kBar}, {4, 0, "m7", kBar}, {5, 0, "m7", kBar}, {4, 0, "m7", kBar}}},
        {"late-night", "Late night", "House", Tonality::Minor,
         {{1, 0, "m9", kBar}, {4, 0, "m9", kBar}, {2, 0, "m7b5", kBar}, {5, 0, "7#5#9", kBar}}},
        {"sunset-house", "Sunset house", "House", Tonality::Minor,
         {{6, -1, "maj9", kBar}, {7, -1, "69", kBar}, {1, 0, "m11", kBar}, {5, 0, "m7", kBar}}},
        {"organ-house", "Organ house", "House", Tonality::Minor,
         {{1, 0, "m9", kBar}, {7, -1, "9", kBar}, {6, -1, "maj7", kBar}, {5, 0, "7#9", kBar}}},
        {"piano-house", "Piano house", "House", Tonality::Major,
         {{6, 0, "m7", kBar}, {4, 0, "maj9", kBar}, {1, 0, "add9", kBar}, {5, 0, "7sus4", kBar}}},
        {"filter-house", "Filter house", "House", Tonality::Major,
         {{4, 0, "maj7", kBar}, {3, 0, "m7", kBar}, {6, 0, "m7", kBar}, {1, 0, "maj7", kBar}}},
        {"soulful-house", "Soulful house", "House", Tonality::Major,
         {{4, 0, "maj9", kBar}, {3, 0, "m7", kBar}, {6, 0, "m9", kBar}, {5, 0, "11", kBar}}},
        {"gospel-house", "Gospel house", "House", Tonality::Major,
         {{1, 0, "69", kBar}, {7, -1, "9", kBar}, {4, 0, "maj9", kBar}, {4, 0, "m6", kBar}}},
        {"garage-lift", "Garage lift", "House", Tonality::Major,
         {{2, 0, "m9", kBar}, {5, 0, "13", kBar}, {1, 0, "maj9", kBar}, {6, 0, "m7", kBar}}},
        {"jazz-house", "Jazz house", "House", Tonality::Major,
         {{2, 0, "m11", kBar}, {5, 0, "7b9", kBar}, {1, 0, "maj13", kBar}, {6, 0, "7b13", kBar}}},
        // Techno
        {"phrygian-techno", "Phrygian techno", "Techno", Tonality::Minor,
         {{1, 0, "min", kBar}, {2, -1, "maj", kBar}}},
        {"semitone-minor", "Semitone minor", "Techno", Tonality::Minor,
         {{1, 0, "min", kBar}, {2, -1, "min", kBar}}},
        {"tritone-pull", "Tritone pull", "Techno", Tonality::Minor,
         {{1, 0, "min", kBar}, {5, -1, "min", kBar}}},
        {"dark-mediants", "Dark mediants", "Techno", Tonality::Minor,
         {{1, 0, "min", kBar}, {3, -1, "min", kBar}, {1, 0, "min", kBar}, {6, -1, "min", kBar}}},
        {"warehouse", "Warehouse", "Techno", Tonality::Minor,
         {{1, 0, "5", kBar}, {2, -1, "5", kBar}, {1, 0, "5", kBar}, {7, -1, "5", kBar}}},
        {"dub-techno", "Dub techno", "Techno", Tonality::Minor,
         {{1, 0, "m9", kBar}, {1, 0, "m11", kBar}}},
        {"dub-shift", "Dub shift", "Techno", Tonality::Minor,
         {{1, 0, "m11", kBar}, {2, -1, "maj7#11", kBar}}},
        {"detroit-stabs", "Detroit stabs", "Techno", Tonality::Minor,
         {{1, 0, "m7", kBar}, {7, -1, "m7", kBar}, {6, -1, "m7", kBar}, {7, -1, "m7", kBar}}},
        {"detroit-strings", "Detroit strings", "Techno", Tonality::Minor,
         {{1, 0, "m9", kBar}, {6, -1, "maj9", kBar}, {7, -1, "69", kBar}, {5, 0, "m7", kBar}}},
        {"hypnotic-line", "Hypnotic line", "Techno", Tonality::Minor,
         {{1, 0, "min", kBar}, {1, 0, "madd9", kBar}, {1, 0, "m6", kBar}, {1, 0, "madd9", kBar}}},
        {"diminished-tension", "Diminished tension", "Techno", Tonality::Minor,
         {{1, 0, "min", kBar}, {1, 0, "min", kBar}, {7, 0, "dim7", kBar}, {7, 0, "dim7", kBar}}},
        {"whole-tone-haze", "Whole-tone haze", "Techno", Tonality::Minor,
         {{1, 0, "aug", kBar}, {7, -1, "aug", kBar}}},
        {"rave-stabs", "Rave stabs", "Techno", Tonality::Minor,
         {{1, 0, "min", kBar}, {6, -1, "min", kBar}, {4, 0, "min", kBar}, {7, -1, "min", kBar}}},
        {"peak-time", "Peak time", "Techno", Tonality::Minor,
         {{1, 0, "min", kBar}, {6, -1, "maj", kBar}, {4, 0, "min", kBar}, {5, 0, "7b9", kBar}}},
        {"melodic-techno", "Melodic techno", "Techno", Tonality::Minor,
         {{1, 0, "madd9", kBar}, {6, -1, "maj7", kBar}, {3, -1, "add9", kBar}, {7, -1, "sus4", kBar}}},
        {"acid-sharp-nine", "Acid sharp nine", "Techno", Tonality::Minor,
         {{1, 0, "7#9", kBar}, {1, 0, "7#9", kBar}, {3, -1, "7#9", kBar}, {2, -1, "7#9", kBar}}},
        // EDM / Dance
        {"edm-minor", "Dance minor", "EDM / Dance", Tonality::Minor,
         {{1, 0, "min", kBar}, {6, -1, "maj", kBar}, {3, -1, "maj", kBar}, {7, -1, "maj", kBar}}},
        {"edm-major", "Dance major", "EDM / Dance", Tonality::Major,
         {{6, 0, "min", kHalf}, {4, 0, "maj", kHalf}, {1, 0, "maj", kHalf}, {5, 0, "maj", kHalf}}},
        {"edm-minor-2", "Dance minor II", "EDM / Dance", Tonality::Minor,
         {{1, 0, "min", kBar}, {7, -1, "maj", kBar}, {6, -1, "maj", kBar}, {7, -1, "maj", kBar}}},
        {"trance", "Trance lift", "EDM / Dance", Tonality::Minor,
         {{6, -1, "maj", kBar}, {7, -1, "maj", kBar}, {1, 0, "min", kBar}, {1, 0, "min", kBar}}},
        {"future-bass", "Future bass", "EDM / Dance", Tonality::Major,
         {{4, 0, "maj9", kBar}, {5, 0, "7sus4", kBar}, {6, 0, "m9", kBar}, {3, 0, "m7", kBar}}},
        {"drum-and-bass", "Liquid drum and bass", "EDM / Dance", Tonality::Minor,
         {{1, 0, "m9", kBar}, {3, -1, "maj9", kBar}, {7, -1, "13sus4", kBar}, {4, 0, "m11", kBar}}},
        // Ambient
        {"ambient-sus", "Suspended drift", "Ambient", Tonality::Major,
         {{1, 0, "sus2", kBar}, {4, 0, "add9", kBar}, {6, 0, "m7", kBar}, {5, 0, "sus4", kBar}}},
        {"ambient-thirteenths", "Wide thirteenths", "Ambient", Tonality::Major,
         {{1, 0, "maj9", kBar}, {4, 0, "maj13", kBar}}},
        {"ambient-sixths", "Six nine haze", "Ambient", Tonality::Major,
         {{1, 0, "69", kBar}, {4, 0, "69", kBar}, {6, 0, "m11", kBar}, {4, 0, "maj7#11", kBar}}},
        {"ambient-minor", "Slow minor", "Ambient", Tonality::Minor,
         {{1, 0, "m11", kBar}, {6, -1, "maj13", kBar}}},
        // Pop
        {"axis", "Axis", "Pop", Tonality::Major,
         {{1, 0, "maj", kBar}, {5, 0, "maj", kBar}, {6, 0, "min", kBar}, {4, 0, "maj", kBar}}},
        {"sensitive", "Sensitive", "Pop", Tonality::Major,
         {{6, 0, "min", kBar}, {4, 0, "maj", kBar}, {1, 0, "maj", kBar}, {5, 0, "maj", kBar}}},
        {"doo-wop", "Doo-wop", "Pop", Tonality::Major,
         {{1, 0, "maj", kBar}, {6, 0, "min", kBar}, {4, 0, "maj", kBar}, {5, 0, "maj", kBar}}},
        {"three-chord", "Three-chord", "Pop", Tonality::Major,
         {{1, 0, "maj", kBar}, {4, 0, "maj", kBar}, {5, 0, "maj", kBar}, {4, 0, "maj", kBar}}},
        {"pachelbel", "Pachelbel", "Pop", Tonality::Major,
         {{1, 0, "maj", kBar}, {5, 0, "maj", kBar}, {6, 0, "min", kBar}, {3, 0, "min", kBar},
          {4, 0, "maj", kBar}, {1, 0, "maj", kBar}, {4, 0, "maj", kBar}, {5, 0, "maj", kBar}}},
        {"royal-road", "Royal road", "Pop", Tonality::Major,
         {{4, 0, "maj7", kBar}, {5, 0, "7", kBar}, {3, 0, "m7", kBar}, {6, 0, "m7", kBar}}},
        {"major-third-lift", "Major III to minor iv", "Pop", Tonality::Major,
         {{1, 0, "maj", kBar}, {3, 0, "maj", kBar}, {4, 0, "maj", kBar}, {4, 0, "min", kBar}}},
        {"minor-plagal", "Minor plagal", "Pop", Tonality::Major,
         {{1, 0, "maj", kBar}, {1, 0, "maj7", kBar}, {4, 0, "maj", kBar}, {4, 0, "m6", kBar}}},
        {"open-add9", "Open add9", "Pop", Tonality::Major,
         {{1, 0, "add9", kBar}, {5, 0, "sus4", kBar}, {6, 0, "m7", kBar}, {4, 0, "add9", kBar}}},
        // Rock
        {"mixolydian-rock", "Mixolydian rock", "Rock", Tonality::Major,
         {{1, 0, "maj", kBar}, {7, -1, "maj", kBar}, {4, 0, "maj", kBar}, {4, 0, "maj", kBar}}},
        {"classic-rock", "Classic rock", "Rock", Tonality::Major,
         {{1, 0, "maj", kBar}, {4, 0, "maj", kBar}, {7, -1, "maj", kBar}, {4, 0, "maj", kBar}}},
        {"power-ballad", "Power ballad", "Rock", Tonality::Major,
         {{1, 0, "maj", kBar}, {5, 0, "maj", kBar}, {2, 0, "min", kBar}, {4, 0, "maj", kBar}}},
        {"grunge", "Grunge", "Rock", Tonality::Minor,
         {{1, 0, "5", kBar}, {4, 0, "5", kBar}, {3, -1, "5", kBar}, {6, -1, "5", kBar}}},
        {"sharp-nine-rock", "Sharp nine", "Rock", Tonality::Any,
         {{1, 0, "7#9", kBar}, {1, 0, "7#9", kBar}, {3, -1, "maj", kBar}, {4, 0, "maj", kBar}}},
        // Blues
        {"blues-12", "12-bar blues", "Blues", Tonality::Any,
         {{1, 0, "7", kBar}, {1, 0, "7", kBar}, {1, 0, "7", kBar}, {1, 0, "7", kBar},
          {4, 0, "7", kBar}, {4, 0, "7", kBar}, {1, 0, "7", kBar}, {1, 0, "7", kBar},
          {5, 0, "7", kBar}, {4, 0, "7", kBar}, {1, 0, "7", kBar}, {5, 0, "7", kBar}}},
        {"blues-quick", "Quick-change blues", "Blues", Tonality::Any,
         {{1, 0, "7", kBar}, {4, 0, "7", kBar}, {1, 0, "7", kBar}, {1, 0, "7", kBar},
          {4, 0, "7", kBar}, {4, 0, "7", kBar}, {1, 0, "7", kBar}, {1, 0, "7", kBar},
          {5, 0, "7", kBar}, {4, 0, "7", kBar}, {1, 0, "7", kBar}, {5, 0, "7", kBar}}},
        {"minor-blues", "Minor blues", "Blues", Tonality::Minor,
         {{1, 0, "m7", kBar}, {1, 0, "m7", kBar}, {1, 0, "m7", kBar}, {1, 0, "m7", kBar}, {4, 0, "m7", kBar},
          {4, 0, "m7", kBar}, {1, 0, "m7", kBar}, {1, 0, "m7", kBar}, {6, -1, "7", kBar}, {5, 0, "7#9", kBar},
          {1, 0, "m7", kBar}, {5, 0, "7#9", kBar}}},
        {"jazz-blues", "Jazz blues", "Blues", Tonality::Any,
         {{1, 0, "7", kBar}, {4, 0, "7", kBar}, {1, 0, "7", kBar}, {1, 0, "7", kBar}, {4, 0, "7", kBar},
          {4, 1, "dim7", kBar}, {1, 0, "7", kBar}, {6, 0, "7b9", kBar}, {2, 0, "m7", kBar}, {5, 0, "13", kBar},
          {1, 0, "7", kBar}, {5, 0, "7#5", kBar}}},
        // Jazz
        {"ii-v-i", "ii\xE2\x80\x93V\xE2\x80\x93I", "Jazz", Tonality::Major,
         {{2, 0, "m7", kBar}, {5, 0, "7", kBar}, {1, 0, "maj7", kBar}, {1, 0, "maj7", kBar}}},
        {"i-vi-ii-v", "I\xE2\x80\x93vi\xE2\x80\x93ii\xE2\x80\x93V turnaround", "Jazz", Tonality::Major,
         {{1, 0, "maj7", kHalf}, {6, 0, "m7", kHalf}, {2, 0, "m7", kHalf}, {5, 0, "7", kHalf}}},
        {"iii-vi-ii-v", "iii\xE2\x80\x93vi\xE2\x80\x93ii\xE2\x80\x93V turnaround", "Jazz", Tonality::Major,
         {{3, 0, "m7", kHalf}, {6, 0, "m7", kHalf}, {2, 0, "m7", kHalf}, {5, 0, "7", kHalf}}},
        {"minor-ii-v-i", "Minor ii\xE2\x80\x93V\xE2\x80\x93i", "Jazz", Tonality::Minor,
         {{2, 0, "m7b5", kBar}, {5, 0, "7", kBar}, {1, 0, "m7", kBar}, {1, 0, "m7", kBar}}},
        {"tritone-sub", "Tritone substitution", "Jazz", Tonality::Major,
         {{2, 0, "m9", kBar}, {2, -1, "7#11", kBar}, {1, 0, "maj9", kBar}, {1, 0, "maj9", kBar}}},
        {"backdoor", "Backdoor", "Jazz", Tonality::Major,
         {{2, 0, "m7", kBar}, {4, 0, "m7", kBar}, {7, -1, "7", kBar}, {1, 0, "maj7", kBar}}},
        {"thirteenth-ii-v-i", "ii\xE2\x80\x93" "V\xE2\x80\x93" "I with 13ths", "Jazz", Tonality::Major,
         {{2, 0, "m11", kBar}, {5, 0, "13", kBar}, {1, 0, "maj13", kBar}, {1, 0, "maj13", kBar}}},
        {"altered-ii-v-i", "Altered ii\xE2\x80\x93" "V\xE2\x80\x93" "I", "Jazz", Tonality::Major,
         {{2, 0, "m9", kBar}, {5, 0, "7#5#9", kBar}, {1, 0, "69", kBar}, {1, 0, "69", kBar}}},
        {"altered-minor-ii-v-i", "Altered minor ii\xE2\x80\x93" "V\xE2\x80\x93" "i", "Jazz", Tonality::Minor,
         {{2, 0, "m7b5", kBar}, {5, 0, "7b9", kBar}, {1, 0, "m6", kBar}, {1, 0, "mMaj9", kBar}}},
        {"passing-diminished", "Passing diminished", "Jazz", Tonality::Major,
         {{1, 0, "maj7", kHalf}, {1, 1, "dim7", kHalf}, {2, 0, "m7", kHalf}, {5, 0, "7b9", kHalf}}},
        {"modal-shift", "Modal shift", "Jazz", Tonality::Minor,
         {{1, 0, "m11", kBar}, {1, 0, "m11", kBar}, {2, -1, "m11", kBar}, {1, 0, "m11", kBar}}},
        {"major-thirds-cycle", "Major thirds cycle", "Jazz", Tonality::Major,
         {{1, 0, "maj7", kHalf}, {3, -1, "7", kHalf}, {6, -1, "maj7", kHalf}, {7, 0, "7", kHalf},
          {3, 0, "maj7", kHalf}, {5, 0, "7", kHalf}, {1, 0, "maj7", kHalf}, {1, 0, "maj7", kHalf}}},
        // Folk / Country
        {"folk-i-iv-i-v", "Folk", "Folk / Country", Tonality::Major,
         {{1, 0, "maj", kBar}, {4, 0, "maj", kBar}, {1, 0, "maj", kBar}, {5, 0, "maj", kBar}}},
        {"country", "Country", "Folk / Country", Tonality::Major,
         {{1, 0, "maj", kBar}, {1, 0, "maj", kBar}, {4, 0, "maj", kBar}, {5, 0, "maj", kBar}}},
        // R&B / Neo-soul
        {"neo-soul", "Neo-soul", "R&B / Neo-soul", Tonality::Major,
         {{1, 0, "maj7", kBar}, {3, 0, "m7", kBar}, {6, 0, "m7", kBar}, {4, 0, "maj7", kBar}}},
        {"rnb-ii-v", "R&B ii\xE2\x80\x93V", "R&B / Neo-soul", Tonality::Major,
         {{2, 0, "m9", kBar}, {5, 0, "7", kBar}, {1, 0, "maj9", kBar}, {6, 0, "m7", kBar}}},
        {"smooth-seven", "Smooth sevenths", "R&B / Neo-soul", Tonality::Major,
         {{4, 0, "maj7", kBar}, {3, 0, "7", kBar}, {6, 0, "m7", kBar}, {1, 0, "7", kBar}}},
        {"neo-soul-turn", "Neo-soul turn", "R&B / Neo-soul", Tonality::Major,
         {{2, 0, "m9", kBar}, {5, 0, "7#5#9", kBar}, {1, 0, "maj9", kBar}, {6, 0, "7b9", kBar}}},
        {"neo-soul-minor", "Neo-soul minor", "R&B / Neo-soul", Tonality::Minor,
         {{1, 0, "m11", kBar}, {4, 0, "m9", kBar}, {7, -1, "13", kBar}, {3, -1, "maj9", kBar}}},
        {"slow-jam", "Slow jam", "R&B / Neo-soul", Tonality::Major,
         {{1, 0, "maj9", kBar}, {6, 0, "7b13", kBar}, {2, 0, "m9", kBar}, {5, 0, "11", kBar}}},
        {"funk-vamp", "Funk vamp", "R&B / Neo-soul", Tonality::Any,
         {{1, 0, "9", kBar}, {1, 0, "13", kBar}}},
        // Film / Epic
        {"epic-minor", "Epic minor", "Film / Epic", Tonality::Minor,
         {{1, 0, "min", kBar}, {6, -1, "maj", kBar}, {4, 0, "min", kBar}, {5, 0, "maj", kBar}}},
        {"andalusian", "Andalusian", "Film / Epic", Tonality::Minor,
         {{1, 0, "min", kBar}, {7, -1, "maj", kBar}, {6, -1, "maj", kBar}, {5, 0, "7", kBar}}},
        {"film-minor-iv", "Minor iv", "Film / Epic", Tonality::Minor,
         {{1, 0, "min", kBar}, {4, 0, "min", kBar}, {7, -1, "maj", kBar}, {3, -1, "maj", kBar}}},
        {"heroic-lift", "Heroic lift", "Film / Epic", Tonality::Major,
         {{6, -1, "maj", kBar}, {7, -1, "maj", kBar}, {1, 0, "maj", kBar}, {1, 0, "maj", kBar}}},
        {"lydian-float", "Lydian float", "Film / Epic", Tonality::Major,
         {{1, 0, "maj", kBar}, {2, 0, "maj", kBar}}},
        {"minor-mystery", "Mystery", "Film / Epic", Tonality::Minor,
         {{1, 0, "min", kBar}, {6, -1, "min", kBar}}},
        {"space-tritone", "Deep space", "Film / Epic", Tonality::Major,
         {{1, 0, "maj", kBar}, {4, 1, "maj", kBar}}},
        // Gospel
        {"gospel-iii", "Gospel", "Gospel", Tonality::Major,
         {{1, 0, "maj", kBar}, {3, 0, "min", kBar}, {4, 0, "maj", kBar}, {5, 0, "maj", kBar}}},
        {"gospel-v7", "Gospel V7", "Gospel", Tonality::Major,
         {{1, 0, "maj", kBar}, {4, 0, "maj", kBar}, {1, 0, "maj", kBar}, {5, 0, "7", kBar}}},
        {"gospel-walk-up", "Gospel walk-up", "Gospel", Tonality::Major,
         {{4, 0, "maj", kHalf}, {4, 1, "dim7", kHalf}, {1, 0, "maj", kHalf}, {6, 0, "7b9", kHalf}}},
        // Classical
        {"cadential", "Cadential", "Classical", Tonality::Major,
         {{1, 0, "maj", kBar}, {4, 0, "maj", kBar}, {5, 0, "maj", kBar}, {1, 0, "maj", kBar}}},
        {"circle", "Circle of fifths", "Classical", Tonality::Major,
         {{1, 0, "maj", kBar}, {4, 0, "maj", kBar}, {7, 0, "dim", kBar}, {3, 0, "min", kBar},
          {6, 0, "min", kBar}, {2, 0, "min", kBar}, {5, 0, "maj", kBar}, {1, 0, "maj", kBar}}},
        {"lament", "Lament", "Classical", Tonality::Minor,
         {{1, 0, "min", kBar}, {7, -1, "maj", kBar}, {6, -1, "maj", kBar}, {5, 0, "maj", kBar}}},
    };
    return kPresets;
}

const Preset* findPreset(std::string_view id) {
    for (const Preset& p : allPresets()) {
        if (id == p.id) {
            return &p;
        }
    }
    return nullptr;
}

bool presetFits(const Preset& preset, const Key& key) {
    assert(static_cast<int>(key.mode) >= 0 && static_cast<int>(key.mode) < kNumModes);
    if (preset.tonality == Tonality::Any) {
        return true;
    }
    const bool majorKey = key.mode == Mode::Ionian || key.mode == Mode::Lydian || key.mode == Mode::Mixolydian;
    return majorKey == (preset.tonality == Tonality::Major);
}

std::vector<std::pair<Chord, double>> resolvePreset(const Preset& preset, const Key& key) {
    const PitchClass tonic = key.tonicPc();
    const std::array<int, 7>& major = modeIntervals(Mode::Ionian);
    std::vector<std::pair<Chord, double>> out;
    out.reserve(preset.steps.size());
    for (const PresetStep& s : preset.steps) {
        assert(s.degree >= 1 && s.degree <= 7);
        assert(s.alter >= -1 && s.alter <= 1);
        const PitchClass root = pitchClassOf(tonic + major[static_cast<std::size_t>(s.degree - 1)] + s.alter);
        out.emplace_back(Chord{root, &chordType(s.typeId)}, s.beats);
    }
    return out;
}

std::vector<std::pair<Chord, double>> resolvePreset(const Preset& preset, const Key& key, Meter meter) {
    assert(validMeter(meter));
    const double scale = barTicks(meter) / static_cast<double>(kFeelTicksPerBeat) / 4.0;
    std::vector<std::pair<Chord, double>> out = resolvePreset(preset, key);
    for (auto& step : out) {
        step.second = std::clamp(step.second * scale, kMinLengthBeats, kMaxLengthBeats);
    }
    return out;
}

std::string presetNumerals(const Preset& preset) {
    const Key reference = preset.tonality == Tonality::Minor ? Key{{'A', 0}, Mode::Aeolian}
                                                             : Key{{'C', 0}, Mode::Ionian};
    std::string out;
    for (const auto& [chord, beats] : resolvePreset(preset, reference)) {
        if (!out.empty()) {
            out += kNumeralSeparator;
        }
        out += romanNumeral(chord, reference);
    }
    return out;
}

}  // namespace chordlab
