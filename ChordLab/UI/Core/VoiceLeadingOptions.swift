/// The choices of the transport row's Voices menu (how the chords are voice-led), in menu order, with their engine
/// names as raw values.
enum VoiceLeadingOptions: String, CaseIterable {
  case off, smooth, contrary

  var title: String {
    switch self {
    case .off: return "Off"
    case .smooth: return "Smooth"
    case .contrary: return "Contrary"
    }
  }

  /// The one-line subtitle under each choice.
  var explanation: String {
    switch self {
    case .off: return "Each chord keeps its own inversion and octave"
    case .smooth: return "Each chord moves as little as possible from the one before"
    case .contrary: return "Chords move against the bass where they can"
    }
  }

  /// The menu's name: short, so that the longest title ("Voices: Contrary") keeps the transport row's layouts at
  /// every width (measured by the render harness's `voice-lead` mode).
  static let menuName = "Voices"
  var menuTitle: String { "\(Self.menuName): \(title)" }
  var accessibilityValue: String { title }

  static let help = "How each chord's inversion and octave follow the chord before it. "
    + "The first chord and chords you voiced yourself keep theirs."

  /// The snapshot's mode, falling back to the legacy flag for a missing or unknown name.
  static func current(in snapshot: Snapshot?) -> Self {
    snapshot?.voiceLeading.flatMap(Self.init(rawValue:)) ?? (snapshot?.autoVoiceLead == true ? .smooth : .off)
  }

  /// The command for a different mode, or nil for the checked choice.
  static func command(choosing choice: Self, current: Self) -> [String: String]? {
    guard choice != current else { return nil }
    return ["cmd": "setVoiceLeading", "mode": choice.rawValue]
  }
}
