import SwiftUI

/// A block's voicing controls (P2-D5), opened from the block's "v" badge or its context menu: an
/// inversion stepper (0…n−1 for an n-note chord), an octave stepper (−1/0/+1), the notes that sound
/// (`voicing`, the compiled result) and "Auto", which drops the chord's manual voicing (`resetVoicing`)
/// so that Smooth or Contrary can choose again after the first chord. Every step is a command (`setInversion`,
/// `setOctave`); the values shown are the snapshot's, looked up by id so the popover follows the
/// snapshot the plug-in answers with. The sequence bar dismisses it when the chord is gone.
///
/// The first chord, manual chords and all chords under Off show their stored inversion and octave with the
/// sounding bass. When Smooth or Contrary chooses the voicing, the popover says "Automatic voicing", lists
/// the notes and labels the steppers as the *manual* settings they would become.
struct VoicingPopoverView: View {
  @EnvironmentObject var state: ChordLabState
  let eventId: Int

  private var event: EventJSON? { state.snapshot?.events.first { $0.id == eventId } }

  private var inversion: Binding<Int> {
    Binding(get: { event?.inversion ?? 0 },
            set: { state.send(command: ["cmd": "setInversion", "id": eventId, "inversion": $0]) })
  }

  private var octave: Binding<Int> {
    Binding(get: { event?.octave ?? 0 },
            set: { state.send(command: ["cmd": "setOctave", "id": eventId, "octave": $0]) })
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
        Text(HarmonyText.voicingText(event.voicing, names: event.voicingNames)).font(.body.monospacedDigit())
        if !storedSounds {
          let explanation = "Voice leading chose these notes; changing a setting below makes the chord manual."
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
        Button("Auto") { state.send(command: ["cmd": "resetVoicing", "id": eventId]) }
          .disabled(!VoicingReset.isAvailable(manual: manual, inversion: event.inversion, octave: event.octave))
          .help("Forget the manual inversion and octave; voice leading chooses them again unless Voices is Off")
          .accessibilityLabel("Reset to automatic voicing")
      } else {
        // At most one frame: the sequence bar clears `voicingPopoverId` when the chord leaves the snapshot.
        Text("Chord removed").foregroundStyle(.secondary)
      }
    }
    .frame(minWidth: 220, maxWidth: 280, alignment: .leading)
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
