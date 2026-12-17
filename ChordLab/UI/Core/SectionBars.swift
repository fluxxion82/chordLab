import Foundation

/// The bars a section covers, as its menu's first line and its tooltip say them ("Chorus · bars 9–16"; section
/// playback D16). It tells where to put Live's start marker or loop brace for that section.
///
/// The rule is the phone's `SectionsMapper.bars` character for character, from the authored beats: a section runs
/// from its first chord's start to the end of its last chord (the last one to the end of the progression).
///
/// Depends on nothing but Foundation; unit-tested by the `ChordLabUICore` package
/// (Tests/ChordLabUICoreTests/SectionBarsTests.swift, whose bars table the phone's suite repeats).
enum SectionBars {
  /// A beat this close to a bar line counts as on it, so a start just before one (1.499999 in 3/8) stays in its bar.
  private static let beatTolerance = 1e-9

  /// "bars 1–4", or "bar 3" when the span lies within one bar. A non-positive `barBeats` counts as 4.
  static func bars(startBeat: Double, endBeat: Double, barBeats: Double) -> String {
    let bar = barBeats > 0 ? barBeats : 4
    let first = Int(((startBeat + beatTolerance) / bar).rounded(.down)) + 1
    let last = max(first, Int(((endBeat - beatTolerance) / bar).rounded(.up)))
    return last == first ? "bar \(first)" : "bars \(first)\u{2013}\(last)"
  }

  /// "Chorus · bars 3–4" for section `sectionId` of `snapshot` (U+00B7 between, U+2013 in the range); nil when the
  /// snapshot has no such section or the section has no chord. Sections are taken in `firstEventIndex` order and the
  /// meter's bar length is `RulerMarks.barBeats` (4/4 when the snapshot has no meter).
  static func title(sectionId: Int, in snapshot: Snapshot) -> String? {
    let sections = (snapshot.sections ?? []).sorted { $0.firstEventIndex < $1.firstEventIndex }
    guard let index = sections.firstIndex(where: { $0.id == sectionId }) else { return nil }
    let events = snapshot.events
    let first = sections[index].firstEventIndex
    let next = index + 1 < sections.count ? sections[index + 1].firstEventIndex : events.count
    guard events.indices.contains(first), next > first else { return nil }
    let last = events[min(next, events.count) - 1]
    // As the phone does (SectionsMapper.kt): the length is `end - start`, and the span then ends at `start + length`,
    // which can differ from `end` in the last bit and so decides a bar line the same way.
    let start = events[first].startBeat
    let length = (last.startBeat + last.lengthBeats) - start
    let range = bars(startBeat: start, endBeat: start + length, barBeats: RulerMarks.barBeats(snapshot.meter))
    return "\(sections[index].name) \u{B7} \(range)"
  }
}
