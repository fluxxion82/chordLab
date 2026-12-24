import SwiftUI

/// A block's voicing controls (P2-D5), opened from the block's "v" badge or its context menu: an
/// inversion stepper (0…n−1 for an n-note chord), an octave stepper (−1/0/+1), the notes that sound, one row each with
/// buttons that move the note an octave (move a note design M10, M11; `VoicingRows`), and "Auto", which drops the
/// chord's manual voicing (`resetVoicing`) so that Smooth or Contrary can choose again after the first chord. Every
/// control is a command through `VoicingActions`; the values shown are the snapshot's, looked up by id so the popover
/// follows the snapshot the plug-in answers with. The sequence bar dismisses it when the chord is gone or the host
/// loads another document.
///
/// The first chord, manual chords and all chords under Off show their stored inversion and octave with the
/// sounding bass. When Smooth or Contrary chooses the voicing, the popover says "Automatic voicing", lists
/// the notes and labels the steppers as the *manual* settings they would become.
struct VoicingPopoverView: View {
  @EnvironmentObject var state: ChordLabState
  let eventId: Int
  /// The document lineage the popover was opened on (`VoicingActions`' `drawn`), so its controls stay those of that
  /// document while it closes over another.
  let openedOn: String

  /// A note row's fonts and spacing: between its parts, and the least gap between the name (and arrow) and the buttons.
  static let noteFont = Font.body.monospacedDigit()
  static let noteArrowFont = Font.caption2
  static let noteSpacing: CGFloat = 6
  static let noteMinGap: CGFloat = 12

  private var event: EventJSON? { state.snapshot?.events.first { $0.id == eventId } }

  private var inversion: Binding<Int> {
    Binding(get: { event?.inversion ?? 0 },
            set: { VoicingActions.setInversion($0, eventId: eventId, drawn: openedOn, state: state) })
  }

  private var octave: Binding<Int> {
    Binding(get: { event?.octave ?? 0 },
            set: { VoicingActions.setOctave($0, eventId: eventId, drawn: openedOn, state: state) })
  }

  var body: some View {
    VStack(alignment: .leading, spacing: 10) {
      if let event = event {
        let manual = event.manualVoicing ?? false
        let isFirst = state.snapshot?.events.first?.id == event.id
        let voiceLeading = VoiceLeadingOptions.current(in: state.snapshot)
        let storedSounds = HarmonyText.storedVoicingSounds(manual: manual, isFirst: isFirst, voiceLeading: voiceLeading)
        let status = HarmonyText.voicingStatus(manual: manual, isFirst: isFirst, voiceLeading: voiceLeading)
        HStack(alignment: .firstTextBaseline, spacing: 10) {
          Text(ChordSymbol.glyphs(event.symbol)).font(.title3.weight(.semibold))
          Text(status)
            .font(.callout).foregroundStyle(.secondary)
            .probeFrame("voicing.status.\(status)")
        }
        let rows = VoicingRows.rows(of: event)
        if rows.isEmpty {   // an older plug-in build: the notes in one line, nothing to move
          Text(HarmonyText.voicingText(event.voicing, names: event.voicingNames)).font(.body.monospacedDigit())
        } else {
          VStack(alignment: .leading, spacing: 2) {
            ForEach(rows) { noteRow($0) }
          }
        }
        if !storedSounds {
          let explanation = "Voice leading chose these notes; moving one or changing a setting below makes the chord manual."
          Text(explanation)
            .font(.caption).foregroundStyle(.secondary)
            .fixedSize(horizontal: false, vertical: true)
            .probeFrame("voicing.explanation.\(explanation)")
        }
        let maxInversion = max(0, event.voicing.count - 1)
        let inversionLabel = storedSounds ? HarmonyText.inversionLabel(event.inversion ?? 0, bass: event.voicing.first,
                                                                        bassName: event.voicingNames?.first)
                                          : "Manual inversion \(event.inversion ?? 0)"
        Stepper(value: inversion, in: 0...maxInversion) {
          Text(inversionLabel)
            .font(.body.monospacedDigit())
            .probeFrame("voicing.inversion.\(inversionLabel)")
        }
        .accessibilityLabel(storedSounds ? "Inversion" : "Manual inversion")
        let octaveLabel = (storedSounds ? "" : "Manual ") + HarmonyText.octaveLabel(event.octave ?? 0)
        Stepper(value: octave, in: -1...1) {
          Text(octaveLabel)
            .font(.body.monospacedDigit())
            .probeFrame("voicing.octave.\(octaveLabel)")
        }
        .accessibilityLabel(storedSounds ? "Octave" : "Manual octave")
        Button("Auto") { VoicingActions.auto(eventId: eventId, drawn: openedOn, state: state) }
          .disabled(!VoicingReset.isAvailable(manual: manual, inversion: event.inversion, octave: event.octave))
          .help("Reset the inversion and octave, put moved notes back and clear the manual voicing")
          .accessibilityLabel("Reset to automatic voicing")
      } else {
        // At most one frame: the sequence bar clears `voicingPopover` when the chord leaves the snapshot.
        Text("Chord removed").foregroundStyle(.secondary)
      }
    }
    .frame(minWidth: 220, maxWidth: 280, alignment: .leading)
  }

  /// One note (M10, M11): its name, a small arrow when it is moved, and the two buttons, down then up, each disabled
  /// at its limit.
  private func noteRow(_ row: VoicingRow) -> some View {
    HStack(spacing: Self.noteSpacing) {
      Text(row.name).font(Self.noteFont)
      if row.move != 0 {
        Image(systemName: row.move > 0 ? "arrow.up" : "arrow.down")
          .font(Self.noteArrowFont).foregroundStyle(.secondary)
          .accessibilityHidden(true)   // the buttons' value says it
      }
      Spacer(minLength: Self.noteMinGap)
      moveButton(row, up: false)
      moveButton(row, up: true)
    }
    .probeFrame("voicing.note.\(row.tone)", text: row.name + (row.move > 0 ? " up" : row.move < 0 ? " down" : ""))
  }

  private func moveButton(_ row: VoicingRow, up: Bool) -> some View {
    let enabled = up ? row.canMoveUp : row.canMoveDown
    let label = up ? row.upLabel : row.downLabel
    let tip = up ? row.upTip : row.downTip
    return Button { VoicingActions.move(row, up: up, eventId: eventId, drawn: openedOn, state: state) } label: {
      Image(systemName: up ? "arrow.up" : "arrow.down")
        .frame(minWidth: 22, minHeight: 18)
        .contentShape(Rectangle())
    }
    .buttonStyle(.borderless)
    .disabled(!enabled)
    .help(tip)
    .accessibilityLabel(label)
    .accessibilityValue(row.value ?? "")
    .probeFrame("voicing.note.\(row.tone).\(up ? "up" : "down")", text: enabled ? "on" : "off")
  }

  /// Menu wording of an inversion: "Root position", "1st inversion", "2nd inversion", "3rd inversion".
  static func inversionName(_ inversion: Int) -> String {
    switch inversion {
    case 0: return "Root position"
    case 1: return "1st inversion"
    case 2: return "2nd inversion"
    case 3: return "3rd inversion"
    default: return "\(inversion)th inversion"
    }
  }
}
