import AppKit
import Combine
import SwiftUI

/// The editor's render harness (per-track instruments plan M3, Task 11.6). Compiles with the editor's SwiftUI views
/// and Core (build.sh; never part of the Xcode project), feeds a `ChordLabState` the engine's snapshot and link-state
/// fixtures through the same `apply…` calls the view controller makes, renders `ContentView` in an offscreen window
/// that is never ordered in, writes one PNG per mode and size, prints the frames the views report through
/// `probeFrame` (UI/FrameProbe.swift), and checks them. Exit 0 when every check passes, 1 when one fails, 2 for a usage
/// error.
///
///     viewharness [--fixtures <dir>] <png dir> [<mode>...]
///     viewharness --list
///
/// It writes nothing but `<png dir>/<mode>-<width>x<height>.png` (the directory must exist), and keeps its preferences
/// in memory (`MemoryDefaults`, also as the views' `@AppStorage`).
@main
struct ViewHarness {
  static let sizes = [CGSize(width: 700, height: 632), CGSize(width: 900, height: 800)]
  /// The window's padding around the editor's rows (`ContentView`).
  static let padding: CGFloat = 12
  /// One full palette row (`TransportBarView`'s and `KeyTransposeRow`'s promise at the 700 x 632 minimum).
  static let minPaletteViewport: CGFloat = 76

  static func main() {
    var args = Array(CommandLine.arguments.dropFirst())
    if args == ["--list"] {
      for scenario in Scenario.every { print(scenario.name) }
      exit(0)
    }
    let source = URL(fileURLWithPath: #filePath)
    let repoChordLab = source.deletingLastPathComponent().deletingLastPathComponent().deletingLastPathComponent()
    var fixtures = repoChordLab.deletingLastPathComponent().appendingPathComponent("engine/tests/fixtures")
    if let index = args.firstIndex(of: "--fixtures") {
      guard index + 1 < args.count else { usage("--fixtures needs a directory") }
      fixtures = URL(fileURLWithPath: args[index + 1])
      args.removeSubrange(index...(index + 1))
    }
    guard let outPath = args.first else { usage("no PNG directory given") }
    var isDirectory: ObjCBool = false
    guard FileManager.default.fileExists(atPath: outPath, isDirectory: &isDirectory), isDirectory.boolValue else {
      usage("the PNG directory '\(outPath)' does not exist")
    }
    let out = URL(fileURLWithPath: outPath, isDirectory: true)
    let names = Array(args.dropFirst())
    var scenarios = names.isEmpty ? Scenario.every : []
    for name in names {
      guard let scenario = Scenario.every.first(where: { $0.name == name }) else {
        usage("unknown mode '\(name)' (try --list)")
      }
      scenarios.append(scenario)
    }

    let app = NSApplication.shared
    app.setActivationPolicy(.prohibited)   // no Dock icon, no menu bar, never frontmost
    let failed = MainActor.assumeIsolated { () -> Int in
      let harness = Harness(fixtures: fixtures, out: out,
                            header: repoChordLab.appendingPathComponent("ChordLab-Shared.h"))
      harness.checkConstants()
      for scenario in scenarios {
        for size in scenario.sizes ?? sizes { harness.run(scenario, size: size) }
      }
      return harness.report()
    }
    exit(failed == 0 ? 0 : 1)
  }

  static func usage(_ problem: String) -> Never {
    FileHandle.standardError.write(Data("viewharness: \(problem)\nusage: viewharness [--fixtures <dir>] <png dir> [<mode>...] | --list\n".utf8))
    exit(2)
  }
}

// MARK: - Scenarios

/// One mode: what the state is fed, and what the frames must show.
struct Scenario {
  let name: String
  /// Feeds the state (and the shell stub) before the render.
  let setup: @MainActor (Harness, ChordLabState, ShellStub) -> Void
  /// The checks on one render.
  let checks: @MainActor (Harness, Render) -> Void
  /// The window sizes to render at; nil for `ViewHarness.sizes`.
  var sizes: [CGSize]? = nil
  /// A mode that renders and checks on its own (PluginHost.swift) instead of `setup`, one render and `checks`.
  var custom: (@MainActor (Harness, CGSize) -> Void)? = nil

  /// Every mode: the state modes below, then the plug-in-hosted ones (PluginHost.swift), then presets that follow
  /// (Suggestions.swift), then Try another chord (AlternativesScenarios.swift), then Keep a note (KeepHintScenarios.swift),
  /// then the voicing popover's note rows (VoicingScenarios.swift), then the menus while the playhead moves
  /// (PlayheadMenu.swift), then Transpose all chords (TransposeMenu.swift).
  static var every: [Scenario] {
    all + hosted + suggestions + alternatives + keepHints + voicingRows + playheadMenu + transposeMenu
  }

  /// A mode that does its own rendering and checking at each size.
  static func custom(name: String, sizes: [CGSize]? = nil, run: @escaping @MainActor (Harness, CGSize) -> Void) -> Scenario {
    Scenario(name: name, setup: { _, _, _ in }, checks: { _, _ in }, sizes: sizes, custom: run)
  }

  /// Whether `message` is a preview start (`"on": true`).
  static func isPreviewStart(_ message: ShellStub.Message) -> Bool {
    message.tag == kMsgTagPreview && message.json?["on"] as? Bool == true
  }

  /// The link state for a follower of ChordLab A's Bass (the follower fixture) with `status` and no copy to switch to.
  @MainActor static func follower(_ h: Harness, status: String, switchTo: Bool = false) -> Data {
    h.json("link-state-follower.json") { object in
      var following = object["following"] as! [String: Any]
      following["status"] = status
      if !switchTo { following["switchTo"] = NSNull() }
      object["following"] = following
    }
  }

  static let all: [Scenario] = [
    Scenario(name: "editor", setup: { h, state, _ in
      state.applySnapshot(json: h.data("snapshot-tracks.json"))
    }, checks: { h, r in
      h.checkEditor(r, banner: false, followMenu: false)
      h.checkKeyGate(r, following: false)
    }),
    Scenario(name: "banner-fresh", setup: { h, state, _ in
      // A fresh instance (no chords, no tracks) that sees ChordLab A and is no copy.
      state.applySnapshot(json: h.data("snapshot-home-empty.json"))
      state.applyLinkState(json: h.freshLink())
    }, checks: { h, r in
      h.checkEditor(r, banner: true, followMenu: true)
      h.checkBanner(r)
    }),
    Scenario(name: "banner-copy", setup: { h, state, _ in
      // A copy of ChordLab A that holds A's progression (not fresh): the copy's wording.
      state.applySnapshot(json: h.data("snapshot-home-progression.json"))
      state.applyLinkState(json: h.data("link-state-copy.json"))
    }, checks: { h, r in
      h.checkEditor(r, banner: true, followMenu: true)
      h.checkBanner(r)
    }),
    Scenario(name: "banner-compact", setup: { h, state, shell in
      // The fullest banner: five lanes of ChordLab A, More… (a second ChordLab), and the sentence a refused click
      // leaves (the stub shell answers the follow inline with the link state unchanged, as the plug-in answers a stale
      // leader lineage): in its own line in a tall window, in the sentence's place in a short one.
      state.applySnapshot(json: h.data("snapshot-home-empty.json"))
      let link = h.freshLink(extraLanes: [("uid-4", "Keys", "other"), ("uid-5", "Arp", "lead")], secondLeader: true)
      state.applyLinkState(json: link)
      h.refuseFirstBannerClick(state, shell, answer: link)
    }, checks: { h, r in
      h.checkEditor(r, banner: true, followMenu: true)
      h.checkBanner(r)
      let compact = FollowOffer.isCompact(height: r.size.height)
      h.check((r.frames["banner.notice"] != nil) == !compact,
              compact ? "the refusal sentence takes the banner's sentence's place" : "the refusal sentence shows under the banner")
      h.check(r.state.followNotice == FollowAttempt.refusalText(leaderLabel: "ChordLab A"),
              "the refusal sentence is FollowAttempt's for ChordLab A")
      h.checkFollowRequest(r)
    }),
    Scenario(name: "banner-long-names", setup: { h, state, _ in
      // Four tracks with 64-character names (the longest a name may be), no spaces.
      state.applySnapshot(json: h.data("snapshot-home-empty.json"))
      state.applyLinkState(json: h.freshLink(lanes: (1...4).map { ("long-\($0)", String(repeating: "\($0)", count: 64), "lead") }))
    }, checks: { h, r in
      h.checkEditor(r, banner: true, followMenu: true)
      h.checkBanner(r)
      h.check(r.frames["banner.more"] != nil, "the lanes that do not fit go to More…")
    }),
    Scenario(name: "banner-realistic-names", setup: { h, state, _ in
      // Five tracks with 16-character names.
      state.applySnapshot(json: h.data("snapshot-home-empty.json"))
      state.applyLinkState(json: h.freshLink(lanes: ["Warm pad strings", "Sub bass in mono", "Arpeggio lead 01",
                                                     "Counter melody 2", "Bell plucks high"].enumerated()
                                                       .map { ("r-\($0.offset)", $0.element, "other") }))
    }, checks: { h, r in
      h.checkEditor(r, banner: true, followMenu: true)
      h.checkBanner(r)
    }),
    Scenario(name: "banner-wide-names", setup: { h, state, _ in
      // A copy's sentence (the longest), five lanes with names in wide letters, and More… (a second ChordLab): the
      // banner keeps one line and leaves to More… the lanes that do not fit.
      state.applySnapshot(json: h.data("snapshot-home-progression.json"))
      let link = h.json("link-state-copy.json") { object in
        var leaders = object["leaders"] as! [[String: Any]]
        leaders[0]["lanes"] = [h.lane("chords", "Chords", ""), h.lane("w1", "WMWMWMWMWMWMWMWM", "bass"),
                               h.lane("w2", "MWMWMWMWMWMWMWMW", "lead"), h.lane("w3", "WMWMWMWMWMWMWMWM", "other"),
                               h.lane("w4", "MWMWMWMWMWMWMWMW", "lead")]
        leaders.append(["id": "id-second", "label": "ChordLab C", "lineage": "lineage-second",
                        "lanes": [h.lane("chords", "Chords", "")]])
        object["leaders"] = leaders
      }
      state.applyLinkState(json: link)
    }, checks: { h, r in
      h.checkEditor(r, banner: true, followMenu: true)
      h.checkBanner(r)
      h.check(r.state.followOffer?.buttons.count == 5, "the offer holds five lanes")
      h.check(r.frames["banner.more"] != nil, "More… shows")
    }),
    Scenario(name: "banner-narrow-tall", setup: { h, state, _ in
      // A tall window only 700 pt wide (the full sentence form) with the copy's wording, four wide-named tracks first
      // and Chords last (another ChordLab plays it): not even one button fits beside the sentence, and the second row
      // must shed buttons too, down to More… alone.
      state.applySnapshot(json: h.data("snapshot-home-progression.json"))
      state.applyLinkState(json: h.json("link-state-copy.json") { object in
        var leaders = object["leaders"] as! [[String: Any]]
        leaders[0]["lanes"] = [h.lane("chords", "Chords", "", followers: 1), h.lane("w1", "WMWMWMWMWMWMWMWM", "bass"),
                               h.lane("w2", "MWMWMWMWMWMWMWMW", "lead"), h.lane("w3", "WMWMWMWMWMWMWMWM", "other"),
                               h.lane("w4", "MWMWMWMWMWMWMWMW", "lead")]
        object["leaders"] = leaders
      })
    }, checks: { h, r in
      h.checkEditor(r, banner: true, followMenu: true)
      h.checkBanner(r)
      h.check(r.state.followOffer?.isCopy == true, "the copy's wording")
    }, sizes: [CGSize(width: 700, height: 800), CGSize(width: 700, height: 632), CGSize(width: 900, height: 800)]),
    Scenario(name: "menu", setup: { h, state, _ in
      // A leader whose chords and Lead others play (routed): no banner, the Follow menu with its warning.
      state.applySnapshot(json: h.data("snapshot-tracks.json"))
      state.applyLinkState(json: h.data("link-state-leader.json"))
    }, checks: { h, r in
      h.checkEditor(r, banner: false, followMenu: true)
      h.checkTransportLayouts(r)
      h.check(FollowOptions.menuNotes(r.state.linkState, notice: r.state.followNotice)
                == [FollowOptions.warning(r.state.linkState)!],
              "the menu's first, disabled entry is the warning")
    }),
    Scenario.custom(name: "voice-lead", sizes: Harness.voiceLeadSizes) { h, size in
      h.checkVoiceLead(size: size)
    },
    Scenario(name: "panel-playing", setup: { h, state, _ in
      state.applySnapshot(json: h.data("snapshot-tracks.json"))
      state.applyLinkState(json: follower(h, status: "playing"))
    }, checks: { h, r in
      h.checkPanel(r, rows: ["status", "actions", "controls", "notes"], absent: ["switch", "notice"])
      h.checkKeyGate(r, following: true)
    }),
    Scenario(name: "panel-muted", setup: { h, state, _ in
      state.applySnapshot(json: h.data("snapshot-home-empty.json"))
      state.applyLinkState(json: follower(h, status: "muted"))
    }, checks: { h, r in
      h.checkPanel(r, rows: ["status", "actions", "controls", "notes"], absent: ["switch", "notice"])
      h.check(r.frames["panel.note.kept"] == nil, "an instance that was empty promises nothing kept")
    }),
    Scenario(name: "panel-waiting", setup: { h, state, _ in
      state.applySnapshot(json: h.data("snapshot-home-progression.json"))
      state.applyLinkState(json: h.data("link-state-waiting.json"))
    }, checks: { h, r in
      h.checkPanel(r, rows: ["status", "actions", "controls", "notes"], absent: ["switch"])
      h.check(r.frames["panel.note.edit"] == nil, "no edit note while waiting")
    }),
    Scenario(name: "panel-lane-missing", setup: { h, state, _ in
      state.applySnapshot(json: h.data("snapshot-tracks.json"))
      state.applyLinkState(json: follower(h, status: "laneMissing"))
    }, checks: { h, r in
      h.checkPanel(r, rows: ["status", "actions", "controls", "notes"], absent: ["switch"])
    }),
    Scenario(name: "panel-project-changed", setup: { h, state, _ in
      state.applySnapshot(json: h.data("snapshot-tracks.json"))
      state.applyLinkState(json: follower(h, status: "projectChanged"))
    }, checks: { h, r in
      h.checkPanel(r, rows: ["status", "actions", "controls", "notes"], absent: ["switch"])
    }),
    Scenario(name: "panel-switch-to", setup: { h, state, _ in
      state.applySnapshot(json: h.data("snapshot-tracks.json"))
      state.applyLinkState(json: follower(h, status: "playing", switchTo: true))
    }, checks: { h, r in
      h.checkPanel(r, rows: ["status", "switch", "actions", "controls", "notes"], absent: [])
    }),
    Scenario(name: "panel-crowded", setup: { h, state, shell in
      // Everything the panel can hold at once: the switch as a menu (the copy names its lanes differently), the
      // refusal sentence of a Change… the stub shell refused, the incomplete blocks and an error line, the kept note.
      state.applySnapshot(json: h.data("snapshot-tracks.json"))
      let link = h.json("link-state-follower.json") { object in
        var leaders = object["leaders"] as! [[String: Any]]
        leaders[1]["lanes"] = [h.lane("chords", "Chords", ""), h.lane("uid-9", "Bass 2", "bass")]
        object["leaders"] = leaders
      }
      state.applyLinkState(json: link)
      shell.onLink = { _ in state.applyLinkState(json: link) }
      if let option = FollowOptions.groups(state.linkState, ownLineage: state.clipboardToken).first?.options
        .first(where: { !$0.isCurrent }) {
        state.follow(option)
      }
      shell.onLink = nil
      state.applyStatus(json: Data(#"{"schema":1,"incompleteBlocks":3}"#.utf8))
      state.applyError(json: Data(#"{"schema":1,"error":"a refused command's text, long enough to need a second line in the narrowest panel"}"#.utf8))
    }, checks: { h, r in
      h.checkPanel(r, rows: ["status", "switch", "actions", "notice", "controls", "statusLines", "notes"], absent: [])
      let offer = FollowerPanelModel(r.state.linkState, snapshot: r.state.snapshot, ownLineage: r.state.clipboardToken)?
        .switchOffer
      h.check(offer?.action == .choose(leader: "uid-6"), "the switch is a menu over the copy's lanes")
      h.check(offer?.button == "Play a track of ChordLab B instead", "a menu switch names no track the copy lacks")
    }),
    Scenario(name: "panel-long-names", setup: { h, state, _ in
      // The followed lane and its copy's have 64-character names: the headline wraps, the switch button is bounded.
      state.applySnapshot(json: h.data("snapshot-tracks.json"))
      let long = String(repeating: "Bassline", count: 8)
      state.applyLinkState(json: h.json("link-state-follower.json") { object in
        var following = object["following"] as! [String: Any]
        following["laneName"] = long
        object["following"] = following
        var leaders = object["leaders"] as! [[String: Any]]
        for i in leaders.indices {
          var lanes = leaders[i]["lanes"] as! [[String: Any]]
          lanes[1]["name"] = long
          leaders[i]["lanes"] = lanes
        }
        object["leaders"] = leaders
      })
    }, checks: { h, r in
      h.checkPanel(r, rows: ["status", "switch", "actions", "controls", "notes"], absent: [])
      if let button = r.frames["panel.switch.button"], let content = r.frames["panel.content"] {
        h.check(button.width <= content.width - 40, String(format: "the switch button (%.1f pt) stays inside the panel", button.width))
      }
    }),
    Scenario(name: "tab-mark", setup: { h, state, _ in
      // A leader whose chords and Lead (track 2) others play.
      state.applySnapshot(json: h.data("snapshot-tracks.json"))
      state.applyLinkState(json: h.data("link-state-leader.json"))
    }, checks: { h, r in
      h.checkEditor(r, banner: false, followMenu: true)
      h.checkTabMarks(r, marked: [.chords, .track(2)], unmarked: [.track(1)])
    }),

    // MARK: Rows above the palette (review item E): every reachable combination keeps one palette row at 700 x 632.

    Scenario(name: "rows-before-banner", setup: { h, state, _ in
      // What existed before the banner: the key hint and the Heard group, no link state.
      state.applySnapshot(json: h.data("snapshot-home-progression.json"))
      h.showKeyHint(state)
      state.applyHeard(json: h.heardActive)
    }, checks: { h, r in
      h.checkEditor(r, banner: false, followMenu: false)
      h.check(r.state.keyRow != nil, "the key hint shows")
    }),
    Scenario(name: "rows-banner-heard", setup: { h, state, _ in
      state.applySnapshot(json: h.data("snapshot-home-progression.json"))
      state.applyLinkState(json: h.data("link-state-copy.json"))
      state.applyHeard(json: h.heardActive)
    }, checks: { h, r in
      h.checkEditor(r, banner: true, followMenu: true)
      h.checkBanner(r)
    }),
    Scenario(name: "rows-banner-heard-notice", setup: { h, state, shell in
      state.applySnapshot(json: h.data("snapshot-home-progression.json"))
      let link = h.data("link-state-copy.json")
      state.applyLinkState(json: link)
      state.applyHeard(json: h.heardActive)
      h.refuseFirstBannerClick(state, shell, answer: link)
    }, checks: { h, r in
      h.checkEditor(r, banner: true, followMenu: true)
      h.checkBanner(r)
    }),
    Scenario(name: "rows-banner-key-hint", setup: { h, state, _ in
      state.applySnapshot(json: h.data("snapshot-home-progression.json"))
      state.applyLinkState(json: h.data("link-state-copy.json"))
      h.showKeyHint(state)
    }, checks: { h, r in
      h.checkKeyHintRows(r)
    }),
    Scenario(name: "rows-banner-key-hint-notice", setup: { h, state, shell in
      state.applySnapshot(json: h.data("snapshot-home-progression.json"))
      let link = h.data("link-state-copy.json")
      state.applyLinkState(json: link)
      h.refuseFirstBannerClick(state, shell, answer: link)
      h.showKeyHint(state)
    }, checks: { h, r in
      h.checkKeyHintRows(r)
    }),
    Scenario(name: "rows-banner-key-hint-heard", setup: { h, state, _ in
      state.applySnapshot(json: h.data("snapshot-home-progression.json"))
      state.applyLinkState(json: h.data("link-state-copy.json"))
      h.showKeyHint(state)
      state.applyHeard(json: h.heardActive)
    }, checks: { h, r in
      h.checkKeyHintRows(r)
    }),
    Scenario(name: "rows-all", setup: { h, state, shell in
      // The banner with its refusal sentence, the key hint and the Heard group at once.
      state.applySnapshot(json: h.data("snapshot-home-progression.json"))
      let link = h.data("link-state-copy.json")
      state.applyLinkState(json: link)
      h.refuseFirstBannerClick(state, shell, answer: link)
      h.showKeyHint(state)
      state.applyHeard(json: h.heardActive)
    }, checks: { h, r in
      h.checkKeyHintRows(r)
    }),
    Scenario(name: "rows-long-names-notice-heard", setup: { h, state, shell in
      // The widest banner (long names, More…) with its refusal sentence and the Heard group.
      state.applySnapshot(json: h.data("snapshot-home-empty.json"))
      let link = h.freshLink(lanes: (1...4).map { ("long-\($0)", String(repeating: "\($0)", count: 64), "lead") })
      state.applyLinkState(json: link)
      state.applyHeard(json: h.heardActive)
      h.refuseFirstBannerClick(state, shell, answer: link)
    }, checks: { h, r in
      h.checkEditor(r, banner: true, followMenu: true)
      h.checkBanner(r)
    }),

    // MARK: The state's sequences (review items A, B, F, G, H): what the shell answers, in its order.

    Scenario(name: "follow-stale-entry", setup: { h, state, shell in
      // An entry drawn before a state load replaced this instance's document, clicked after it: it carries the old
      // lineage, and the shell answers stale (the current snapshot, then the link state), nothing applied.
      state.applySnapshot(json: h.data("snapshot-home-empty.json"))
      let link = h.freshLink()
      state.applyLinkState(json: link)
      guard let entry = state.followOffer?.buttons.first else { return }
      state.clipboardToken = "doc-2"                                  // the load: the shell renews the token first
      state.applySnapshot(json: h.data("snapshot-home-empty.json"))
      shell.onLink = { message in
        guard message.json?["lineage"] as? String != state.clipboardToken else { return }
        state.applySnapshot(json: h.data("snapshot-home-empty.json"))
        state.applyLinkState(json: link)
      }
      state.follow(entry)
      shell.onLink = nil
    }, checks: { h, r in
      let link = r.shell.sent.first { $0.tag == kMsgTagLink }?.json
      h.check(link?["lineage"] as? String == "doc-1", "the old entry was sent with the lineage it was drawn under")
      h.check(r.state.followNotice == FollowAttempt.refusalText(leaderLabel: "", ownDocumentChanged: true),
              "the answer says that this ChordLab changed")
      h.check(r.state.lastError == nil && !(r.state.linkState?.isFollowing ?? true), "no error, nothing applied")
    }),
    Scenario(name: "gate-retained-callbacks", setup: { h, state, shell in
      // Callbacks the editor left outstanding when the panel appeared: a roll menu choice, a rename commit, an append,
      // a cell press with Record on. None of them may leave, and the press may leave nothing behind for its release:
      // the instance stops following before the button comes up. The panel's Thru and Panic do leave. (No explicit
      // releaseHeld here: it would hide a press the book recorded.) Then, no longer following, the same presses start,
      // each saying its lane (M5 design D1): the key of Bass's roll and a Lead note with its one-shot their tracks, the
      // cell none.
      state.applySnapshot(json: h.data("snapshot-tracks.json"))
      state.applyLinkState(json: follower(h, status: "playing"))
      shell.clear()
      state.performRollMenu(.delete, RollContextMenu(trackId: 1, targetIds: [1], select: nil, pasteTick: nil,
                                                     notesOnPasteboard: false))
      state.renameTrack(id: 1, draft: "Renamed")
      state.send(command: ["cmd": "appendChord", "root": 0, "type": "maj"])
      state.thru.wrappedValue = false
      state.panic()                                                    // before the presses: Panic ends any hold
      _ = state.pressKey(pitch: 60, trackId: 1)                        // a keyboard-column press of Bass's roll
      state.performRollEffects([.previewStart(pitch: 40, velocity: 100), .previewOneShot(pitch: 41, velocity: 100)],
                               trackId: 1)                             // a roll note press and an inserted note's sound
      h.observed["key held while following"] = state.isKeepingPreviewAlive
      state.recording = true
      let cell = state.snapshot?.palette.cells.first
      let followingToken = cell.flatMap { state.pressCell($0) }
      h.observed["held while following"] = state.heldCellId != nil
      h.observed["kept alive while following"] = state.isKeepingPreviewAlive
      state.applyLinkState(json: h.json("link-state-follower.json") { $0["following"] = NSNull() })
      h.observed["a start left while following"] = shell.sent.contains { Self.isPreviewStart($0) }
      h.observed["a token while following"] = followingToken != nil
      if let cell { state.releaseCell(cell, PressRelease(reason: .buttonUp, heldSeconds: 0.6), token: followingToken ?? 1) }
      h.observed["held at the end"] = state.heldCellId != nil
      state.recording = false
      func starts(_ press: () -> Void) -> [[String: Any]] {
        let before = shell.sent.count
        press()
        return shell.sent.dropFirst(before).filter { Self.isPreviewStart($0) }.compactMap(\.json)
      }
      var keyId: Int?
      let key = starts { keyId = state.pressKey(pitch: 60, trackId: 1) }
      if let keyId { state.releaseKey(id: keyId) }
      let note = starts {
        state.performRollEffects([.previewStart(pitch: 40, velocity: 100), .previewStop,
                                  .previewOneShot(pitch: 41, velocity: 100)], trackId: 2)
      }
      let pressed = starts { if let cell { state.pressCell(cell) } }
      state.releaseHeld()
      h.observed["the key's start says track 1"] = key.count == 1 && key.allSatisfy { $0["track"] as? Int == 1 }
      h.observed["the roll note's and its one-shot's starts say track 2"] =
        note.count == 2 && note.allSatisfy { $0["track"] as? Int == 2 }
      h.observed["the cell's start says no track"] = pressed.count == 1 && pressed.allSatisfy { $0["track"] == nil }
    }, checks: { h, r in
      h.checkEditor(r, banner: false, followMenu: true)
      let commands = r.shell.sent.filter { $0.tag == kMsgTagCommand }.compactMap { $0.json?["cmd"] as? String }
      h.check(commands == ["setMidiThru"], "only the panel's Thru command left, no insertChords for the press (\(commands))")
      h.check(h.observed["a start left while following"] == false, "no preview start left")
      h.check(r.shell.sent.contains { $0.tag == kMsgTagPanic }, "Panic left")
      h.check(h.observed["held while following"] == false, "the retained press held no cell")
      h.check(h.observed["a token while following"] == false, "the press while following returned no token")
      h.check(h.observed["kept alive while following"] == false && h.observed["key held while following"] == false,
              "no keep-alive timer ran for a refused hold (a cell, a key, a roll note)")
      h.check(h.observed["held at the end"] == false, "nothing is held after the release")
      h.check(h.observed["the key's start says track 1"] == true, "after following, a key of Bass's roll says track 1")
      h.check(h.observed["the roll note's and its one-shot's starts say track 2"] == true,
              "after following, a Lead note's start and its one-shot's say track 2")
      h.check(h.observed["the cell's start says no track"] == true, "after following, a cell's start says no track")
    }),
    Scenario(name: "dismiss-reopen", setup: { h, state, _ in
      // Not now, then the window closed and opened again: a new state of the same instance and document.
      state.applySnapshot(json: h.data("snapshot-home-empty.json"))
      state.applyLinkState(json: h.freshLink())
      state.dismissFollowBanner()
    }, checks: { h, r in
      h.checkEditor(r, banner: false, followMenu: true)
      let reopened = ChordLabState(sendCommand: { _, _ in }, mouseButtonsDown: { false }, clipboardToken: "doc-1",
                                   defaults: MemoryDefaults(), followDismissals: r.state.followDismissals)
      reopened.applySnapshot(json: h.data("snapshot-home-empty.json"))
      reopened.applyLinkState(json: h.freshLink())
      h.check(reopened.followOffer == nil, "the reopened editor of the same document does not offer")
      let other = ChordLabState(sendCommand: { _, _ in }, mouseButtonsDown: { false }, clipboardToken: "doc-9",
                                defaults: MemoryDefaults(), followDismissals: r.state.followDismissals)
      other.applySnapshot(json: h.data("snapshot-home-empty.json"))
      other.applyLinkState(json: h.freshLink())
      h.check(other.followOffer != nil, "another document still offers")
    }),
    Scenario(name: "answer-stale", setup: { h, state, shell in
      // The own lineage was stale: the shell pushes the current token, the snapshot, then the link state.
      state.applySnapshot(json: h.data("snapshot-home-empty.json"))
      let link = h.freshLink()
      state.applyLinkState(json: link)
      shell.onLink = { _ in
        state.clipboardToken = "doc-2"
        state.applySnapshot(json: h.data("snapshot-home-empty.json"))
        state.applyLinkState(json: link)
      }
      h.clickFirstBannerButton(state)
      shell.onLink = nil
    }, checks: { h, r in
      h.check(r.state.followNotice == FollowAttempt.refusalText(leaderLabel: "", ownDocumentChanged: true),
              "the sentence says that this ChordLab changed")
      h.check(r.state.lastError == nil, "no error")
    }),
    Scenario(name: "answer-malformed-lineage", setup: { h, state, shell in
      // A malformed own lineage: an error, then the link state.
      state.applySnapshot(json: h.data("snapshot-home-empty.json"))
      let link = h.freshLink()
      state.applyLinkState(json: link)
      shell.onLink = { _ in
        state.applyError(json: Data(#"{"schema":1,"error":"the lineage is malformed"}"#.utf8))
        state.applyLinkState(json: link)
      }
      h.clickFirstBannerButton(state)
      shell.onLink = nil
    }, checks: { h, r in
      h.check(r.state.lastError == "the lineage is malformed", "the error shows")
      h.check(r.state.followNotice == nil, "no refusal sentence")
    }),
    Scenario(name: "answer-parse-error", setup: { h, state, shell in
      // A message the shell cannot parse: an error alone. A later push of the same state is not an answer.
      state.applySnapshot(json: h.data("snapshot-home-empty.json"))
      let link = h.freshLink()
      state.applyLinkState(json: link)
      shell.onLink = { _ in state.applyError(json: Data(#"{"schema":1,"error":"link message could not be parsed"}"#.utf8)) }
      h.clickFirstBannerButton(state)
      shell.onLink = nil
      state.applyLinkState(json: link)
    }, checks: { h, r in
      h.check(r.state.lastError == "link message could not be parsed", "the error shows")
      h.check(r.state.followNotice == nil, "nothing was pending: no refusal sentence")
    }),
    Scenario(name: "answer-none", setup: { h, state, shell in
      // No answer inside the send; a later push of the same state is not judged.
      state.applySnapshot(json: h.data("snapshot-home-empty.json"))
      let link = h.freshLink()
      state.applyLinkState(json: link)
      h.clickFirstBannerButton(state)
      state.applyLinkState(json: link)
    }, checks: { h, r in
      h.check(r.state.followNotice == nil && r.state.lastError == nil, "no sentence, no error")
      h.checkEditor(r, banner: true, followMenu: true)
    }),
    Scenario(name: "answer-applied-while-held", setup: { h, state, shell in
      // A palette cell is held when the follow is applied: the panel shows and the hold ends with its stop. The cell's
      // start belongs to the chords: no `track` (M5 design D1).
      state.applySnapshot(json: h.data("snapshot-home-empty.json"))
      state.applyLinkState(json: h.freshLink())
      if let cell = state.snapshot?.palette.cells.first { state.pressCell(cell) }
      let starts = shell.sent.filter { Self.isPreviewStart($0) }
      h.observed["the cell's start says no track"] = starts.count == 1 && starts[0].json?["track"] == nil
      shell.clear()
      shell.onLink = { _ in state.applyLinkState(json: h.followingChordsOfA()) }
      h.clickFirstBannerButton(state)
      shell.onLink = nil
    }, checks: { h, r in
      h.checkPanel(r, rows: ["status", "actions", "controls", "notes"], absent: ["switch", "notice"])
      h.check(r.state.heldCellId == nil, "no cell is held")
      h.check(h.observed["the cell's start says no track"] == true, "the cell's start said no track")
      let link = r.shell.sent.firstIndex { $0.tag == kMsgTagLink }
      let stop = r.shell.sent.firstIndex { $0.tag == kMsgTagPreview && $0.json?["on"] as? Bool == false }
      h.check(link != nil && stop != nil && stop! > link!, "the held preview's stop was sent when the panel appeared")
    }),
    Scenario(name: "answer-applied", setup: { h, state, shell in
      state.applySnapshot(json: h.data("snapshot-home-empty.json"))
      state.applyLinkState(json: h.freshLink())
      shell.onLink = { _ in state.applyLinkState(json: h.followingChordsOfA()) }
      h.clickFirstBannerButton(state)
      shell.onLink = nil
    }, checks: { h, r in
      h.checkPanel(r, rows: ["status", "actions", "controls", "notes"], absent: ["switch", "notice"])
      h.check(r.state.followNotice == nil && r.state.lastError == nil, "no sentence, no error")
    }),
    Scenario(name: "unfollow-applied", setup: { h, state, shell in
      // A copy that follows A's chords presses Stop following; the shell answers with the link state of a copy that no
      // longer follows. The editor comes back and offers the banner again.
      state.applySnapshot(json: h.data("snapshot-home-progression.json"))
      let copy = h.data("link-state-copy.json")
      state.applyLinkState(json: h.json("link-state-copy.json") { object in
        object["following"] = ["leader": "id-original", "leaderLabel": "ChordLab A", "lane": "chords",
                               "laneName": "Chords", "role": "", "status": "playing",
                               "switchTo": NSNull()] as [String: Any]
      })
      shell.onLink = { _ in state.applyLinkState(json: copy) }
      state.unfollow()
      shell.onLink = nil
    }, checks: { h, r in
      h.checkEditor(r, banner: true, followMenu: true)
      h.checkBanner(r)
      let offer = r.state.followOffer
      h.check(offer?.isCopy == true && offer?.text(compact: false)
                == "This ChordLab is a copy of ChordLab A. Make it play only one of its tracks:",
              "the banner shows in its copy wording")
      h.check(!(offer?.buttons.isEmpty ?? true) && r.frames.keys.contains { $0.hasPrefix("banner.button.") },
              "the banner has its buttons")
      h.check(r.state.followNotice == nil && r.state.lastError == nil, "no sentence, no error")
      r.state.dismissFollowBanner()
      h.check(r.state.followOffer == nil, "Not now hides the banner")
    }),
    Scenario(name: "unfollow-applied-fresh", setup: { h, state, shell in
      // A fresh instance that follows ChordLab A's chords presses Stop following; the shell answers with the link state
      // of a fresh instance that follows nothing. The banner comes back in the fresh wording.
      state.applySnapshot(json: h.data("snapshot-home-empty.json"))
      let fresh = h.freshLink()
      state.applyLinkState(json: h.json("link-state-follower.json") { object in
        var following = object["following"] as! [String: Any]
        following["status"] = "playing"
        following["switchTo"] = NSNull()
        object["following"] = following
      })
      shell.onLink = { _ in state.applyLinkState(json: fresh) }
      state.unfollow()
      shell.onLink = nil
    }, checks: { h, r in
      h.checkEditor(r, banner: true, followMenu: true)
      h.checkBanner(r)
      let offer = r.state.followOffer
      h.check(offer?.isCopy == false && offer?.text(compact: false) == "Make this ChordLab play one track of ChordLab A:",
              "the banner shows in its fresh wording")
      h.check(!(offer?.buttons.isEmpty ?? true) && r.frames.keys.contains { $0.hasPrefix("banner.button.") },
              "the banner has its buttons")
      h.check(r.state.followNotice == nil && r.state.lastError == nil, "no sentence, no error")
      r.state.dismissFollowBanner()
      h.check(r.state.followOffer == nil, "Not now hides the banner")
    }),
    Scenario(name: "unfollow-stale", setup: { h, state, shell in
      // Stop following with a stale own lineage: the panel stays and says that this ChordLab changed.
      state.applySnapshot(json: h.data("snapshot-tracks.json"))
      let link = follower(h, status: "playing")
      state.applyLinkState(json: link)
      shell.onLink = { _ in
        state.clipboardToken = "doc-2"
        state.applySnapshot(json: h.data("snapshot-tracks.json"))
        state.applyLinkState(json: link)
      }
      state.unfollow()
      shell.onLink = nil
    }, checks: { h, r in
      h.checkPanel(r, rows: ["status", "actions", "notice", "controls", "notes"], absent: ["switch"])
      h.check(r.state.followNotice == FollowAttempt.refusalText(leaderLabel: "", ownDocumentChanged: true),
              "the panel says that this ChordLab changed")
      h.check(r.state.lastError == nil, "no error")
    }),
    Scenario(name: "unfollow-error", setup: { h, state, shell in
      // Stop following answered with an error (a malformed lineage) and the link state: the error, no sentence.
      state.applySnapshot(json: h.data("snapshot-tracks.json"))
      let link = follower(h, status: "playing")
      state.applyLinkState(json: link)
      shell.onLink = { _ in
        state.applyError(json: Data(#"{"schema":1,"error":"the lineage is malformed"}"#.utf8))
        state.applyLinkState(json: link)
      }
      state.unfollow()
      shell.onLink = nil
    }, checks: { h, r in
      h.checkPanel(r, rows: ["status", "actions", "controls", "statusLines", "notes"], absent: ["notice"])
      h.check(r.state.followNotice == nil, "no refusal sentence")
    }),
    // The editor's fit state (fit chords plan Task 11; fit design F10, F11, F12): no render, one size.
    .custom(name: "fit-lifecycle", sizes: [ViewHarness.sizes[0]]) { h, _ in h.checkFitLifecycle() },
    // The fit popover rendered alone (fit chords plan Task 15; fit design F10): one render per list, no window size.
    .custom(name: "fit-popover", sizes: [ViewHarness.sizes[0]]) { h, _ in h.checkFitPopover() },
    // The Presets popover rendered alone (the sections by key; the list's width): C Major and a minor-key patch.
    .custom(name: "presets-popover", sizes: [ViewHarness.sizes[0]]) { h, _ in h.checkPresetsPopover() },
    // The roll toolbar with Fit at both sizes, default and widest titles, and an open list across a row switch.
    .custom(name: "roll-toolbar") { h, size in h.checkRollToolbar(size: size) },
    // The Generate menu's state (generators plan Task 10; generators design G11; generate takes plan Task 7): the
    // refused takes, Add sevenths, a click of each kind against a stub keeping each track's record and takes, the
    // submenus' marks; no render, one size.
    .custom(name: "generate-state", sizes: [ViewHarness.sizes[0]]) { h, _ in h.checkGenerateState() },
    // The editing shortcuts while text is edited (TextKeys.swift): both key routes, no render, one size.
    .custom(name: "text-keys", sizes: [ViewHarness.sizes[0]]) { h, _ in h.checkTextKeys() },
    // Swapping the selected chord for a palette, applied or Home cell's (SwapChords.swift; swap plan D3, R2–R4): the
    // ⌥-press, its release and Record, the target checks, the menu's Replace; no render, one size.
    .custom(name: "swap-chords", sizes: [ViewHarness.sizes[0]]) { h, _ in h.checkSwapChords() },
    // A real Home cell in the real editor, driven by window events through NSApp.sendEvent (the root's monitor, the
    // press logic, the cell): a plain click, an ⌥-click, Record, a focus loss mid-press, the cell's menu.
    .custom(name: "swap-hosted", sizes: [ViewHarness.sizes[0]]) { h, _ in h.checkSwapHostedCell() },
    // A section span's menu in the real editor (SectionMenu.swift; section presets D8, D9, R3, R11–R13): the three
    // preset items, the deferred open, the command, stale targets, follower transitions, a late dismissal.
    .custom(name: "section-menu-hosted", sizes: [ViewHarness.sizes[0]]) { h, _ in h.checkSectionMenuHosted() },
  ]
}

// MARK: - The stub plug-in connection

/// Stands in for the plug-in: records what the editor sends, and answers a link message inline (as the shell does,
/// inside the send) by running `onLink` with it: the scenario makes it push what the shell would, in its order (a new
/// token, a snapshot, an error, a link state).
final class ShellStub {
  struct Message {
    let tag: Int
    let json: [String: Any]?
  }

  private(set) var sent: [Message] = []
  var onLink: ((Message) -> Void)?
  /// Answers the editor's snapshot request inside the send, as the shell does (`OnMessage`, kMsgTagRequestSnapshot).
  var onRequestSnapshot: (() -> Void)?
  /// Answers an editor command inside the send, as the shell does (`OnMessage`, kMsgTagCommand: the new snapshot
  /// before the send returns); nil in the modes that need no answer (fit chords plan Task 11).
  var onCommand: ((Message) -> Void)?
  /// Answers the open Presets list's suggestion ask inside the send, as the shell does (`OnMessage`,
  /// kMsgTagSuggestPresets: kMsgTagPresetSuggestions before the send returns, or nothing); nil stays silent.
  var onSuggestPresets: ((Message) -> Void)?
  /// Answers the block's alternatives request inside the send, as the shell does (`OnMessage`,
  /// kMsgTagChordAlternatives: kMsgTagAlternatives before the send returns, or nothing); nil stays silent.
  var onChordAlternatives: ((Message) -> Void)?

  @MainActor func receive(tag: Int, data: Data?) {
    let object = data.flatMap { try? JSONSerialization.jsonObject(with: $0) as? [String: Any] }
    let message = Message(tag: tag, json: object)
    sent.append(message)
    if tag == kMsgTagLink { onLink?(message) }
    if tag == kMsgTagRequestSnapshot { onRequestSnapshot?() }
    if tag == kMsgTagCommand { onCommand?(message) }
    if tag == kMsgTagSuggestPresets { onSuggestPresets?(message) }
    if tag == kMsgTagChordAlternatives { onChordAlternatives?(message) }
  }

  func clear() { sent = [] }
}

/// Preferences in memory only: the harness never writes the user's defaults (`ChordLabState.defaults` and the views'
/// `@AppStorage`).
final class MemoryDefaults: UserDefaults {
  private var values: [String: Any] = [:]

  override func object(forKey defaultName: String) -> Any? { values[defaultName] }
  override func set(_ value: Any?, forKey defaultName: String) { values[defaultName] = value }
  override func removeObject(forKey defaultName: String) { values[defaultName] = nil }
  override func string(forKey defaultName: String) -> String? { values[defaultName] as? String }
  override func bool(forKey defaultName: String) -> Bool { values[defaultName] as? Bool ?? false }
  override func integer(forKey defaultName: String) -> Int { values[defaultName] as? Int ?? 0 }
  override func double(forKey defaultName: String) -> Double { values[defaultName] as? Double ?? 0 }
  override func dictionaryRepresentation() -> [String: Any] { values }
}

// MARK: - Rendering

/// One render: the state it drew, the frames the views reported, the window's size.
struct Render {
  let scenario: String
  let size: CGSize
  let state: ChordLabState
  let shell: ShellStub
  let frames: [String: CGRect]
  let host: NSView
  var bounds: CGRect { CGRect(origin: .zero, size: size) }
}

@MainActor final class Harness {
  let fixtures: URL
  let out: URL
  let header: URL
  private var passed = 0
  private var failures: [String] = []
  private var current = ""
  /// The mode being run (for the PNG names of the custom modes).
  private(set) var currentMode = ""
  /// What a scenario's setup saw on the way (for its checks); emptied before every run.
  var observed: [String: Bool] = [:]

  init(fixtures: URL, out: URL, header: URL) {
    self.fixtures = fixtures
    self.out = out
    self.header = header
  }

  // MARK: Fixtures

  func data(_ name: String) -> Data {
    guard let data = try? Data(contentsOf: fixtures.appendingPathComponent(name)) else {
      FileHandle.standardError.write(Data("viewharness: cannot read the fixture \(name) in \(fixtures.path)\n".utf8))
      exit(2)
    }
    return data
  }

  /// The fixture `name` as a JSON object, changed by `edit`, back as data.
  func json(_ name: String, edit: (inout [String: Any]) -> Void) -> Data {
    guard var object = try? JSONSerialization.jsonObject(with: data(name)) as? [String: Any] else {
      FileHandle.standardError.write(Data("viewharness: the fixture \(name) is not a JSON object\n".utf8))
      exit(2)
    }
    edit(&object)
    return try! JSONSerialization.data(withJSONObject: object)
  }

  /// One lane of a link state's leader, as JSON.
  func lane(_ key: String, _ name: String, _ role: String, followers: Int = 0) -> [String: Any] {
    ["audible": true, "chords": key == "chords", "followers": followers, "lane": key, "name": name, "role": role]
  }

  /// The copy fixture made a plain link state: this instance is no copy and sees ChordLab A (chords, Bass, Lead), or
  /// A with the chords lane and `lanes` instead, `extraLanes` added, and a second ChordLab (C) when `secondLeader`.
  func freshLink(lanes: [(String, String, String)]? = nil, extraLanes: [(String, String, String)] = [],
                 secondLeader: Bool = false) -> Data {
    json("link-state-copy.json") { object in
      var me = object["self"] as! [String: Any]
      me["copyOf"] = NSNull()
      object["self"] = me
      var leaders = object["leaders"] as! [[String: Any]]
      var aLanes = leaders[0]["lanes"] as! [[String: Any]]
      if let lanes { aLanes = [lane("chords", "Chords", "")] + lanes.map { lane($0.0, $0.1, $0.2) } }
      aLanes += extraLanes.map { lane($0.0, $0.1, $0.2) }
      leaders[0]["lanes"] = aLanes
      if secondLeader {
        leaders.append(["id": "id-second", "label": "ChordLab C", "lineage": "lineage-second",
                        "lanes": [lane("chords", "Chords", "")]])
      }
      object["leaders"] = leaders
    }
  }

  /// `freshLink()` as the shell answers an applied follow of ChordLab A's chords: a follower has no label of its own
  /// (registry rule 9).
  func followingChordsOfA() -> Data {
    let link = try! JSONSerialization.jsonObject(with: freshLink()) as! [String: Any]
    var object = link
    var me = object["self"] as! [String: Any]
    me["label"] = ""
    object["self"] = me
    object["following"] = ["leader": "id-original", "leaderLabel": "ChordLab A", "lane": "chords", "laneName": "Chords",
                           "role": "", "status": "playing", "switchTo": NSNull()] as [String: Any]
    return try! JSONSerialization.data(withJSONObject: object)
  }

  /// The listener active, holding C E G.
  let heardActive = Data(#"{"schema":1,"active":true,"held":[60,64,67],"heldNames":["C","E","G"],"chord":null,"chordHeld":false,"key":null,"onsets":3}"#.utf8)

  /// The key hint, as a user gets it: a tonic change with Transpose with key off over a progression, answered by a
  /// snapshot in the new key (the plug-in's answer to `setKey`, here fed by hand).
  func showKeyHint(_ state: ChordLabState) {
    guard let tonic = state.snapshot?.tonics(for: "Ionian")?[2] else { return }
    state.changeProjectKey(pc: 2, mode: "Ionian")
    state.applySnapshot(json: json("snapshot-home-progression.json") { object in
      let key: [String: Any] = ["mode": "Ionian", "tonic": ["letter": tonic.letter, "alter": tonic.alter]]
      object["projectKey"] = key
      object["browsedKey"] = key
    })
  }

  /// Clicks the banner's first lane with the stub shell answering `answer` unchanged: a refusal.
  func refuseFirstBannerClick(_ state: ChordLabState, _ shell: ShellStub, answer: Data) {
    shell.onLink = { _ in state.applyLinkState(json: answer) }
    clickFirstBannerButton(state)
    shell.onLink = nil
  }

  /// A copy's banner with the key hint: in a short window the key row wins and the banner waits; in a tall one both.
  func checkKeyHintRows(_ r: Render) {
    let compact = FollowOffer.isCompact(height: r.size.height)
    check(r.state.keyRow != nil && r.frames["keyRow"] != nil, "the key hint shows")
    check(r.state.followOffer != nil, "the banner has something to offer")
    checkEditor(r, banner: !compact, followMenu: true)
    if !compact { checkBanner(r) }
  }

  // MARK: Running

  func run(_ scenario: Scenario, size: CGSize) {
    current = "\(scenario.name) \(Int(size.width))x\(Int(size.height))"
    currentMode = scenario.name
    print("== \(current)")
    observed = [:]
    if let custom = scenario.custom {
      custom(self, size)
      return
    }
    let defaults = MemoryDefaults()
    let shell = ShellStub()
    let state = ChordLabState(sendCommand: { tag, data in shell.receive(tag: tag, data: data) },
                              mouseButtonsDown: { false }, clipboardToken: "doc-1", defaults: defaults,
                              followDismissals: FollowDismissals())
    scenario.setup(self, state, shell)
    let probe = FrameProbe()
    let root = ContentView()
      .environmentObject(state)
      .environment(\.frameProbe, probe)
      .defaultAppStorage(defaults)
      .frame(width: size.width, height: size.height)
    let (host, window) = render(root, size: size, probe: probe)
    let frames = probe.frames
    printFrames(frames)
    let file = out.appendingPathComponent("\(scenario.name)-\(Int(size.width))x\(Int(size.height)).png")
    let render = Render(scenario: scenario.name, size: size, state: state, shell: shell, frames: frames, host: host)
    writePNG(host, to: file)
    check(window.isVisible == false, "the window was never on screen")
    scenario.checks(self, render)
    window.contentView = nil
    window.close()
  }

  func printFrames(_ frames: [String: CGRect]) {
    for name in frames.keys.sorted() {
      let f = frames[name]!
      print("  frame " + name.padding(toLength: 30, withPad: " ", startingAt: 0)
            + String(format: "x %7.1f  y %7.1f  w %7.1f  h %7.1f", f.minX, f.minY, f.width, f.height))
    }
  }

  /// Hosts `root` in an offscreen window that is never ordered in, and lets layout settle until the reported frames
  /// stop changing.
  func render<V: View>(_ root: V, size: CGSize, probe: FrameProbe) -> (NSView, NSWindow) {
    let host = NSHostingView(rootView: root)
    host.frame = CGRect(origin: .zero, size: size)
    let window = NSWindow(contentRect: CGRect(x: -30000, y: -30000, width: size.width, height: size.height),
                          styleMask: [.borderless], backing: .buffered, defer: false)
    window.isReleasedWhenClosed = false
    window.isRestorable = false
    window.appearance = NSAppearance(named: .darkAqua)
    window.contentView = host
    settle(host, probe: probe)
    return (host, window)
  }

  /// Lets layout settle until the reported frames stop changing (at most 60 turns of the run loop).
  func settle(_ host: NSView, probe: FrameProbe) {
    var last: [String: CGRect] = [:]
    var stable = 0
    for _ in 0..<60 {
      host.layoutSubtreeIfNeeded()
      RunLoop.main.run(until: Date().addingTimeInterval(0.03))
      if probe.frames == last { stable += 1 } else { stable = 0 }
      last = probe.frames
      if stable >= 4 { break }
    }
  }

  /// The view's pixels as a PNG; a render with a single colour (the display asleep: run under `caffeinate -d -u`)
  /// fails.
  func writePNG(_ view: NSView, to url: URL) {
    guard let rep = view.bitmapImageRepForCachingDisplay(in: view.bounds) else {
      check(false, "the view could be drawn into a bitmap")
      return
    }
    view.cacheDisplay(in: view.bounds, to: rep)
    var colours = Set<UInt32>()
    let step = max(1, rep.pixelsWide / 64)
    for y in stride(from: 0, to: rep.pixelsHigh, by: step) {
      for x in stride(from: 0, to: rep.pixelsWide, by: step) {
        guard let c = rep.colorAt(x: x, y: y)?.usingColorSpace(.deviceRGB) else { continue }
        colours.insert(UInt32(c.redComponent * 255) << 16 | UInt32(c.greenComponent * 255) << 8
                       | UInt32(c.blueComponent * 255))
      }
    }
    check(colours.count > 8, "the render is not empty (\(colours.count) colours sampled; an empty render means the display slept: run under caffeinate -d -u)")
    guard let png = rep.representation(using: .png, properties: [:]) else {
      check(false, "the render could be encoded as PNG")
      return
    }
    do {
      try png.write(to: url)
      print("  wrote \(url.path)")
    } catch {
      check(false, "wrote \(url.path): \(error)")
    }
  }

  // MARK: Checks

  func check(_ ok: Bool, _ what: String) {
    if ok {
      passed += 1
      print("  PASS  \(what)")
    } else {
      failures.append("\(current): \(what)")
      print("  FAIL  \(what)")
    }
  }

  func report() -> Int {
    print("== summary: \(passed) passed, \(failures.count) failed")
    for failure in failures { print("  FAIL  \(failure)") }
    return failures.count
  }

  /// The stubs (Stubs.swift) carry the header's values.
  func checkConstants() {
    current = "constants"
    print("== constants")
    guard let text = try? String(contentsOf: header, encoding: .utf8) else {
      check(false, "read \(header.path)")
      return
    }
    let pattern = try! NSRegularExpression(pattern: #"static const (?:NSInteger|int) (\w+) = (-?\d+);"#)
    var declared: [String: Int] = [:]
    for match in pattern.matches(in: text, range: NSRange(text.startIndex..., in: text)) {
      declared[String(text[Range(match.range(at: 1), in: text)!])] = Int(text[Range(match.range(at: 2), in: text)!])
    }
    for (name, value) in stubbedConstants.sorted(by: { $0.key < $1.key }) {
      check(declared[name] == value, "\(name) = \(value) as in ChordLab-Shared.h")
    }
  }

  func inside(_ inner: CGRect, _ outer: CGRect, tolerance: CGFloat = 0.5) -> Bool {
    inner.minX >= outer.minX - tolerance && inner.minY >= outer.minY - tolerance
      && inner.maxX <= outer.maxX + tolerance && inner.maxY <= outer.maxY + tolerance
  }

  func overlap(_ a: CGRect, _ b: CGRect) -> Bool {
    let i = a.intersection(b)
    return !i.isNull && i.width > 0.5 && i.height > 0.5
  }

  func describe(_ r: CGRect?) -> String {
    guard let r else { return "absent" }
    return String(format: "(%.1f, %.1f, %.1f x %.1f)", r.minX, r.minY, r.width, r.height)
  }

  /// The editor (no panel): the transport bar inside the window, the banner and the Follow menu as expected, and
  /// the palette viewport printed.
  func checkEditor(_ r: Render, banner: Bool, followMenu: Bool) {
    check(r.frames["panel.content"] == nil, "the editor shows, not the panel")
    let content = r.bounds.insetBy(dx: ViewHarness.padding, dy: ViewHarness.padding)
    if let bar = r.frames["transportBar"] {
      check(inside(bar, content), "the transport bar \(describe(bar)) lies inside the window's padding")
    } else {
      check(false, "the transport bar was laid out")
    }
    for group in ["transport.playback", "transport.voicing", "transport.strip"] {
      guard let frame = r.frames[group] else { continue }
      check(frame.height <= 26, String(format: "%@ is one line (%.1f pt high)", group, frame.height))
    }
    check((r.frames["banner"] != nil) == banner, banner ? "the banner shows" : "no banner")
    check((r.frames["transport.follow"] != nil) == followMenu, followMenu ? "the Follow menu shows" : "no Follow menu")
    if let follow = r.frames["transport.follow"] {
      check(inside(follow, content), "the Follow menu \(describe(follow)) lies inside the window's padding")
      if let length = r.frames["transport.length"] {
        check(abs(follow.midY - length.midY) < 2 && follow.minX >= length.maxX,
              "the Follow menu sits after Length in the strip row")
      }
    }
    if let viewport = r.frames["palette.viewport"] {
      print(String(format: "  palette viewport height %.1f", viewport.height))
      if r.size.height < FollowOffer.compactHeight {
        check(viewport.height >= ViewHarness.minPaletteViewport,
              String(format: "the palette viewport (%.1f pt) keeps one full row (%.0f pt)", viewport.height,
                     ViewHarness.minPaletteViewport))
      }
    } else {
      check(false, "the palette viewport was laid out")
    }
  }

  /// The banner: under the key bar, above the transport bar, inside the window, one line in its compact form.
  func checkBanner(_ r: Render) {
    guard let banner = r.frames["banner"], let keyBar = r.frames["keyBar"], let bar = r.frames["transportBar"] else {
      check(false, "the banner, the key bar and the transport bar were laid out")
      return
    }
    let content = r.bounds.insetBy(dx: ViewHarness.padding, dy: ViewHarness.padding)
    check(inside(banner, content), "the banner \(describe(banner)) lies inside the window's padding")
    check(banner.minY >= keyBar.maxY + 4, String(format: "the banner keeps clear of the key bar (gap %.1f pt)",
                                                 banner.minY - keyBar.maxY))
    check(bar.minY >= banner.maxY + 4, String(format: "the transport bar keeps clear of the banner (gap %.1f pt)",
                                              bar.minY - banner.maxY))
    let parts = r.frames.filter { $0.key.hasPrefix("banner.") }
    let outside = parts.filter { !inside($0.value, banner) }.map(\.key).sorted()
    check(outside.isEmpty, "every part of the banner (\(parts.count): sentence, buttons, More…, Not now) lies inside it (outside: \(outside))")
    let compact = FollowOffer.isCompact(height: r.size.height)
    print(String(format: "  banner height %.1f (%@)", banner.height, compact ? "compact" : "full"))
    if let sentence = r.frames["banner.sentence"], let buttons = r.frames["banner.buttons"] {
      // The refusal sentence in the sentence's place (a short window) may push the buttons under it; otherwise they
      // share one line.
      // In a short window the banner is one line (the palette needs the height); in a tall one, when not even one
      // button fits beside the sentence, the buttons may go under it.
      if compact {
        check(abs(sentence.midY - buttons.midY) < 2, "the sentence and the buttons share one line")
      } else {
        check(abs(sentence.midY - buttons.midY) < 2 || buttons.minY >= sentence.maxY,
              "the buttons are beside the sentence, or under it")
      }
      check(buttons.height <= (compact ? 24 : 28), String(format: "the buttons are one line (%.1f pt)", buttons.height))
    } else {
      check(false, "the banner's sentence and buttons were laid out")
    }
  }

  /// Clicks the banner's first lane as the user would, through the state.
  func clickFirstBannerButton(_ state: ChordLabState) {
    guard let option = state.followOffer?.buttons.first else { return }
    state.follow(option)
  }

  /// The follow request the click sent: tag 18, schema 1, the option's identity and lineage, the own lineage.
  func checkFollowRequest(_ r: Render) {
    let links = r.shell.sent.filter { $0.tag == kMsgTagLink }
    check(links.count == 1, "one link message was sent (\(links.count))")
    guard let message = links.first?.json else { return }
    check(message["schema"] as? Int == 1 && message["op"] as? String == "follow",
          "it is a follow with schema 1")
    check(message["leader"] as? String == "id-original" && message["lane"] as? String == "chords"
            && message["leaderLineage"] as? String == "lineage-id-original",
          "it names ChordLab A's chords lane by id and key, with A's lineage")
    check(message["lineage"] as? String == "doc-1", "it carries this ChordLab's own lineage")
  }

  /// The transport bar's layouts at this width, the tight ones included: each one's width from the rows' measured
  /// widths, which one `ViewThatFits` chose, and that it fits. Returns the number of rows.
  @discardableResult
  func checkTransportLayouts(_ r: Render) -> Int? {
    let switchHere = r.size.width < ContentView.keyBarSwitchMinWidth
    let probe = FrameProbe()
    let alone = TransportBarView(showsTransposeSwitch: switchHere)
      .environmentObject(r.state)
      .environment(\.frameProbe, probe)
      .frame(width: 4000, height: 120, alignment: .topLeading)
    let (_, window) = render(alone, size: CGSize(width: 4000, height: 120), probe: probe)
    defer { window.close() }
    guard let playback = probe.frames["transport.playback"]?.width, let voicing = probe.frames["transport.voicing"]?.width,
          let strip = probe.frames["transport.strip"]?.width else {
      check(false, "the transport rows were measured alone")
      return nil
    }
    let spacing = TransportBarView.spacing
    let saved = spacing - TransportBarView.tightSpacing
    // The gaps inside each group: four playback controls; Voices, Transpose when it is here and + Section; Record,
    // Presets, Feel, Length and Follow when it shows.
    let tight = (playback: playback - 3 * saved, voicing: voicing - (switchHere ? 2 : 1) * saved,
                 strip: strip - (r.frames["transport.follow"] == nil ? 3 : 4) * saved)
    // Every candidate ends its rows with a zero-minimum Spacer, with one more gap before it.
    func one(_ p: CGFloat, _ v: CGFloat, _ s: CGFloat, _ gap: CGFloat) -> CGFloat { p + v + s + 3 * gap }
    func two(_ p: CGFloat, _ v: CGFloat, _ s: CGFloat, _ gap: CGFloat) -> CGFloat { max(p, v + gap + s) + gap }
    let layouts: [(rows: Int, isTight: Bool, width: CGFloat)] = [
      (1, false, one(playback, voicing, strip, spacing)),
      (1, true, one(tight.playback, tight.voicing, tight.strip, TransportBarView.tightSpacing)),
      (2, false, two(playback, voicing, strip, spacing)),
      (2, true, two(tight.playback, tight.voicing, tight.strip, TransportBarView.tightSpacing)),
      (3, false, max(playback, max(voicing, strip)) + spacing)]
    let available = r.size.width - 2 * ViewHarness.padding
    print(String(format: "  transport rows: playback %.1f, voicing %.1f, strip %.1f", playback, voicing, strip))
    for layout in layouts {
      print(String(format: "  transport layout, rows %d%@: %.1f pt wide (%.1f available)", layout.rows,
                   layout.isTight ? " tight" : "", layout.width, available))
    }
    guard let p = r.frames["transport.playback"], let v = r.frames["transport.voicing"],
          let s = r.frames["transport.strip"] else {
      check(false, "the transport rows were laid out in the window")
      return nil
    }
    let chosen = abs(v.midY - p.midY) < 1 ? 1 : (abs(s.midY - v.midY) < 1 ? 2 : 3)
    let chosenTight = p.width < playback - 1
    let name = "\(chosen)\(chosenTight ? " tight" : "")"
    print("  transport layout chosen: \(name)")
    let expected = layouts.first { $0.width <= available } ?? layouts[4]
    check(chosen == expected.rows && chosenTight == expected.isTight,
          "ViewThatFits chose rows \(name), the first that fits (\(expected.rows)\(expected.isTight ? " tight" : ""))")
    check(layouts.first { $0.rows == chosen && $0.isTight == chosenTight }.map { $0.width <= available } == true,
          "the chosen layout fits the window")
    let groups = chosenTight ? tight : (playback: playback, voicing: voicing, strip: strip)
    check(abs(p.width - groups.playback) <= 1 && abs(v.width - groups.voicing) <= 1 && abs(s.width - groups.strip) <= 1,
          "the groups have the widths of that layout's gaps")
    return chosen
  }

  /// The follower's panel: every reported part inside the window and the content, the rows apart, the content
  /// centred and capped, the buttons on one line, and the rows expected for the status present.
  func checkPanel(_ r: Render, rows: [String], absent: [String]) {
    check(r.frames["keyBar"] == nil && r.frames["transportBar"] == nil, "the panel replaces the editor")
    guard let content = r.frames["panel.content"] else {
      check(false, "the panel was laid out")
      return
    }
    check(inside(content, r.bounds.insetBy(dx: ViewHarness.padding, dy: ViewHarness.padding)),
          "the panel \(describe(content)) lies inside the window's padding")
    check(abs(content.midX - r.size.width / 2) <= 1 && abs(content.midY - r.size.height / 2) <= 1,
          String(format: "the panel is centred (centre %.1f, %.1f)", content.midX, content.midY))
    check(content.width <= FollowerPanelView.maxContentWidth + 0.5,
          String(format: "the panel is at most %.0f pt wide (%.1f)", FollowerPanelView.maxContentWidth, content.width))
    let parts = r.frames.filter { $0.key.hasPrefix("panel.") && $0.key != "panel.content" }
    let outside = parts.filter { !inside($0.value, content) }.map(\.key).sorted()
    check(outside.isEmpty, "every part lies inside the panel (outside: \(outside))")
    let rowFrames = parts.filter { $0.key.hasPrefix("panel.row.") }.sorted { $0.value.minY < $1.value.minY }
    var overlapping: [String] = []
    for i in rowFrames.indices {
      for j in rowFrames.indices where j > i && overlap(rowFrames[i].value, rowFrames[j].value) {
        overlapping.append("\(rowFrames[i].key)/\(rowFrames[j].key)")
      }
    }
    check(overlapping.isEmpty, "no two rows overlap (\(overlapping))")
    for row in rows { check(r.frames["panel.row.\(row)"] != nil, "the \(row) row shows") }
    for row in absent { check(r.frames["panel.row.\(row)"] == nil, "no \(row) row") }
    for button in ["panel.action.change", "panel.action.stop", "panel.switch.button"] {
      guard let frame = r.frames[button] else { continue }
      check(frame.height <= 30, String(format: "%@ is one line (%.1f pt high)", button, frame.height))
    }
    check(r.frames["panel.action.change"] != nil && r.frames["panel.action.stop"] != nil,
          "Change… and Stop following show")
    if let change = r.frames["panel.action.change"], let stop = r.frames["panel.action.stop"] {
      check(change.maxX <= stop.minX, "Change… comes before Stop following")
    }
  }

  /// While following, no key command reaches the hidden editor on route B (key-down and its key-up) or through
  /// `perform`; in the editor ⌘Z goes through.
  func checkKeyGate(_ r: Render, following: Bool) {
    let router = EditorKeyRouter(view: r.host, state: r.state)
    r.shell.clear()
    let down = router.handle(characters: "z", virtualKey: 0, shift: false, command: true, option: false)
    let up = router.keyUp(characters: "z", virtualKey: 0, shift: false, command: true, option: false)
    r.state.perform(.deleteSelection)
    r.state.perform(.undo)
    let commands = r.shell.sent.filter { $0.tag == kMsgTagCommand }.count
    if following {
      check(!down && !up, "route B leaves ⌘Z and its release to the host while following")
      check(commands == 0, "no command reaches the hidden document while following (\(commands) sent)")
    } else {
      check(down && up, "route B takes ⌘Z and its release in the editor")
      check(commands > 0, "⌘Z sends undo in the editor")
    }
  }

  /// The arrow after the name on the lanes others play, apart from the name and inside the tab; none elsewhere.
  func checkTabMarks(_ r: Render, marked: [Lane], unmarked: [Lane]) {
    if let row = r.frames["laneTabs"] {
      check(inside(row, r.bounds.insetBy(dx: ViewHarness.padding, dy: 0)), "the lane tab row lies inside the window")
    }
    for lane in marked {
      let name = LaneTabsView.probeName(lane)
      guard let mark = r.frames[name + ".mark"], let label = r.frames[name + ".name"], let tab = r.frames[name] else {
        check(false, "\(name) carries the mark")
        continue
      }
      check(mark.minX - label.maxX >= 2, String(format: "%@'s mark keeps %.1f pt from its name", name,
                                                 mark.minX - label.maxX))
      check(inside(mark, tab), "\(name)'s mark lies inside its tab")
    }
    for lane in unmarked {
      check(r.frames[LaneTabsView.probeName(lane) + ".mark"] == nil, "\(LaneTabsView.probeName(lane)) has no mark")
    }
  }
}

// MARK: - The editor's fit state (fit chords plan Task 11)

extension Harness {
  /// What a fit command the stub received was: "open", "step", "clear" (`setFitTarget`), "replaceChord", or nil.
  static func fitKind(_ message: ShellStub.Message) -> String? {
    guard message.tag == kMsgTagCommand, let json = message.json, let cmd = json["cmd"] as? String else { return nil }
    if cmd == "replaceChord" { return cmd }
    guard cmd == "setFitTarget" else { return nil }
    if json["trackId"] is NSNull { return "clear" }
    return json["eventId"] is Int ? "step" : "open"
  }

  /// How many fit commands of `kind` the stub received.
  func fitCount(_ shell: ShellStub, _ kind: String) -> Int {
    shell.sent.filter { Self.fitKind($0) == kind }.count
  }

  /// The fit fixture as the shell answers `setFitTarget`: with a list on target `eventId` (strip chords 1, 2 and 3
  /// all hold notes, so the list steps), or with `fit` null for nil (a clear).
  func fitAnswer(eventId: Int?) -> Data {
    json("snapshot-fit.json") { object in
      guard let eventId else {
        object["fit"] = NSNull()
        return
      }
      var fit = object["fit"] as! [String: Any]
      fit["targets"] = [1, 2, 3]
      fit["eventId"] = eventId
      object["fit"] = fit
    }
  }

  /// A state whose stub shell answers `setFitTarget` inline, inside the send, as the plug-in does: an open with the
  /// list on chord 2, a step with the list on the chord asked for, a clear with `fit` null. Its first snapshot carries
  /// a list when `firstHasFit` (a window reopened over a target the engine still holds), else none; Lead (track 1) is
  /// open, set before that snapshot (a lane change closes Fit, which would clear the list itself).
  func fitState(firstHasFit: Bool = false) -> (ChordLabState, ShellStub) {
    let shell = ShellStub()
    let state = ChordLabState(sendCommand: { tag, data in shell.receive(tag: tag, data: data) },
                              mouseButtonsDown: { false }, clipboardToken: "doc-1", defaults: MemoryDefaults(),
                              followDismissals: FollowDismissals())
    shell.onCommand = { [weak state, unowned self] message in
      guard let state else { return }
      switch Self.fitKind(message) {
      case "open": state.applySnapshot(json: fitAnswer(eventId: 2))
      case "step": state.applySnapshot(json: fitAnswer(eventId: message.json?["eventId"] as? Int))
      case "clear": state.applySnapshot(json: fitAnswer(eventId: nil))
      default: break
      }
    }
    state.openLane = .track(1)
    state.applySnapshot(json: fitAnswer(eventId: firstHasFit ? 2 : nil))
    return (state, shell)
  }

  /// A flag the drain's sentinel block sets on the main queue.
  final class Sentinel { var ran = false }

  /// Lets the main queue run what was queued on it before this call (the deferred clear of a stale list): enqueues a
  /// sentinel block behind that work and runs the main run loop until the sentinel has run. The main queue runs its
  /// blocks in order, so everything queued before the sentinel has run by then; no fixed wait is involved. A sentinel
  /// still pending after `timeout` seconds fails a check loudly, naming `what`.
  func drainMainQueue(_ what: String = "the main queue", timeout: TimeInterval = 10) {
    let sentinel = Sentinel()
    DispatchQueue.main.async { MainActor.assumeIsolated { sentinel.ran = true } }
    let deadline = Date().addingTimeInterval(timeout)
    while !sentinel.ran && Date() < deadline {
      RunLoop.main.run(mode: .default, before: Date().addingTimeInterval(0.01))
    }
    if !sentinel.ran {
      check(false, "drain (\(what)): the main-queue sentinel had not run after \(Int(timeout)) s; the queue is stuck")
    }
  }

  /// The list the snapshot carries now as a row drawn for it carries it (fit design F11): track, target, lineage.
  func renderedList(_ state: ChordLabState) -> FitRenderedList? {
    state.snapshot?.fit.map { FitRenderedList(trackId: $0.trackId, eventId: $0.eventId, lineage: state.clipboardToken) }
  }

  /// The preview starts and stops `shell` received: the ids of each.
  func previewIds(_ shell: ShellStub) -> (starts: [Int], stops: [Int]) {
    let previews = shell.sent.filter { $0.tag == kMsgTagPreview }.compactMap(\.json)
    return (previews.filter { $0["on"] as? Bool == true }.compactMap { $0["id"] as? Int },
            previews.filter { $0["on"] as? Bool == false }.compactMap { $0["id"] as? Int })
  }

  /// The `replaceChord` commands `shell` received while `body` ran.
  func replaces(_ shell: ShellStub, _ body: () -> Void) -> [[String: Any]] {
    let before = shell.sent.count
    body()
    return shell.sent.dropFirst(before).filter { Self.fitKind($0) == "replaceChord" }.compactMap(\.json)
  }

  /// The fit list's life in the editor (fit design F12 and the critique's findings 1, 7 and 8): the list is wanted
  /// before it is asked for, a list nobody asked for is cleared once on the next main-queue turn unless Fit opened
  /// in between, a follower closes it, and a row press replaces only on a click on the list it was made on.
  func checkFitLifecycle() {
    // 1. Open: the engine's answer arrives inside the send, and must not look stale.
    do {
      let (state, shell) = fitState()
      state.openFit(trackId: 1)
      check(state.fitWanted && state.snapshot?.fit != nil,
            "1: after openFit the list is wanted and the snapshot carries it (wanted \(state.fitWanted))")
      check(fitCount(shell, "open") == 1 && fitCount(shell, "clear") == 0,
            "1: openFit sent one open and no clear (\(fitCount(shell, "open")) open, \(fitCount(shell, "clear")) clear)")
      drainMainQueue()
      check(fitCount(shell, "clear") == 0 && state.fitWanted && state.snapshot?.fit != nil,
            "1: still no clear and still wanted after the main queue drained (\(fitCount(shell, "clear")) clear)")

      // 2. Close.
      state.closeFit()
      check(fitCount(shell, "clear") == 1, "2: closeFit sent exactly one clear (\(fitCount(shell, "clear")))")
      check(!state.fitWanted && state.snapshot?.fit == nil, "2: after closeFit the list is neither wanted nor carried")
      drainMainQueue()
      check(fitCount(shell, "clear") == 1, "2: no further clear after the queue drained (\(fitCount(shell, "clear")))")
    }

    // 3. A reopened window whose first snapshot carries a list it never asked for.
    do {
      let (state, shell) = fitState(firstHasFit: true)
      check(!state.fitWanted, "3: a list nobody asked for is not wanted")
      check(fitCount(shell, "clear") == 0, "3: nothing was sent from inside the snapshot handler")
      drainMainQueue()
      check(fitCount(shell, "clear") == 1, "3: exactly one clear after the queue drained (\(fitCount(shell, "clear")))")
      check(!state.fitWanted && state.snapshot?.fit == nil, "3: afterwards nothing is wanted or carried")
    }

    // 4. The same, but Fit is opened before the queued clear runs: the clear must not undo it.
    do {
      let (state, shell) = fitState(firstHasFit: true)
      state.openFit(trackId: 1)
      drainMainQueue()
      check(fitCount(shell, "clear") == 0, "4: a Fit opened before the queue drained sends no clear (\(fitCount(shell, "clear")))")
      check(state.fitWanted && state.snapshot?.fit != nil, "4: the list stays wanted and carried")
    }

    // 5. The engine drops the target (its chord removed, an undo): a snapshot without `fit`.
    do {
      let (state, shell) = fitState()
      state.openFit(trackId: 1)
      shell.clear()
      state.applySnapshot(json: fitAnswer(eventId: nil))
      check(!state.fitWanted, "5: a snapshot without fit makes the list unwanted")
      drainMainQueue()
      check(shell.sent.filter { $0.tag == kMsgTagCommand }.isEmpty,
            "5: nothing was sent (\(shell.sent.filter { $0.tag == kMsgTagCommand }.count) commands)")
    }

    // 6. The editor becomes a follower with the list open.
    do {
      let (state, shell) = fitState()
      state.openFit(trackId: 1)
      state.applyLinkState(json: Scenario.follower(self, status: "playing"))
      check(LinkKeys.isFollowing(state.linkState), "6: the link state made this editor a follower")
      check(!state.fitWanted, "6: entering follower mode makes the list unwanted")
      drainMainQueue()
      check(fitCount(shell, "clear") == 1, "6: entering follower mode sent exactly one clear (\(fitCount(shell, "clear")))")
      check(state.snapshot?.fit == nil, "6: the engine's answer carries no list")
    }

    // 7. Row presses: only a short click on a row that is not the current chord, on the list it was made on, replaces.
    do {
      let (state, shell) = fitState()
      state.openFit(trackId: 1)
      shell.clear()
      guard let fit = state.snapshot?.fit, let row = fit.rows.first(where: { !$0.now }),
            let drawn = renderedList(state) else {
        check(false, "7: the open list has a row that is not the current chord")
        return
      }
      var token: Int?
      let click = replaces(shell) {
        token = state.pressFitRow(row, rendered: drawn)
        state.releaseFitRow(PressRelease(reason: .buttonUp, heldSeconds: 0.1), token: token ?? 0)
      }
      check(click.count == 1 && click.first?["id"] as? Int == fit.eventId && click.first?["root"] as? Int == row.root
              && click.first?["type"] as? String == row.type,
            "7: a short click sends exactly one replaceChord with the target's id and the row's root and type (\(click))")
      let second = replaces(shell) {
        state.releaseFitRow(PressRelease(reason: .buttonUp, heldSeconds: 0.1), token: token ?? 0)
      }
      check(second.isEmpty, "7: a second release sends no replaceChord (\(second.count))")
      let dragged = replaces(shell) {
        let token = state.pressFitRow(row, rendered: drawn)
        state.releaseFitRow(PressRelease(reason: .dragged, heldSeconds: 0.1), token: token ?? 0)
      }
      check(dragged.isEmpty, "7: a release reported as a drag-off sends no replaceChord (\(dragged.count))")
      let long = replaces(shell) {
        let token = state.pressFitRow(row, rendered: drawn)
        state.releaseFitRow(PressRelease(reason: .buttonUp, heldSeconds: 2.0), token: token ?? 0)
      }
      check(long.isEmpty, "7: a long hold sends no replaceChord (\(long.count))")
      var stepped: Int?
      let moved = replaces(shell) {
        let token = state.pressFitRow(row, rendered: drawn)
        state.stepFit(by: 1)
        stepped = state.snapshot?.fit?.eventId
        state.releaseFitRow(PressRelease(reason: .buttonUp, heldSeconds: 0.1), token: token ?? 0)
      }
      check(stepped == 3 && moved.isEmpty,
            "7: a release after the list moved to another target (\(stepped.map(String.init) ?? "none")) sends no replaceChord (\(moved.count))")
      let previews = shell.sent.filter { $0.tag == kMsgTagPreview }.compactMap(\.json)
      let (starts, stops) = previewIds(shell)
      check(starts.count == 4 && stops.count == starts.count
              && starts.allSatisfy { id in stops.filter { $0 == id }.count == 1 },
            "7: each of the four presses started a preview that ended exactly once (starts \(starts), stops \(stops))")
      check(previews.filter { $0["on"] as? Bool == true }.allSatisfy { $0["track"] == nil },
            "7: a row's preview sounds on the chords lane (no track)")
      check(state.heldCellId == nil, "7: nothing is held at the end")
    }

    // 8. The roll follows the target sideways (fit design F10) and leaves its rows alone.
    do {
      let (state, _) = fitState()
      let viewport = CGSize(width: 300, height: 300)
      state.setRollViewport(trackId: 1, viewport)
      state.openFit(trackId: 1)
      let before = state.rollState(trackId: 1).scroll
      state.stepFit(by: 1)
      let after = state.rollState(trackId: 1).scroll
      // Chord 3 starts at beat 8: x = 8 * pxPerBeat in content coordinates.
      let x = 8 * state.rollState(trackId: 1).pxPerBeat
      check(after.x <= x && x < after.x + viewport.width && after.y == before.y,
            String(format: "8: a step scrolls sideways to chord 3's start (x %.0f in %.0f..<%.0f), rows kept (y %.0f -> %.0f)",
                   x, after.x, after.x + viewport.width, before.y, after.y))
    }

    // 9. The roll's context menu: Fit chords... is enabled on a track with notes and opens Fit as the button does.
    do {
      let (state, shell) = fitState()
      let menu = state.rollContextMenu(trackId: 1, at: CGPoint(x: 10, y: 10))   // empty space in the top row
      check(menu?.isEnabled(.fitChords) == true, "9: the menu of a track with notes enables Fit chords")
      if let menu { state.performRollMenu(.fitChords, menu) }
      check(fitCount(shell, "open") == 1 && state.fitWanted && state.snapshot?.fit != nil,
            "9: choosing Fit chords sends one open and the list is wanted and carried (\(fitCount(shell, "open")) open)")
    }

    checkFitPressTokens()
    checkFitDeferredClears()
  }

  /// Fit design F11 (the review's findings 1 and 2): a release answers only for the press whose token it carries,
  /// and a press starts only on the list its row was drawn for.
  func checkFitPressTokens() {
    // 10. Press A, its up is missed, press B; A's late short button-up then commits nothing and leaves B sounding,
    // and B's own short button-up commits B's row on the target.
    do {
      let (state, shell) = fitState()
      state.openFit(trackId: 1)
      shell.clear()
      let others = state.snapshot?.fit?.rows.filter { !$0.now } ?? []
      guard let fit = state.snapshot?.fit, others.count >= 2, let drawn = renderedList(state) else {
        check(false, "10: the open list has two rows that are not the current chord")
        return
      }
      let (rowA, rowB) = (others[0], others[1])
      let a = state.pressFitRow(rowA, rendered: drawn)
      let b = state.pressFitRow(rowB, rendered: drawn)
      check(a != nil && b != nil && a != b, "10: presses A and B each got their own token (A \(a ?? -1), B \(b ?? -1))")
      let lateA = replaces(shell) {
        state.releaseFitRow(PressRelease(reason: .buttonUp, heldSeconds: 0.1), token: a ?? 0)
      }
      let bId = FitModel.previewId(row: rowB, in: fit)
      check(lateA.isEmpty && state.heldCellId == bId && !previewIds(shell).stops.contains(b ?? 0),
            "10: A's late short button-up sends no replaceChord (\(lateA.count)) and B's preview still holds "
              + "(held \(state.heldCellId ?? "nothing"))")
      let upB = replaces(shell) {
        state.releaseFitRow(PressRelease(reason: .buttonUp, heldSeconds: 0.1), token: b ?? 0)
      }
      check(upB.count == 1 && upB.first?["id"] as? Int == fit.eventId && upB.first?["root"] as? Int == rowB.root
              && upB.first?["type"] as? String == rowB.type,
            "10: B's short button-up sends exactly one replaceChord, for B's row on the target (\(upB))")
      let (starts, stops) = previewIds(shell)
      check(starts.count == 2 && stops.count == 2 && starts.allSatisfy { id in stops.filter { $0 == id }.count == 1 },
            "10: the two presses started two previews that each ended exactly once (starts \(starts), stops \(stops))")
      check(state.heldCellId == nil, "10: nothing is held at the end")
    }

    // 11. A cancel ("disappeared") reported with A's stale token while B is held stops nothing: B another row, then
    // B the same row pressed again (a token is per press, not per row).
    for sameRow in [false, true] {
      let label = sameRow ? "11 (same row)" : "11"
      let (state, shell) = fitState()
      state.openFit(trackId: 1)
      shell.clear()
      let others = state.snapshot?.fit?.rows.filter { !$0.now } ?? []
      guard others.count >= 2, let drawn = renderedList(state) else {
        check(false, "\(label): the open list has two rows that are not the current chord")
        return
      }
      let a = state.pressFitRow(others[0], rendered: drawn)
      let b = state.pressFitRow(sameRow ? others[0] : others[1], rendered: drawn)
      let held = state.heldCellId
      state.releaseFitRow(PressRelease(reason: .disappeared), token: a ?? 0)
      check(a != nil && b != nil && a != b && held != nil && state.heldCellId == held
              && !previewIds(shell).stops.contains(b ?? 0),
            "\(label): A's stale cancel leaves B's preview held (tokens A \(a ?? -1), B \(b ?? -1); "
              + "stops \(previewIds(shell).stops))")
      state.releaseFitRow(PressRelease(reason: .disappeared), token: b ?? 0)
      let (starts, stops) = previewIds(shell)
      check(state.heldCellId == nil && starts.count == 2 && stops.count == 2
              && starts.allSatisfy { id in stops.filter { $0 == id }.count == 1 },
            "\(label): B's own cancel ends it; previews in pairs (starts \(starts), stops \(stops))")
    }

    // 12. A press drawn for the target before a step (its row view still holds the old render's callback) starts
    // nothing, though the row is in both lists; a press drawn for the new list starts.
    do {
      let (state, shell) = fitState()
      state.openFit(trackId: 1)
      let old = renderedList(state)
      state.stepFit(by: 1)
      shell.clear()
      guard let old, let row = state.snapshot?.fit?.rows.first(where: { !$0.now }), let now = renderedList(state) else {
        check(false, "12: the stepped list has a row that is not the current chord")
        return
      }
      let stale = state.pressFitRow(row, rendered: old)
      check(old.eventId != now.eventId && stale == nil && previewIds(shell).starts.isEmpty && state.heldCellId == nil,
            "12: a press drawn for target \(old.eventId) after the step to \(now.eventId) returns nil and starts no "
              + "preview (token \(stale.map(String.init) ?? "nil"), starts \(previewIds(shell).starts))")
      let fresh = state.pressFitRow(row, rendered: now)
      check(fresh != nil && previewIds(shell).starts.count == 1,
            "12: a press drawn for the new list starts one preview")
      state.releaseFitRow(PressRelease(reason: .disappeared), token: fresh ?? 0)
      check(state.heldCellId == nil && fitCount(shell, "replaceChord") == 0,
            "12: its cancel ends it, replacing nothing")
    }
  }

  /// The deferred clear (fit design F12, the review's finding 3) in the two cases checks 3 and 6 do not reach: Fit
  /// closed by the lane observer inside a snapshot that still carries a list, and a stale list reaching a follower.
  func checkFitDeferredClears() {
    // 13. The open track is gone from a snapshot that still carries a list: the editor falls back to Chords inside
    // the handler, whose observer closes Fit there; the clear goes out once, after the handler.
    do {
      let (state, shell) = fitState()
      state.openFit(trackId: 1)
      shell.clear()
      state.applySnapshot(json: json("snapshot-fit.json") { object in
        object["tracks"] = [] as [Any]
        var fit = object["fit"] as! [String: Any]
        fit["targets"] = [1, 2, 3]
        object["fit"] = fit
      })
      check(state.openLane == .chords, "13: the open track left, so the editor fell back to Chords (\(state.openLane))")
      let inside = fitCount(shell, "clear")
      check(inside == 0 && state.snapshot?.fit != nil && !state.fitWanted,
            "13: no clear inside the handler (\(inside)) though the snapshot carries a list, and it is not wanted")
      drainMainQueue("13")
      check(fitCount(shell, "clear") == 1 && !state.fitWanted,
            "13: exactly one clear after the queue drained (\(fitCount(shell, "clear"))), nothing wanted")
    }

    // 14. An editor that already follows another ChordLab receives a list: no clear inside the handler, one after
    // (the clearing form passes the follower gate), nothing wanted.
    do {
      let (state, shell) = fitState()
      state.applyLinkState(json: Scenario.follower(self, status: "playing"))
      check(LinkKeys.isFollowing(state.linkState), "14: the link state made this editor a follower")
      shell.clear()
      state.applySnapshot(json: fitAnswer(eventId: 2))
      let inside = fitCount(shell, "clear")
      check(inside == 0 && state.snapshot?.fit != nil && !state.fitWanted,
            "14: no clear inside the handler (\(inside)) for the follower's stale list, and it is not wanted")
      drainMainQueue("14")
      check(fitCount(shell, "clear") == 1 && !state.fitWanted,
            "14: exactly one clear after the queue drained (\(fitCount(shell, "clear"))), nothing wanted")
    }
  }
}

// MARK: - The fit popover and the roll toolbar (fit chords plan Task 15)

extension Harness {
  /// The fit popover's render size: wider than its 400-pt content, tall enough for ten rows.
  static let fitPopoverCanvas = CGSize(width: 460, height: 720)

  /// A row of the fit list as JSON (the fixture's shape).
  func fitRow(root: Int, type: String, symbol: String, roman: String, function: String, fit: Int, now: Bool = false,
              fromNotes: Bool = false, reasons: [String], voicing: [Int]) -> [String: Any] {
    ["root": root, "type": type, "symbol": symbol, "roman": roman, "function": function, "fit": fit, "now": now,
     "fromNotes": fromNotes, "reasonTexts": reasons, "voicing": voicing]
  }

  /// The fit fixture with its list changed by `edit`.
  func fitSnapshot(_ edit: (inout [String: Any]) -> Void) -> Data {
    json("snapshot-fit.json") { object in
      var fit = object["fit"] as! [String: Any]
      edit(&fit)
      object["fit"] = fit
    }
  }

  /// `FitPopoverView` alone (the `checkTransportLayouts` pattern): the view over a window background in a canvas
  /// larger than it, from a state fed `snapshot`, written to `<mode>-<name>-<w>x<h>.png`. `before` runs on the state
  /// before the render, `after` once it is written. Returns the frames.
  func renderFitPopover(_ name: String, snapshot: Data, before: (ChordLabState) -> Void = { _ in },
                        after: (ChordLabState) -> Void = { _ in }) -> [String: CGRect] {
    print("  -- \(name)")
    let defaults = MemoryDefaults()
    let shell = ShellStub()
    let state = ChordLabState(sendCommand: { tag, data in shell.receive(tag: tag, data: data) },
                              mouseButtonsDown: { false }, clipboardToken: "doc-1", defaults: defaults,
                              followDismissals: FollowDismissals())
    state.applySnapshot(json: snapshot)
    before(state)
    let probe = FrameProbe()
    let size = Self.fitPopoverCanvas
    let root = FitPopoverView()
      .probeFrame("fit.container")
      .environmentObject(state)
      .environment(\.frameProbe, probe)
      .defaultAppStorage(defaults)
      .frame(width: size.width, height: size.height, alignment: .topLeading)
      .background(Color(nsColor: .windowBackgroundColor))
    let (host, window) = render(root, size: size, probe: probe)
    printFrames(probe.frames)
    writePNG(host, to: out.appendingPathComponent("\(currentMode)-\(name)-\(Int(size.width))x\(Int(size.height)).png"))
    check(window.isVisible == false, "\(name): the window was never on screen")
    let frames = probe.frames   // before the window closes: a view that leaves the layout drops its frame
    after(state)
    window.contentView = nil
    window.close()
    return frames
  }

  /// The list's layout: the content exactly `FitPopoverView.width` wide; the header, and the count line when
  /// `counted`, inside it; `rows` row probes, in order top to bottom, none overlapping, each inside the width; none
  /// past them and no empty text. Returns the rows' frames.
  @discardableResult
  func checkFitList(_ frames: [String: CGRect], name: String, rows: Int, counted: Bool = true) -> [CGRect] {
    guard let container = frames["fit.container"] else {
      check(false, "\(name): the popover was laid out")
      return []
    }
    check(abs(container.width - FitPopoverView.width) < 0.5,
          String(format: "%@: the content is %.0f pt wide (%.1f)", name, FitPopoverView.width, container.width))
    for part in ["fit.header"] + (counted ? ["fit.count"] : []) {
      check(frames[part].map { inside($0, container) } == true,
            "\(name): \(part) \(describe(frames[part])) is present and inside the content")
    }
    let rowFrames = (0..<rows).compactMap { frames["fit.row.\($0)"] }
    check(rowFrames.count == rows, "\(name): one probe per row (\(rowFrames.count) of \(rows))")
    check(frames["fit.row.\(rows)"] == nil && frames["fit.empty"] == nil, "\(name): no further row and no empty text")
    let outside = rowFrames.indices.filter { !inside(rowFrames[$0], container) }
    check(outside.isEmpty, "\(name): every row lies inside the content (outside: \(outside))")
    let unordered = rowFrames.indices.dropFirst().filter { rowFrames[$0].minY < rowFrames[$0 - 1].maxY - 0.5 }
    check(unordered.isEmpty, "\(name): the rows run top to bottom in order without overlapping (not: \(unordered))")
    var overlapping: [String] = []
    for i in rowFrames.indices {
      for j in rowFrames.indices where j > i && overlap(rowFrames[i], rowFrames[j]) { overlapping.append("\(i)/\(j)") }
    }
    check(overlapping.isEmpty, "\(name): no two rows overlap (\(overlapping))")
    if let header = frames["fit.header"], let first = rowFrames.first {
      check(first.minY >= header.maxY, "\(name): the rows start under the header")
    }
    return rowFrames
  }

  /// The fit popover alone (fit design F10): the fixture's list with a row held; ten rows with a pinned "from these
  /// notes" row first, the current chord last and one row whose reasons are two long sentences; the empty list.
  func checkFitPopover() {
    // (a) The fixture's nine rows, Dm7 held (the PNG shows it pressed).
    var heldToken: Int?
    let full = renderFitPopover("full", snapshot: data("snapshot-fit.json"), before: { state in
      state.openFit(trackId: 1)   // a press starts only on a wanted list (fit design F11); this stub never answers
      if let row = state.snapshot?.fit?.rows[2], let drawn = renderedList(state) {
        heldToken = state.pressFitRow(row, rendered: drawn)
      }
      check(state.heldCellId != nil, "full: a row is held for the render")
    }, after: { state in
      state.releaseFitRow(PressRelease(reason: .disappeared), token: heldToken ?? 0)
    })
    checkFitList(full, name: "full", rows: 9)

    // (b) Ten rows: a pinned chord from the notes first, Am (now) last, Bb's reasons two long sentences.
    let long = ["G# is outside the scale, and so is the D# that answers it on the next beat of the bar",
                "F is an avoid note (b6) over this chord, and it falls on the strongest beat of the bar"]
    let ten = renderFitPopover("ten", snapshot: fitSnapshot { fit in
      var rows = fit["rows"] as! [[String: Any]]
      rows[4]["reasonTexts"] = long
      rows.insert(fitRow(root: 5, type: "maj7", symbol: "Fmaj7", roman: "IVmaj7", function: "PD", fit: 100,
                         fromNotes: true, reasons: ["all 3 notes are chord tones"], voicing: [65, 69, 72, 76]), at: 0)
      fit["rows"] = rows
    })
    let tenRows = checkFitList(ten, name: "ten", rows: 10)
    if tenRows.count == 10 {
      let oneLine = tenRows.map(\.height).min() ?? 0
      let longRow = tenRows[5].height
      print(String(format: "  row heights: one line %.1f, the two-sentence row %.1f", oneLine, longRow))
      // Two lines of the 11-pt reasons are one line plus about 13 pt; a third would add 13 more.
      check(longRow >= oneLine + 8 && longRow <= oneLine + 18,
            String(format: "ten: the two-sentence row wraps to two lines and no more (%.1f pt against one line's %.1f)",
                   longRow, oneLine))
    }

    // (c) No notes over the target: the empty text, no rows, no count line.
    let empty = renderFitPopover("empty", snapshot: fitSnapshot { fit in
      fit["rows"] = [[String: Any]]()
      fit["noteCount"] = 0
    })
    if let container = empty["fit.container"] {
      check(abs(container.width - FitPopoverView.width) < 0.5, "empty: the content is 400 pt wide")
      check(empty["fit.header"].map { inside($0, container) } == true, "empty: the header is inside the content")
      check(empty["fit.empty"].map { inside($0, container) } == true, "empty: the empty text shows inside the content")
    } else {
      check(false, "empty: the popover was laid out")
    }
    check(!empty.keys.contains { $0.hasPrefix("fit.row.") }, "empty: no row")
    check(empty["fit.count"] == nil, "empty: no count line")
  }

  static let presetsPopoverCanvas = CGSize(width: 460, height: 700)

  /// `PresetsPopoverView` alone (the real popover cannot be presented offscreen), from `snapshot`, written to
  /// `<mode>-<name>-<w>x<h>.png`. Returns the frames.
  func renderPresetsPopover(_ name: String, snapshot: Data) -> [String: CGRect] {
    print("  -- \(name)")
    let defaults = MemoryDefaults()
    let shell = ShellStub()
    let state = ChordLabState(sendCommand: { tag, data in shell.receive(tag: tag, data: data) },
                              mouseButtonsDown: { false }, clipboardToken: "doc-1", defaults: defaults,
                              followDismissals: FollowDismissals())
    state.applySnapshot(json: snapshot)
    let probe = FrameProbe()
    let size = Self.presetsPopoverCanvas
    let root = PresetsPopoverView(dismiss: {})
      .probeFrame("presets.container")
      .environmentObject(state)
      .environment(\.frameProbe, probe)
      .defaultAppStorage(defaults)
      .frame(width: size.width, height: size.height, alignment: .topLeading)
      .background(Color(nsColor: .windowBackgroundColor))
    let (host, window) = render(root, size: size, probe: probe)
    printFrames(probe.frames)
    writePNG(host, to: out.appendingPathComponent("\(currentMode)-\(name)-\(Int(size.width))x\(Int(size.height)).png"))
    check(window.isVisible == false, "\(name): the window was never on screen")
    let frames = probe.frames
    window.contentView = nil
    window.close()
    return frames
  }

  /// The Presets popover (sections by the project key; the list keeps to the popover's width). The width checks cannot
  /// see the Live bug (offscreen lays the list out right either way); they pin what the layout promises.
  func checkPresetsPopover() {
    let minorKey: [String: Any] = ["tonic": ["letter": "D", "alter": 1], "mode": "Phrygian"]
    let minorPatch: (inout [String: Any]) -> Void = { object in
      object["projectKey"] = minorKey
      var presets = object["presets"] as! [[String: Any]]
      for index in presets.indices { presets[index]["fits"] = presets[index]["tonality"] as? String != "Major" }
      object["presets"] = presets
    }
    // A track with notes widens the popover to 450 pt (`tracksHaveNotes`).
    let withNotes: (inout [String: Any]) -> Void = { object in
      let tracks = (try? JSONSerialization.jsonObject(with: self.data("snapshot-tracks.json")) as? [String: Any])?["tracks"]
      object["tracks"] = tracks
    }
    let cMajorCaption = "They still load transposed to C. Some chords may fall outside C Major."
    let minorCaption = "They still load transposed to D♯. Some chords may fall outside D♯ Phrygian."
    let cases: [(name: String, snapshot: Data, titles: [String], captions: [String], wide: Bool)] = [
      ("cmajor", data("snapshot-home-empty.json"),
       ["For major keys like C Major", "Written for minor keys"], [cMajorCaption], false),
      ("minor", json("snapshot-home-empty.json", edit: minorPatch),
       ["For minor keys like D♯ Phrygian", "Written for major keys"], [minorCaption], false),
      ("cmajor-notes", json("snapshot-home-empty.json", edit: withNotes),
       ["For major keys like C Major", "Written for minor keys"], [cMajorCaption], true),
      ("short", json("snapshot-home-empty.json") { object in
         object["presets"] = Array((object["presets"] as! [[String: Any]]).filter { $0["tonality"] as? String == "Major" }.prefix(2))
       }, ["For major keys like C Major"], [], false),
      ("minor-notes", json("snapshot-home-empty.json") { object in minorPatch(&object); withNotes(&object) },
       ["For minor keys like D♯ Phrygian", "Written for major keys"], [minorCaption], true),
    ]
    for c in cases {
      let width = PresetStyle.popoverWidth(tracksHaveNotes: c.wide)
      let contentWidth = PresetsPopoverView.contentWidth(tracksHaveNotes: c.wide)
      let frames = renderPresetsPopover(c.name, snapshot: c.snapshot)
      guard let container = frames["presets.container"] else {
        check(false, "\(c.name): the popover was laid out")
        continue
      }
      check(abs(container.width - width) < 0.5, "\(c.name): the popover is \(Int(width)) pt wide")
      let content = CGRect(x: container.minX + PresetsPopoverView.padding, y: container.minY,
                           width: contentWidth, height: container.height)
      var rowNames: [String] = []
      if let snap = try? JSONDecoder().decode(Snapshot.self, from: c.snapshot) {
        let sections = PresetStyle.sections(snap.presets ?? [], keyName: KeyNames.displayName(snap.projectKey),
                                            tonicName: KeyNames.tonicName(snap.projectKey.tonic))
        check(sections.compactMap(\.title) == c.titles, "\(c.name): the section titles read \(sections.compactMap(\.title))")
        check(sections.compactMap(\.caption) == c.captions, "\(c.name): the caption reads \(sections.compactMap(\.caption))")
        // Straight from the snapshot: a preset the sectioning drops must fail here.
        let ids = (snap.presets ?? []).map(\.id)
        let shown = sections.flatMap(\.groups).flatMap(\.presets).map(\.id)
        check(shown.count == ids.count && Set(shown) == Set(ids) && Set(ids).count == ids.count,
              "\(c.name): every one of the snapshot's \(ids.count) presets is in a section exactly once (\(shown.count) shown)")
        rowNames = ids.map { "presets.row.\($0)" }
      } else {
        check(false, "\(c.name): the snapshot decodes")
      }
      let titles = (0...).prefix { frames["presets.section.\($0)"] != nil }
      check(titles.count == c.titles.count, "\(c.name): \(c.titles.count) section titles (\(titles.count))")
      var last = -CGFloat.infinity
      for index in titles {
        let frame = frames["presets.section.\(index)"]!
        check(frame.minY > last, "\(c.name): section title \(index) is below the one before")
        last = frame.minY
      }
      var outside: [String] = []
      for name in ["presets.picker", "presets.scroll"] + titles.map({ "presets.section.\($0)" }) + rowNames {
        guard let frame = frames[name] else {
          check(false, "\(c.name): \(name) was laid out")
          continue
        }
        if frame.minX < content.minX - 0.5 || frame.maxX > content.maxX + 0.5 { outside.append(name) }
      }
      check(outside.isEmpty, "\(c.name): the picker, scroll view, titles and all \(rowNames.count) rows lie inside the content width \(Int(contentWidth)) (outside: \(outside))")
      if let scroll = frames["presets.scroll"] {
        check(abs(scroll.width - contentWidth) < 0.5, "\(c.name): the scroll view is exactly the content width")
      }
      check(frames["presets.heading"] == nil, "\(c.name): the transport row's list has no section heading")
    }
    // Opened from a section's menu (SectionMenu.swift; section presets Task 5).
    checkSectionPresetsPopover()
  }

  /// The editor fed to `state`, at `size`.
  func editorRoot(_ state: ChordLabState, defaults: MemoryDefaults, probe: FrameProbe, size: CGSize) -> some View {
    ContentView()
      .environmentObject(state)
      .environment(\.frameProbe, probe)
      .defaultAppStorage(defaults)
      .frame(width: size.width, height: size.height)
  }

  /// Which toolbar row shows: "wide", "compact", or a description of what is wrong.
  func toolbarRow(_ frames: [String: CGRect]) -> String {
    switch (frames["roll.toolbar.wide"] != nil, frames["roll.toolbar.compact"] != nil) {
    case (true, false): return "wide"
    case (false, true): return "compact"
    case (true, true): return "both"
    case (false, false): return "none"
    }
  }

  /// The toolbar's layout in one render: Fit inside the toolbar and right of Generate's end, the row's last control
  /// (the nudges) ending inside the toolbar, the toolbar spanning the roll, and the popover's anchor on the visible
  /// Fit button.
  func checkToolbarLayout(_ frames: [String: CGRect], _ name: String) {
    guard let toolbar = frames["roll.toolbar"], let generate = frames["roll.generate"], let fit = frames["roll.fit"],
          let nudges = frames["roll.nudges"], let roll = frames["roll"] else {
      check(false, "\(name): the roll, its toolbar, Generate, Fit and the nudges were laid out")
      return
    }
    print(String(format: "  %@: toolbar x %.1f w %.1f; generate x %.1f-%.1f; fit x %.1f-%.1f; nudges end %.1f; roll x %.1f-%.1f",
                 name, toolbar.minX, toolbar.width, generate.minX, generate.maxX, fit.minX, fit.maxX, nudges.maxX,
                 roll.minX, roll.maxX))
    check(inside(fit, toolbar), "\(name): Fit \(describe(fit)) lies inside the toolbar \(describe(toolbar))")
    check(fit.minX >= generate.maxX, String(format: "%@: Fit starts right of Generate's end (%.1f >= %.1f)", name,
                                            fit.minX, generate.maxX))
    check(abs(toolbar.minX - roll.minX) < 0.5 && abs(toolbar.maxX - roll.maxX) < 0.5,
          "\(name): the toolbar spans the roll's width")
    check(nudges.maxX <= toolbar.maxX + 0.5,
          String(format: "%@: the row's last control ends inside the roll (%.1f <= %.1f)", name, nudges.maxX,
                 toolbar.maxX))
    if let anchor = frames["roll.fit.anchor"] {
      check(abs(anchor.minX - fit.minX) < 1 && abs(anchor.maxX - fit.maxX) < 1 && abs(anchor.midY - fit.midY) < 1,
            "\(name): the popover hangs from the visible Fit button (anchor \(describe(anchor)))")
    } else {
      check(false, "\(name): the popover's anchor was laid out")
    }
  }

  /// Which row shows for each case (measured; see the README): at 900 x 800 the text row with any titles, at
  /// 700 x 632 the compact row with the widest titles and the text row with the default ones.
  static func expectedToolbarRow(width: CGFloat, widest: Bool) -> String {
    width >= 900 || !widest ? "wide" : "compact"
  }

  /// The roll toolbar (fit design F1, F10; the critique's finding 9) with Bass open in `snapshot-tracks.json` at
  /// `size`, with the default Grid and Snap and with the widest titles the toolbar's comment names (1/16T, Chord +
  /// tensions); then, once, an open fit list across a switch from the text row to the compact row and back.
  func checkRollToolbar(size: CGSize) {
    for widest in [false, true] {
      let name = widest ? "widest" : "default"
      print("  -- \(name)")
      let defaults = MemoryDefaults()
      let shell = ShellStub()
      let state = ChordLabState(sendCommand: { tag, data in shell.receive(tag: tag, data: data) },
                                mouseButtonsDown: { false }, clipboardToken: "doc-1", defaults: defaults,
                                followDismissals: FollowDismissals())
      state.applySnapshot(json: data("snapshot-tracks.json"))
      state.openLane = .track(1)
      if widest {
        state.setRollGrid(trackId: 1, .sixteenthTriplet)
        state.setRollSnap(trackId: 1, .chordAndTensions)
      }
      let probe = FrameProbe()
      let (host, window) = render(editorRoot(state, defaults: defaults, probe: probe, size: size), size: size,
                                  probe: probe)
      let frames = probe.frames
      printFrames(frames.filter { $0.key.hasPrefix("roll") })
      writePNG(host, to: out.appendingPathComponent("\(currentMode)-\(name)-\(Int(size.width))x\(Int(size.height)).png"))
      check(window.isVisible == false, "\(name): the window was never on screen")
      let row = toolbarRow(frames)
      let expected = Self.expectedToolbarRow(width: size.width, widest: widest)
      print("  \(name): the \(row) row shows")
      check(row == expected, "\(name): the \(expected) row shows (\(row))")
      checkToolbarLayout(frames, name)
      window.contentView = nil
      window.close()
    }
    if size == ViewHarness.sizes[0] { checkFitAcrossRowSwitch() }
  }

  /// An open fit list while the toolbar switches rows (the critique's finding 9): the editor with the list open at
  /// 900 x 800 (the text row), then with the widest titles at 700 x 632 (the compact row), then back. After each, the
  /// list is still wanted, still carried, and no clear was sent; the presenter's anchor follows the visible button.
  func checkFitAcrossRowSwitch() {
    print("  -- fit list across a row switch")
    let (state, shell) = fitState()
    state.openFit(trackId: 1)
    let defaults = MemoryDefaults()
    let probe = FrameProbe()
    let wide = ViewHarness.sizes[1]
    let narrow = ViewHarness.sizes[0]
    let host = NSHostingView(rootView: editorRoot(state, defaults: defaults, probe: probe, size: wide))
    host.frame = CGRect(origin: .zero, size: wide)
    let window = NSWindow(contentRect: CGRect(x: -30000, y: -30000, width: wide.width, height: wide.height),
                          styleMask: [.borderless], backing: .buffered, defer: false)
    window.isReleasedWhenClosed = false
    window.isRestorable = false
    window.appearance = NSAppearance(named: .darkAqua)
    window.contentView = host
    let steps: [(String, CGSize, Bool, String)] = [("open", wide, false, "wide"), ("narrowed", narrow, true, "compact"),
                                                   ("widened", wide, false, "wide")]
    for (name, size, widest, expected) in steps {
      state.setRollGrid(trackId: 1, widest ? .sixteenthTriplet : RollGrid.default)
      state.setRollSnap(trackId: 1, widest ? .chordAndTensions : PitchSnap.default)
      window.setContentSize(size)
      host.frame = CGRect(origin: .zero, size: size)
      host.rootView = editorRoot(state, defaults: defaults, probe: probe, size: size)
      settle(host, probe: probe)
      drainMainQueue()
      let frames = probe.frames
      let row = toolbarRow(frames)
      print("  \(name) (\(Int(size.width))x\(Int(size.height))): the \(row) row shows; popover content laid out: "
            + "\(frames["fit.header"] != nil)")
      check(row == expected, "switch \(name): the \(expected) row shows (\(row))")
      check(state.fitWanted && state.snapshot?.fit != nil,
            "switch \(name): the list is still wanted and carried (wanted \(state.fitWanted))")
      check(fitCount(shell, "clear") == 0, "switch \(name): no clear was sent (\(fitCount(shell, "clear")))")
      if let anchor = frames["roll.fit.anchor"], let fit = frames["roll.fit"] {
        check(abs(anchor.minX - fit.minX) < 1 && abs(anchor.maxX - fit.maxX) < 1,
              "switch \(name): the popover hangs from the visible Fit button")
      } else {
        check(false, "switch \(name): Fit and the popover's anchor were laid out")
      }
      writePNG(host, to: out.appendingPathComponent("\(currentMode)-fit-\(name)-\(Int(size.width))x\(Int(size.height)).png"))
    }
    check(window.isVisible == false, "switch: the window was never on screen")
    window.contentView = nil
    window.close()
  }
}

// MARK: - The Generate menu's state (generators plan Task 10)

/// How the stub shell answers a generate command in the `generate-state` checks (generators design G11), inside the
/// send as the plug-in does.
enum GenerateAnswer {
  /// The new snapshot, in the same document: the generate was applied (`GenerateDocument.apply`), its content
  /// revision one higher.
  case snapshot
  /// The current snapshot again, in the same document, its content revision unchanged: the generate was accepted but
  /// its result equals the current notes (plan clarification 8: a no-op that records nothing), as the plug-in pushes
  /// a snapshot after every accepted command.
  case unchanged
  /// An error, in the same document: the generate was refused (a track limit, say); the document is unchanged.
  case error
  /// Another document's token, then its snapshot (`GenerateDocument.loaded`): a host state load replaced the
  /// document, so the command was stale and is not applied.
  case otherLineage
  /// Nothing: no plug-in answering.
  case none
}

/// One document's Generate history as the stub engine keeps it between replies: per track the last Generate's
/// record and the non-zero last take per pattern (generate takes design K6), plus the eight newest distinct takes
/// across patterns and families (generate takes design K15). Only an applied Generate changes these and the content
/// revision. The stub writes no notes, so every applied Generate counts as one that changed them and moves the
/// revision; an error answer and a no-op answer (`GenerateAnswer.unchanged`, the same snapshot again) leave the
/// document and its revision alone.
struct GenerateDocument {
  /// One written take, for `generated` and for each item in the snapshot's `recent` (generate takes design K16).
  struct Record {
    let family: String
    let pattern: String
    let take: Int
    let takeCount: Int

    var json: [String: Any] {
      ["family": family, "pattern": pattern, "take": take, "takeCount": takeCount]
    }
  }

  var records: [Int: Record] = [:]
  /// Track, then family, then pattern wire name, then the last take (never 0: a take 0 is left out).
  var takes: [Int: [String: [String: Int]]] = [:]
  /// Distinct written takes by track ID, newest first, identified by family, pattern and take (generate takes design
  /// K15). A track without recent writes has no key.
  var recent: [Int: [Record]] = [:]
  /// The store's content revision (`DocumentStore::revision`): `snapshot-tracks.json`'s 15 to begin with, one more
  /// after every applied generate (a commit that changed the notes), never moved by a no-op.
  var revision: UInt64 = 15

  /// The engine's take count of a pattern (`takeCount`, engine/include/chordlab/generate.h and generate_lead.h): bass
  /// Roots, Root pulse, Root-fifth, Octaves, Arpeggio and Root-fifth-seventh 8, Follow feel 4, Walking 12, Riff 64;
  /// lead Motif and Pentatonic riff 64; Keep a note 2 in both families; every other lead pattern 1.
  static func takeCount(family: String, pattern: String) -> Int {
    switch (family, pattern) {
    case ("bass", "riff"), ("lead", "motif"), ("lead", "pentatonicRiff"): return 64
    case ("bass", "roots"), ("bass", "rootPulse"), ("bass", "rootFifth"), ("bass", "octaves"), ("bass", "arpeggio"),
         ("bass", "rootFifthSeventh"): return 8
    case ("bass", "followFeel"): return 4
    case ("bass", "walking"): return 12
    case (_, "keepANote"): return 2
    default: return 1
    }
  }

  /// A generate command applied as the engine applies one that changes the notes (generate takes design K6, K8):
  /// `variation` reduced modulo the pattern's take count (a one-take pattern's every variation is take 0; Riff, Motif
  /// and Pentatonic riff wrap at 64) becomes the track's record and the pattern's last take (left out when 0).
  /// The written take goes to the front of the recent list, replacing any equal entry and evicting the oldest past
  /// eight (generate takes design K15). The content revision moves by one.
  mutating func apply(_ command: [String: Any]) {
    guard let cmd = command["cmd"] as? String, let trackId = command["trackId"] as? Int,
          let pattern = command["pattern"] as? String, let variation = command["variation"] as? Int else { return }
    let family = cmd == "generateBass" ? "bass" : "lead"
    let count = Self.takeCount(family: family, pattern: pattern)
    let take = variation % count
    let record = Record(family: family, pattern: pattern, take: take, takeCount: count)
    records[trackId] = record
    var track = takes[trackId] ?? [:]
    var familyTakes = track[family] ?? [:]
    familyTakes[pattern] = take == 0 ? nil : take
    track[family] = familyTakes.isEmpty ? nil : familyTakes
    takes[trackId] = track.isEmpty ? nil : track
    var written = recent[trackId] ?? []
    written.removeAll { $0.family == family && $0.pattern == pattern && $0.take == take }
    written.insert(record, at: 0)
    recent[trackId] = Array(written.prefix(8))
    revision += 1
  }

  /// The document ("doc-2") the `otherLineage` answer loads. Only Lead (2) has history: Motif's wire take 7 of 64
  /// follows Pentatonic riff's wire take 3. The revision is that of the loaded document.
  static let loaded: GenerateDocument = {
    let motif = Record(family: "lead", pattern: "motif", take: 7, takeCount: 64)
    let pentatonic = Record(family: "lead", pattern: "pentatonicRiff", take: 3, takeCount: 64)
    return GenerateDocument(records: [2: motif], takes: [2: ["lead": ["motif": 7, "pentatonicRiff": 3]]],
                            recent: [2: [motif, pentatonic]], revision: 3)
  }()
}

/// What the stub shell answers a generate command with, and the document it keeps; a check may change the answer
/// between clicks.
final class GenerateAnswerBox {
  var answer: GenerateAnswer = .snapshot
  /// The stub engine's document: what the next snapshot carries.
  var document = GenerateDocument()
}

extension Harness {
  /// The patterns the checks click and the track each is clicked on: Riff on Bass (1), Motif on Lead (2), Pentatonic
  /// riff on the Other track (3, whose menu nests the families). Every pattern sends a take now (generate takes design
  /// K8) and any can be refused; these three are the ones whose takes change their note count.
  static let clickedPatterns: [(pattern: GeneratePattern, trackId: Int)] = [
    (.bass(.riff), 1), (.lead(.motif), 2), (.lead(.pentatonicRiff), 3),
  ]

  /// The tracks of `generateSnapshot()`.
  static let generateTrackIds = [1, 2, 3]

  /// The key of track `trackId`'s refused take of `pattern` in `refusedTakes`.
  static func takeKey(_ trackId: Int, _ pattern: GeneratePattern) -> String { "\(trackId)/\(pattern.wireName)" }

  /// Whether `message` is a generate command (`generateBass` or `generateLead`).
  static func isGenerate(_ message: ShellStub.Message) -> Bool {
    guard message.tag == kMsgTagCommand, let cmd = message.json?["cmd"] as? String else { return false }
    return cmd == "generateBass" || cmd == "generateLead"
  }

  /// `snapshot-tracks.json` with a third track, a copy of Lead (id 3, Other unless given `otherRole`): Bass 1, Lead 2,
  /// Other 3; four chords, chords 2 and 3 selected, so every menu's first group is the selection's (`scope` [2, 3]);
  /// `document`'s content revision as `revision`. Each track carries `document`'s record as `generated`, its takes as
  /// `takes` and its recent takes as `recent` (each with `takeCount`), as the engine writes them (generate takes
  /// design K16); the empty document (the first snapshot of every state) carries none of the three members, so no
  /// entry is ticked, no group has "again", and an entry with nothing refused sends take 0. No track carries the
  /// fixture's `fill` (the stub cannot derive it, and a copied one would be stale after its writes) unless `fill`
  /// gives it, by track id, as the engine writes it (`{"chords": n, "as": {...}}`; fill the empty chords design F10).
  func generateSnapshot(_ document: GenerateDocument = GenerateDocument(), otherRole: TrackRole = .other,
                        fill: [Int: [String: Any]] = [:]) -> Data {
    json("snapshot-tracks.json") { object in
      var tracks = object["tracks"] as! [[String: Any]]
      var other = tracks[1]
      other["id"] = 3
      other["name"] = "Other"
      other["role"] = otherRole.rawValue
      tracks.append(other)
      for i in tracks.indices {
        let id = tracks[i]["id"] as! Int
        if let record = document.records[id] { tracks[i]["generated"] = record.json }
        if let takes = document.takes[id] { tracks[i]["takes"] = takes }
        if let recent = document.recent[id], !recent.isEmpty { tracks[i]["recent"] = recent.map(\.json) }
        tracks[i]["fill"] = fill[id]
      }
      object["tracks"] = tracks
      object["revision"] = document.revision
    }
  }

  /// A state on `defaults` (lineage "doc-1") fed `generateSnapshot()` of an empty document, whose stub shell answers
  /// a generate command inside the send as `box` says, keeping the document in `box` between replies: applied (the
  /// command's record, take and recent list written, its revision moved, then its snapshot), unchanged (the
  /// same document's snapshot again, its revision too), an error (the document unchanged),
  /// another document ("doc-2", `GenerateDocument.loaded`, replacing the kept one) and its snapshot, or nothing.
  /// Other commands get no answer.
  func generateState(defaults: UserDefaults = MemoryDefaults(),
                     box: GenerateAnswerBox = GenerateAnswerBox()) -> (ChordLabState, ShellStub) {
    let shell = ShellStub()
    let state = ChordLabState(sendCommand: { tag, data in shell.receive(tag: tag, data: data) },
                              mouseButtonsDown: { false }, clipboardToken: "doc-1", defaults: defaults,
                              followDismissals: FollowDismissals())
    shell.onCommand = { [weak state, unowned self] message in
      guard let state, Self.isGenerate(message) else { return }
      switch box.answer {
      case .snapshot:
        box.document.apply(message.json ?? [:])
        state.applySnapshot(json: generateSnapshot(box.document))
      case .unchanged:
        state.applySnapshot(json: generateSnapshot(box.document))
      case .error: state.applyError(json: Data(#"{"schema":1,"error":"a track holds at most 1024 notes"}"#.utf8))
      case .otherLineage:
        box.document = .loaded
        state.clipboardToken = "doc-2"
        state.applySnapshot(json: generateSnapshot(box.document))
      case .none: break
      }
    }
    state.applySnapshot(json: generateSnapshot(box.document))
    return (state, shell)
  }

  /// Every refused take of the clicked patterns on tracks 1–3 the editor remembers (`RollViewState.refusedTakes`),
  /// keyed by `takeKey`; a pattern with none has no key (a refused take 0 is a key with 0).
  func refusedTakes(_ state: ChordLabState) -> [String: Int] {
    var takes: [String: Int] = [:]
    for trackId in Self.generateTrackIds {
      for (pattern, _) in Self.clickedPatterns {
        if let take = state.rolls.states[trackId].refusedTakes[pattern] { takes[Self.takeKey(trackId, pattern)] = take }
      }
    }
    return takes
  }

  /// Gives every track a distinct refused take of each clicked pattern: track t's of the n-th pattern of
  /// `clickedPatterns` (n from 1) is 10 t + n, so the next click on it sends 10 t + n + 1.
  func seedRefusedTakes(_ state: ChordLabState) {
    guard let timing = state.rollTiming else {
      check(false, "seed: the state has a roll timing after its first snapshot")
      return
    }
    var states = state.rolls.states
    for trackId in Self.generateTrackIds {
      for (index, entry) in Self.clickedPatterns.enumerated() {
        states.edit(trackId: trackId, timing: timing) { roll, _, _ in
          roll.refusedTakes[entry.pattern] = 10 * trackId + index + 1
        }
      }
    }
    state.rolls.states = states
  }

  /// Track `trackId`'s Generate menu as the roll draws it now (`PianoRollView`: the track's role, record, takes and
  /// recent takes from the snapshot, its refused takes, the switch, the lineage). Nil for a missing track.
  func generateMenu(_ state: ChordLabState, trackId: Int) -> GenerateMenu? {
    guard let snapshot = state.snapshot, let track = snapshot.track(id: trackId) else { return nil }
    return GenerateOptions.menu(snapshot, trackId: trackId, role: track.role,
                                refused: state.rolls.states[trackId].refusedTakes, sevenths: state.generateSevenths,
                                lineage: state.clipboardToken)
  }

  /// The entries of `pattern` in the first group (the selection's) of track `trackId`'s menu: the pattern entry,
  /// "again" and "Back to" when offered (generate takes design K5 and K14), and its recent takes (K15).
  func drawnEntries(_ state: ChordLabState, trackId: Int, pattern: GeneratePattern) -> [GenerateEntry] {
    generateMenu(state, trackId: trackId)?.groups.first?.entries.filter { $0.pattern == pattern } ?? []
  }

  /// Every message `shell` received while `body` ran, whatever its tag.
  func messages(_ shell: ShellStub, _ body: () -> Void) -> [ShellStub.Message] {
    let before = shell.sent.count
    body()
    return Array(shell.sent.dropFirst(before))
  }

  /// `object` as JSON text with sorted keys, as the stub received it: a JSON boolean prints `true`, a number `1`, so
  /// two objects are the same message exactly when their texts are equal.
  static func canonical(_ object: [String: Any]?) -> String {
    guard let object, let data = try? JSONSerialization.data(withJSONObject: object, options: [.sortedKeys]) else {
      return "<no JSON object>"
    }
    return String(decoding: data, as: UTF8.self)
  }

  /// `messages` on one line: each one's tag and JSON text (for a check's message).
  static func describe(_ messages: [ShellStub.Message]) -> String {
    messages.isEmpty ? "nothing sent" : messages.map { "tag \($0.tag) \(canonical($0.json))" }.joined(separator: ", ")
  }

  /// The whole generate command the editor sends for `pattern` on track `trackId` for the selection (chords 2 and 3),
  /// as `ChordLabState.send(command:)` stamps it (generators design G12; `CommandLineage`): `cmd`, `trackId`,
  /// `pattern`, `scope`, `variation` `take` (every pattern, generate takes design K8), `"sevenths": true` when
  /// `sevenths` (no key otherwise), `lineage` the document the menu was drawn for, and `"schema": 1`. With `fill` (a
  /// Fill row or Fill's "as before", fill the empty chords design F9): `"fill": true` in place of `scope`.
  static func expectedGenerate(_ pattern: GeneratePattern, trackId: Int, take: Int, sevenths: Bool,
                               lineage: String, fill: Bool = false) -> [String: Any] {
    var command: [String: Any] = ["cmd": pattern.family == .bass ? "generateBass" : "generateLead",
                                  "trackId": trackId, "pattern": pattern.wireName,
                                  "variation": take, "lineage": lineage, "schema": 1]
    if fill { command["fill"] = true } else { command["scope"] = [2, 3] }
    if sevenths { command["sevenths"] = true }
    return command
  }

  /// Whether `entry` is one of the Fill submenu's (a pattern row or "as before").
  static func isFill(_ entry: GenerateEntry) -> Bool { entry.kind == .fill || entry.kind == .fillAsBefore }

  /// Whether `sent` is exactly one message, a command (`kMsgTagCommand`) whose JSON is `expected` as a whole (the
  /// same keys and values, JSON booleans as booleans), and whose `sevenths`, when present, is a JSON boolean
  /// (`CFBoolean`), not the number 1.
  static func isOnly(_ sent: [ShellStub.Message], _ expected: [String: Any]) -> Bool {
    guard sent.count == 1, sent[0].tag == kMsgTagCommand, let json = sent[0].json else { return false }
    if let sevenths = json["sevenths"], CFGetTypeID(sevenths as CFTypeRef) != CFBooleanGetTypeID() { return false }
    return canonical(json) == canonical(expected)
  }

  /// The `generate-state` mode (generators plan Task 10; generators design G11; generate takes plan clarifications 4,
  /// 6, 7, Task 7): the refused takes of each clicked pattern, the three patterns on one track, the Add sevenths
  /// switch, a lineage change, and a click of each kind against a stub that keeps each track's record, takes and
  /// recent takes between replies. The new menu items are checked through the toolbar's actual menu content
  /// (generate takes design K14 and K15), fed by the stub's snapshots (`GenerateDocument`).
  func checkGenerateState() {
    for (pattern, trackId) in Self.clickedPatterns { checkGenerateRefusedTakes(pattern, trackId: trackId) }
    checkGenerateOneTrack()
    checkGenerateSevenths()
    checkGenerateLineageReset()
    checkGenerateClicks()
    checkGeneratePreviousWrap()
    checkGenerateRecentScopes()
    checkGenerateRecentCapacity()
    checkGenerateUnchanged()
    checkGenerateOtherDocument()
    checkGenerateMenuMarks()
    checkGenerateFillMenu()
    checkGenerateFillClick()
    checkGenerateFillStale()
    checkGenerateFillOther()
  }

  /// `pattern` clicked on track `trackId`, every clicked pattern's refused take seeded (`seedRefusedTakes`): the
  /// entry sends the refused take + 1; a refusal by the same document remembers that take on that track and pattern
  /// only; an applied generate forgets that pattern's refused take only; another document's answer forgets them all;
  /// an accepted no-op (the revision unchanged, plan clarification 8) and no answer change nothing; an entry drawn
  /// before its refused take changed sends nothing; with nothing refused the entry sends the snapshot's take, 0.
  /// Every click is checked against all it sent: one message, the whole command, or none.
  func checkGenerateRefusedTakes(_ pattern: GeneratePattern, trackId: Int) {
    let name = "\(pattern.title) on track \(trackId)"
    let key = Self.takeKey(trackId, pattern)
    print("  -- \(name)")
    for answer in [GenerateAnswer.snapshot, .error, .otherLineage, .none, .unchanged] {
      let label: String
      switch answer {
      case .snapshot: label = "a (applied)"
      case .unchanged: label = "g (accepted, unchanged)"
      case .error: label = "b (refused)"
      case .otherLineage: label = "c (another lineage)"
      case .none: label = "d (no answer)"
      }
      let box = GenerateAnswerBox()
      box.answer = answer
      let (state, shell) = generateState(box: box)
      seedRefusedTakes(state)
      let before = refusedTakes(state)
      let seeded = before[key] ?? -1
      let lineage = state.clipboardToken
      let drawn = drawnEntries(state, trackId: trackId, pattern: pattern)
      guard drawn.count == 1, drawn[0].kind == .pattern, !drawn[0].isTicked, drawn[0].take == seeded + 1 else {
        check(false, "\(name) \(label): the menu holds one unticked entry sending \(seeded + 1) (\(drawn.count) entries)")
        continue
      }
      let errors = state.errorSerial
      let sent = messages(shell) { state.generate(drawn[0]) }
      check(Self.isOnly(sent, Self.expectedGenerate(pattern, trackId: trackId, take: seeded + 1, sevenths: false,
                                                    lineage: lineage)),
            "\(name) \(label): one message, the command with variation \(seeded + 1) (the refused take + 1), "
              + "lineage \(lineage) and no sevenths (\(Self.describe(sent)))")
      check(answer == .error ? state.errorSerial == errors + 1 : state.errorSerial == errors,
            "\(name) \(label): the stub answered as asked (errors \(errors) -> \(state.errorSerial))")
      var expected = before
      switch answer {
      case .snapshot: expected[key] = nil
      case .error: expected[key] = seeded + 1
      case .otherLineage: expected = [:]
      case .none, .unchanged: break
      }
      let after = refusedTakes(state)
      check(after == expected,
            "\(name) \(label): refused takes \(after) (expected \(expected)): "
              + (answer == .snapshot ? "the applied pattern's is forgotten, every other stays"
                 : answer == .error ? "the refused take is remembered on this track and pattern only"
                 : answer == .otherLineage ? "the loaded document forgot them all"
                 : answer == .unchanged ? "a generate that changed nothing is not an applied one: nothing changed"
                 : "nothing changed"))
      if answer == .otherLineage {
        check(state.clipboardToken == "doc-2", "\(name) \(label): the answer came from another document")
      }
    }
    // e. Nothing refused: the entry sends the snapshot's take of the pattern (none: 0), and an applied answer stores
    // nothing.
    do {
      let (state, shell) = generateState()
      let lineage = state.clipboardToken
      let entry = drawnEntries(state, trackId: trackId, pattern: pattern).first
      let sent = messages(shell) { if let entry { state.generate(entry) } }
      check(Self.isOnly(sent, Self.expectedGenerate(pattern, trackId: trackId, take: 0, sevenths: false,
                                                    lineage: lineage)) && refusedTakes(state).isEmpty,
            "\(name) e (nothing refused): one message, variation 0, and no refused take stored (\(Self.describe(sent)))")
    }
    // f. A stale entry: drawn before its pattern's refused take changed, clicked after.
    do {
      let box = GenerateAnswerBox()
      box.answer = .error
      let (state, shell) = generateState(box: box)
      seedRefusedTakes(state)
      let seeded = refusedTakes(state)[key] ?? -1
      guard let stale = drawnEntries(state, trackId: trackId, pattern: pattern).first else {
        check(false, "\(name) f (stale): the menu holds the entry")
        return
      }
      state.generate(stale)
      check(refusedTakes(state)[key] == seeded + 1, "\(name) f (stale): the first click was refused at \(seeded + 1)")
      let before = refusedTakes(state)
      let sentStale = messages(shell) { state.generate(stale) }
      check(sentStale.isEmpty && refusedTakes(state) == before,
            "\(name) f (stale): the entry drawn before the refusal sends no message at all and stores nothing "
              + "(\(Self.describe(sentStale)))")
      let lineage = state.clipboardToken
      let fresh = drawnEntries(state, trackId: trackId, pattern: pattern).first
      let sentFresh = messages(shell) { if let fresh { state.generate(fresh) } }
      check(Self.isOnly(sentFresh, Self.expectedGenerate(pattern, trackId: trackId, take: seeded + 2, sevenths: false,
                                                         lineage: lineage)),
            "\(name) f (stale): the entry of the menu drawn now sends one message, the command with variation "
              + "\(seeded + 2) (\(Self.describe(sentFresh)))")
    }
  }

  /// The three clicked patterns refused one after another on the one track that offers them all (Other, track 3),
  /// every refused take seeded: each sends its whole command, and after each refusal exactly that pattern's refused
  /// take on that track has advanced, so it is stored under the clicked entry's pattern, not one read from the track.
  func checkGenerateOneTrack() {
    print("  -- the three patterns on the Other track")
    let box = GenerateAnswerBox()
    box.answer = .error
    let (state, shell) = generateState(box: box)
    seedRefusedTakes(state)
    var expected = refusedTakes(state)
    for (pattern, _) in Self.clickedPatterns {
      let key = Self.takeKey(3, pattern)
      let next = (expected[key] ?? -1) + 1
      let lineage = state.clipboardToken
      let entry = drawnEntries(state, trackId: 3, pattern: pattern).first
      let sent = messages(shell) { if let entry { state.generate(entry) } }
      check(entry?.kind == .pattern
              && Self.isOnly(sent, Self.expectedGenerate(pattern, trackId: 3, take: next, sevenths: false,
                                                         lineage: lineage)),
            "one track: \(pattern.title) sends one message, the command with variation \(next) "
              + "(\(Self.describe(sent)))")
      expected[key] = next
      let after = refusedTakes(state)
      check(after == expected,
            "one track: after \(pattern.title) was refused, only its refused take on track 3 advanced (now "
              + "\(after[key] ?? -1)); the other eight are as expected")
    }
  }

  /// The Add sevenths switch (generators design G11): off on empty defaults; set on, it publishes once, stores and
  /// sends nothing, and set on again publishes nothing; a second state on the same defaults starts on; the other
  /// state's change reaches the first through its defaults observer, once for two notifications; a notification from
  /// another defaults object is ignored even when the first state's own store disagrees with it; an entry drawn
  /// before the switch flipped sends nothing; the command carries `"sevenths": true` only with the switch on.
  func checkGenerateSevenths() {
    print("  -- Add sevenths")
    let defaults = MemoryDefaults()
    let (first, firstShell) = generateState(defaults: defaults)
    let firstBase = firstShell.sent.count
    check(!first.generateSevenths, "switch 1: a state made on empty defaults reads Add sevenths off")
    var published: [Bool] = []
    let subscription = first.$generateSevenths.dropFirst().sink { published.append($0) }
    defer { subscription.cancel() }
    first.setGenerateSevenths(true)
    check(first.generateSevenths && published == [true],
          "switch 2: setGenerateSevenths(true) publishes on once (published \(published))")
    check(defaults.object(forKey: GenerateSevenths.storageKey) as? Bool == true,
          "switch 2: it is stored as true under \(GenerateSevenths.storageKey)")
    first.setGenerateSevenths(true)
    check(first.generateSevenths && published == [true],
          "switch 2: setGenerateSevenths(true) again publishes nothing (published \(published))")
    check(firstShell.sent.count == firstBase,
          "switch 2: setting it twice sent no message (\(Self.describe(Array(firstShell.sent.dropFirst(firstBase)))))")

    // 3, 4. A second editor on the same defaults; its change reaches the first through the observer. `MemoryDefaults`
    // posts nothing, so the check posts what a real `UserDefaults` posts after a write.
    let (second, secondShell) = generateState(defaults: defaults)
    let secondBase = secondShell.sent.count
    check(second.generateSevenths, "switch 3: a second state made on the same defaults reads on")
    second.setGenerateSevenths(false)
    check(first.generateSevenths && defaults.object(forKey: GenerateSevenths.storageKey) as? Bool == false,
          "switch 4: the second state's change is stored; the first still reads on before any notification")
    NotificationCenter.default.post(name: UserDefaults.didChangeNotification, object: defaults)
    NotificationCenter.default.post(name: UserDefaults.didChangeNotification, object: defaults)
    drainMainQueue("the defaults observer")
    check(!first.generateSevenths && published == [true, false],
          "switch 4: the change reaches the first state through its observer, published once for two notifications "
            + "(published \(published))")
    // The first state's own store now disagrees with it (written without a notification): a notification from
    // another defaults object must not make it re-read; one from its own store must.
    defaults.set(true, forKey: GenerateSevenths.storageKey)
    NotificationCenter.default.post(name: UserDefaults.didChangeNotification, object: MemoryDefaults())
    drainMainQueue("the defaults observer")
    check(!first.generateSevenths && published == [true, false],
          "switch 4: with its store now on, another defaults object's notification is ignored (published \(published))")
    NotificationCenter.default.post(name: UserDefaults.didChangeNotification, object: defaults)
    drainMainQueue("the defaults observer")
    check(first.generateSevenths && published == [true, false, true],
          "switch 4: its own store's notification makes it re-read on (published \(published))")
    check(firstShell.sent.count == firstBase && secondShell.sent.count == secondBase,
          "switch 4: neither state sent any message (\(firstShell.sent.count - firstBase) and "
            + "\(secondShell.sent.count - secondBase))")

    // 5. Entries drawn before the switch flipped, either way: Riff's and Roots' one entry each.
    for drawnOn in [false, true] {
      first.setGenerateSevenths(drawnOn)
      let drawn = drawnEntries(first, trackId: 1, pattern: .bass(.riff))
        + drawnEntries(first, trackId: 1, pattern: .bass(.roots))
      let before = refusedTakes(first)
      first.setGenerateSevenths(!drawnOn)
      let sent = messages(firstShell) { for entry in drawn { first.generate(entry) } }
      check(drawn.count == 2 && drawn.allSatisfy { $0.sevenths == drawnOn } && sent.isEmpty
              && refusedTakes(first) == before,
            "switch 5: Riff and Roots drawn with the switch \(drawnOn ? "on" : "off") send no message "
              + "once it is \(drawnOn ? "off" : "on") (\(Self.describe(sent)))")
    }

    // 6. The command with the switch on and off: each clicked pattern, and Roots; nothing refused, so variation 0.
    for on in [true, false] {
      let (state, shell) = generateState(defaults: MemoryDefaults())
      state.setGenerateSevenths(on)
      let word = on ? "on" : "off"
      for (pattern, trackId) in Self.clickedPatterns + [(pattern: GeneratePattern.bass(.roots), trackId: 1)] {
        let lineage = state.clipboardToken
        let entry = drawnEntries(state, trackId: trackId, pattern: pattern).first
        let sent = messages(shell) { if let entry { state.generate(entry) } }
        check(Self.isOnly(sent, Self.expectedGenerate(pattern, trackId: trackId, take: 0, sevenths: on,
                                                      lineage: lineage))
                && refusedTakes(state).isEmpty,
              "switch 6: with the switch \(word), \(pattern.title) sends one message, variation 0 "
                + (on ? "with \"sevenths\": true" : "and no sevenths key") + ", and stores no refused take ("
                + "\(Self.describe(sent)))")
      }
    }
  }

  /// A lineage change (a host state load, `lineageChanged`) forgets every track's refused takes and leaves the Add
  /// sevenths switch and its stored value, also after the loaded document's snapshot.
  func checkGenerateLineageReset() {
    print("  -- lineage change")
    let defaults = MemoryDefaults()
    let (state, shell) = generateState(defaults: defaults)
    seedRefusedTakes(state)
    state.setGenerateSevenths(true)
    let base = shell.sent.count
    let seeded = refusedTakes(state)
    check(seeded.count == 9, "lineage: every refused take was seeded (\(seeded.count) of 9)")
    state.clipboardToken = "doc-2"
    check(refusedTakes(state).isEmpty, "lineage: another lineage forgets the nine refused takes")
    check(state.generateSevenths && defaults.object(forKey: GenerateSevenths.storageKey) as? Bool == true,
          "lineage: Add sevenths stays on, and stored")
    state.applySnapshot(json: generateSnapshot())
    check(refusedTakes(state).isEmpty && state.generateSevenths,
          "lineage: after the loaded document's snapshot no refused take is back and the switch is still on")
    check(shell.sent.count == base,
          "lineage: no message was sent (\(Self.describe(Array(shell.sent.dropFirst(base)))))")
  }
}

// MARK: - A click of each kind (generate takes plan Task 7)

extension Harness {
  /// Track `trackId`'s entry of `pattern` (not "again") in the first group (the selection's) of the menu drawn now.
  func patternEntry(_ state: ChordLabState, _ trackId: Int, _ pattern: GeneratePattern) -> GenerateEntry? {
    drawnEntries(state, trackId: trackId, pattern: pattern).first { $0.kind == .pattern }
  }

  /// The "again" entry of the first group of track `trackId`'s menu drawn now; nil when the group has none.
  func againEntry(_ state: ChordLabState, _ trackId: Int) -> GenerateEntry? {
    generateMenu(state, trackId: trackId)?.groups.first?.again
  }

  /// Whether the roll's toggle of `entry` is on: the binding the menu's `Toggle` draws (`RollToolbar.generateToggle`
  /// with the roll's own actions); nil for no entry.
  func toggleIsOn(_ state: ChordLabState, _ entry: GenerateEntry?) -> Bool? {
    guard let entry else { return nil }
    let actions = RollToolbarActions.roll(of: state, trackId: entry.trackId)
    return RollToolbar.generateToggle(entry, choose: actions.generate).wrappedValue
  }

  /// The menu titles of the first group's entries whose toggle is on, in menu order (the native checks the menu
  /// draws).
  func toggledTitles(_ state: ChordLabState, _ trackId: Int) -> [String] {
    (generateMenu(state, trackId: trackId)?.groups.first?.entries ?? [])
      .filter { $0.kind == .pattern && toggleIsOn(state, $0) == true }.map(\.menuTitle)
  }

  /// Per group of track `trackId`'s menu drawn now, each family section's submenu title as the roll draws it
  /// (`RollToolbar.generateFamilyTitle`; nil where the menu is flat and draws no submenu).
  func familyTitles(_ state: ChordLabState, _ trackId: Int) -> [[String?]] {
    guard let menu = generateMenu(state, trackId: trackId) else { return [] }
    return menu.groups.map { group in
      group.sections.map { RollToolbar.generateFamilyTitle($0, nests: menu.nestsFamilies) }
    }
  }

  /// `familyTitles` on one line for a check's message: groups in brackets, "no submenu" for nil.
  func describeFamilyTitles(_ state: ChordLabState, _ trackId: Int) -> String {
    familyTitles(state, trackId).map { "[" + $0.map { $0.map { "\"\($0)\"" } ?? "no submenu" }
      .joined(separator: ", ") + "]" }.joined(separator: " ")
  }

  /// The submenu titles of the first group's first section (the lead section on a Lead or Other track: the Arpeggio
  /// submenu) as the roll draws them (`RollToolbar.generateSubmenuTitle`).
  func submenuTitles(_ state: ChordLabState, _ trackId: Int) -> [String] {
    generateMenu(state, trackId: trackId)?.groups.first?.sections.first?.items
      .compactMap(RollToolbar.generateSubmenuTitle) ?? []
  }

  /// Clicks `entry` as the roll's menu item does: a pattern or Recent takes entry flips its toggle
  /// (`RollToolbar.generateToggle` with the roll's actions, as AppKit sets a menu `Toggle` to the opposite of its
  /// check), "again", "Back to" and the Fill entries call the roll's generate action as their `Button` does; then
  /// checks the click sent exactly one message, the whole generate command of the entry's pattern for the selection
  /// (for a Fill entry `"fill": true` and no scope) with variation `take` and the lineage the menu was drawn for.
  func clickGenerate(_ state: ChordLabState, _ shell: ShellStub, _ entry: GenerateEntry?, sends take: Int,
                     _ what: String) {
    guard let entry else {
      check(false, "\(what): the menu holds the entry")
      return
    }
    let lineage = state.clipboardToken
    let actions = RollToolbarActions.roll(of: state, trackId: entry.trackId)
    let sent = messages(shell) {
      switch entry.kind {
      case .pattern, .recent:
        let toggle = RollToolbar.generateToggle(entry, choose: actions.generate)
        toggle.wrappedValue = !toggle.wrappedValue
      case .again, .previous, .fill, .fillAsBefore:
        actions.generate(entry)
      }
    }
    check(Self.isOnly(sent, Self.expectedGenerate(entry.pattern, trackId: entry.trackId, take: take, sevenths: false,
                                                  lineage: lineage, fill: Self.isFill(entry))),
          "\(what): one message, the command with variation \(take) (\(Self.describe(sent)))")
  }

  /// The toolbar's menu content as native items, built offscreen with the roll's own actions.
  func nativeGenerateMenu(_ state: ChordLabState, _ trackId: Int) -> NSMenu? {
    guard let generate = generateMenu(state, trackId: trackId) else { return nil }
    let menu = NSHostingMenu(rootView: RollToolbar.generateMenuItems(
      generate, actions: .roll(of: state, trackId: trackId)))
    menu.update()
    return menu
  }

  /// The titles of `menu`'s top-level items, none for a missing menu.
  func menuTitles(_ menu: NSMenu?) -> [String] { menu?.items.map(\.title) ?? [] }

  /// The unmarked top-level "Recent takes" submenus in scope order (generate takes design K15).
  func recentMenus(_ menu: NSMenu?) -> [NSMenu] {
    (menu?.items ?? []).filter { $0.title == "Recent takes" && $0.state == .off }.compactMap(\.submenu)
  }

  /// Invokes the native item for the first scope by title and checks the whole command, including the wire take;
  /// `fill` for an item of the Fill submenu (`"fill": true`, no scope).
  func clickGenerateItem(_ menu: NSMenu?, title: String, state: ChordLabState, shell: ShellStub,
                         pattern: GeneratePattern, trackId: Int, sends take: Int, fill: Bool = false, _ what: String) {
    guard let menu, let index = menu.items.firstIndex(where: { $0.title == title }) else {
      check(false, "\(what): the menu draws \"\(title)\"")
      return
    }
    let lineage = state.clipboardToken
    let sent = messages(shell) { menu.performActionForItem(at: index) }
    let expected = Self.expectedGenerate(pattern, trackId: trackId, take: take, sevenths: false, lineage: lineage,
                                         fill: fill)
    check(Self.isOnly(sent, expected), "\(what): one command with variation \(take) (\(Self.describe(sent)))")
  }

  /// After three applied Riff takes, Back to and the pattern entry step back and forward (generate takes design
  /// K14). Recent takes moves the rewritten take to the front, recalls an older take and rewrites the checked take
  /// (generate takes design K15). A refused Back to leaves the menu and the next snapshot's history alone.
  func checkGenerateGoingBack(_ state: ChordLabState, _ shell: ShellStub, box: GenerateAnswerBox) {
    let riff = GeneratePattern.bass(.riff)
    let initial = nativeGenerateMenu(state, 1)
    let recent = recentMenus(initial).first
    let titles = ["Riff · take 3", "Riff · take 2", "Riff · take 1"]
    check(recent?.items.map(\.title) == titles && recent?.items.map(\.state) == [.on, .off, .off],
          "recent: after three Riff writes the menu lists takes 3, 2, 1, with only take 3 checked")

    let back = "Back to Riff take 2"
    let before = generateMenu(state, trackId: 1)?.groups.map(\.entries)
    let errors = state.errorSerial
    box.answer = .error
    clickGenerateItem(initial, title: back, state: state, shell: shell, pattern: riff, trackId: 1, sends: 1,
                      "back: the refused Back to Riff take 2 sends take 1")
    check(state.errorSerial == errors + 1 && before != nil
            && generateMenu(state, trackId: 1)?.groups.map(\.entries) == before,
          "back: a refused Back to leaves every entry's sent take unchanged in both scopes")
    // A refusal sends only an error. Read the next snapshot too, so an accidental push in the stub cannot hide.
    state.applySnapshot(json: generateSnapshot(box.document))
    let afterRefusal = nativeGenerateMenu(state, 1)
    check(recentMenus(afterRefusal).first?.items.map(\.title) == titles,
          "recent: the menu drawn from the snapshot after a refused Back to still lists the same Recent takes in the "
            + "same order")

    box.answer = .snapshot
    clickGenerateItem(afterRefusal, title: back, state: state, shell: shell, pattern: riff, trackId: 1, sends: 1,
                      "back: Back to Riff take 2 sends take 1")
    let afterBack = nativeGenerateMenu(state, 1)
    let riffTakeTwo = "Riff · take 2 of 64"
    check(afterBack?.items.first(where: { $0.title == riffTakeTwo })?.state == .on,
          "back: the Riff pattern row is checked at Riff · take 2 of 64")
    let moved = recentMenus(afterBack).first
    check(moved?.items.map(\.title) == ["Riff · take 2", "Riff · take 3", "Riff · take 1"]
            && moved?.items.map(\.state) == [.on, .off, .off],
          "recent: Back to moves Riff take 2 to the front, checked, with the other takes in order")
    clickGenerateItem(moved, title: "Riff · take 2", state: state, shell: shell, pattern: riff, trackId: 1,
                      sends: 1, "recent: clicking the checked Riff take 2 rewrites its current take")

    let afterRewrite = nativeGenerateMenu(state, 1)
    let recall = recentMenus(afterRewrite).first
    check(recall?.items.first(where: { $0.title == "Riff · take 3" })?.state == .off,
          "recent: Riff take 3 is unchecked while take 2 is current")
    clickGenerateItem(recall, title: "Riff · take 3", state: state, shell: shell, pattern: riff, trackId: 1,
                      sends: 2, "recent: clicking the unchecked Riff take 3 recalls it")

    let afterRecall = nativeGenerateMenu(state, 1)
    clickGenerateItem(afterRecall, title: back, state: state, shell: shell, pattern: riff, trackId: 1, sends: 1,
                      "back: after the recall, Back to steps back to Riff take 2")
    clickGenerateItem(nativeGenerateMenu(state, 1), title: riffTakeTwo, state: state, shell: shell, pattern: riff,
                      trackId: 1, sends: 2, "back: clicking the checked Riff pattern steps forward to take 3")
  }

  /// Back to wraps from the first Roots take to the eighth (generate takes design K14).
  func checkGeneratePreviousWrap() {
    print("  -- Back to wraps from the first take")
    let (state, shell) = generateState()
    let roots = GeneratePattern.bass(.roots)
    clickGenerate(state, shell, patternEntry(state, 1, roots), sends: 0, "wrap: write the first Roots take")
    clickGenerateItem(nativeGenerateMenu(state, 1), title: "Back to Roots take 8", state: state, shell: shell,
                      pattern: roots, trackId: 1, sends: 7, "wrap: Back to Roots take 8 sends variation 7")
  }

  /// The two scope groups draw one unmarked submenu each (generate takes design K15), even when the most recent
  /// family differs from the first family section. Changing the role filters the list in both groups.
  func checkGenerateRecentScopes() {
    print("  -- Recent takes in both scopes")
    let box = GenerateAnswerBox()
    let (state, shell) = generateState(box: box)
    let lead = GeneratePattern.lead(.stepwise), bass = GeneratePattern.bass(.riff)
    let empty = nativeGenerateMenu(state, 3)
    let emptyTitles = menuTitles(empty)
    check(state.snapshot?.track(id: 3)?.recent == nil && emptyTitles.contains("Add sevenths")
            && emptyTitles.contains("Replace notes in the 2 selected chords")
            && !emptyTitles.contains("Recent takes"),
          "recent: an empty history is absent from the snapshot and draws no Recent takes submenu")
    clickGenerate(state, shell, patternEntry(state, 3, lead), sends: 0, "recent: write Stepwise on the Other track")
    state.applySnapshot(json: generateSnapshot(box.document, otherRole: .bass))
    let bassTitles = menuTitles(nativeGenerateMenu(state, 3))
    check(bassTitles.contains("Add sevenths") && bassTitles.contains("Replace notes in the 2 selected chords")
            && !bassTitles.contains("Recent takes"),
          "recent: a role change to Bass hides the submenu when every recent take is Lead")

    state.applySnapshot(json: generateSnapshot(box.document))
    clickGenerate(state, shell, patternEntry(state, 3, bass), sends: 0, "recent: write Riff on the Other track")
    let other = nativeGenerateMenu(state, 3)
    let scopeAndHistory = (other?.items ?? []).map(\.title).filter {
      $0.hasPrefix("Replace notes") || $0.hasPrefix("Bass line") || $0.hasPrefix("Lead line")
        || $0.hasPrefix("Write Riff") || $0.hasPrefix("Back to") || $0.hasPrefix("Recent takes")
    }
    let history = ["Lead line", "Bass line  ✓", "Write Riff take 1 again", "Back to Riff take 64", "Recent takes"]
    check(scopeAndHistory == ["Replace notes in the 2 selected chords"] + history
            + ["Replace notes in all 4 chords"] + history,
          "recent: each scope group draws the family submenus, again, Back to and one Recent takes submenu in order")
    let mixedTakes = ["Riff · take 1", "Stepwise"]
    check(recentMenus(other).map { $0.items.map(\.title) } == [mixedTakes, mixedTakes],
          "recent: both Other groups show Bass and Lead takes in newest-first order")

    state.applySnapshot(json: generateSnapshot(box.document, otherRole: .bass))
    let bassMenus = recentMenus(nativeGenerateMenu(state, 3))
    check(bassMenus.map { $0.items.map(\.title) } == [["Riff · take 1"], ["Riff · take 1"]],
          "recent: both groups on the same track changed to Bass show only the Bass take")
  }

  /// Recent takes evicts the oldest entry after the ninth distinct applied write (generate takes design K15).
  func checkGenerateRecentCapacity() {
    print("  -- Recent takes capacity")
    let (state, shell) = generateState()
    let riff = GeneratePattern.bass(.riff)
    for take in 0..<9 {
      clickGenerate(state, shell, patternEntry(state, 1, riff), sends: take,
                    "recent capacity: Riff click \(take + 1)")
    }
    let expected = (2...9).reversed().map { "Riff · take \($0)" }
    check(recentMenus(nativeGenerateMenu(state, 1)).first?.items.map(\.title) == expected,
          "recent capacity: after nine distinct writes the eight newest takes remain and the oldest is gone")
  }

  /// Click every kind of entry against a stub with each track's record, takes and recent takes. Stepwise keeps its
  /// only take. Riff counts up and then steps back and recalls earlier takes (generate takes design K14 and K15).
  /// "Again" writes the ticked take. Ordinary pattern clicks reuse stored takes or advance past a refusal.
  /// Refusing "again" preserves the refused take, while applying it clears that take. Every click checks all it sent.
  func checkGenerateClicks() {
    print("  -- a click of each kind")
    let box = GenerateAnswerBox()
    let (state, shell) = generateState(box: box)
    let stepwise = GeneratePattern.lead(.stepwise), riff = GeneratePattern.bass(.riff)

    // 1. Stepwise on Lead (2), the first click: take 0; the next menu ticks it, with no number (one take).
    let first = patternEntry(state, 2, stepwise)
    check(first?.isTicked == false && toggleIsOn(state, first) == false && first?.menuTitle == "Stepwise"
            && againEntry(state, 2) == nil,
          "clicks 1: before any generate Stepwise is unticked, its toggle off, titled \"Stepwise\", and no again")
    clickGenerate(state, shell, first, sends: 0, "clicks 1: the first click on Stepwise (unticked, its toggle set on)")
    let ticked = patternEntry(state, 2, stepwise)
    check(ticked?.isTicked == true && ticked?.menuTitle == "Stepwise" && toggledTitles(state, 2) == ["Stepwise"],
          "clicks 1: the next menu ticks Stepwise, its toggle the only one on, with no number: "
            + "\"\(ticked?.menuTitle ?? "none")\"")
    check(ticked?.accessibilityLabel == "Stepwise, wrote the current notes"
            && againEntry(state, 2)?.menuTitle == "Write Stepwise again",
          "clicks 1: VoiceOver reads \"Stepwise, wrote the current notes\" and the group offers \"Write Stepwise "
            + "again\" (\(againEntry(state, 2)?.menuTitle ?? "none"))")

    // 2. The ticked Stepwise again (its toggle set off): its last take (none: 0) + 1, which the engine reduces to
    // Stepwise's only take.
    clickGenerate(state, shell, ticked, sends: 1,
                  "clicks 2: the ticked Stepwise (its toggle set off) sends its last take 0 + 1")
    let second = patternEntry(state, 2, stepwise)
    check(second?.isTicked == true && second?.menuTitle == "Stepwise" && second?.take == 1,
          "clicks 2: the engine reduced 1 to take 0 of 1: the menu still reads \"Stepwise\" "
            + "(\(second?.menuTitle ?? "none")), ticked, and sends 1 again")

    // 3. Riff on Bass (1), three clicks: 0, 1, 2 (each the last take + 1 once ticked), the title counting up.
    for take in 0..<3 {
      clickGenerate(state, shell, patternEntry(state, 1, riff), sends: take,
                    "clicks 3: Riff click \(take + 1) (\(take == 0 ? "unticked" : "ticked"))")
      let after = patternEntry(state, 1, riff)
      check(after?.isTicked == true && after?.menuTitle == "Riff · take \(take + 1) of 64",
            "clicks 3: after click \(take + 1) the title reads \"Riff · take \(take + 1) of 64\" "
              + "(\(after?.menuTitle ?? "none"))")
    }

    checkGenerateGoingBack(state, shell, box: box)

    // 4. "Again" sends the ticked take, 2, and the tick and the takes stay.
    let againRiff = againEntry(state, 1)
    check(againRiff?.menuTitle == "Write Riff take 3 again",
          "clicks 4: the group offers \"Write Riff take 3 again\" (\(againRiff?.menuTitle ?? "none"))")
    clickGenerate(state, shell, againRiff, sends: 2, "clicks 4: again sends the ticked take, 2")
    let afterAgain = patternEntry(state, 1, riff)
    check(afterAgain?.menuTitle == "Riff · take 3 of 64" && afterAgain?.take == 3,
          "clicks 4: after again Riff still reads take 3 of 64 and sends 3 (\(afterAgain?.take ?? -1))")

    // 5. Another pattern sends its stored take: Roots none (0); then Riff, no longer ticked, its stored 2.
    clickGenerate(state, shell, patternEntry(state, 1, .bass(.roots)), sends: 0,
                  "clicks 5: Roots, unticked, sends its stored take (none: 0)")
    let riffNow = patternEntry(state, 1, riff)
    check(toggledTitles(state, 1) == ["Roots · take 1 of 8"] && riffNow?.isTicked == false && riffNow?.menuTitle == "Riff"
            && riffNow?.take == 2,
          "clicks 5: Roots is ticked now; Riff, unticked and titled \"Riff\", offers its stored take 2 "
            + "(\(riffNow?.take ?? -1))")
    // A second Roots click sends 1 (its last take 0 + 1) and the title counts up, of 8.
    clickGenerate(state, shell, patternEntry(state, 1, .bass(.roots)), sends: 1,
                  "clicks 5: the ticked Roots sends its last take 0 + 1")
    check(patternEntry(state, 1, .bass(.roots))?.menuTitle == "Roots · take 2 of 8"
            && againEntry(state, 1)?.menuTitle == "Write Roots take 2 again",
          "clicks 5: the title reads \"Roots · take 2 of 8\" and the group offers \"Write Roots take 2 again\" "
            + "(\(patternEntry(state, 1, .bass(.roots))?.menuTitle ?? "none"), \(againEntry(state, 1)?.menuTitle ?? "none"))")
    clickGenerate(state, shell, patternEntry(state, 1, riff), sends: 2, "clicks 5: Riff, unticked, sends its stored take 2")
    check(patternEntry(state, 1, riff)?.menuTitle == "Riff · take 3 of 64",
          "clicks 5: Riff is ticked again, at take 3 of 64")

    // 6. A refusal keeps the menu's tick; the next click on the pattern sends the refused take + 1.
    box.answer = .error
    clickGenerate(state, shell, patternEntry(state, 1, riff), sends: 3, "clicks 6: the ticked Riff sends 3, refused")
    let refused = patternEntry(state, 1, riff)
    check(refused?.isTicked == true && refused?.menuTitle == "Riff · take 3 of 64"
            && state.rolls.states[1].refusedTakes[riff] == 3,
          "clicks 6: after the refusal the menu keeps the tick on \"Riff · take 3 of 64\" "
            + "(\(refused?.menuTitle ?? "none")) and the editor remembers take 3")
    clickGenerate(state, shell, refused, sends: 4,
                  "clicks 6: the next click on Riff sends the refused take 3 + 1, refused")
    box.answer = .snapshot
    clickGenerate(state, shell, patternEntry(state, 1, riff), sends: 5,
                  "clicks 6: the next click sends the refused take 4 + 1, applied")
    let applied = patternEntry(state, 1, riff)
    check(applied?.menuTitle == "Riff · take 6 of 64" && state.rolls.states[1].refusedTakes[riff] == nil,
          "clicks 6: applied, the title reads \"Riff · take 6 of 64\" (\(applied?.menuTitle ?? "none")) and the "
            + "refused take is forgotten")

    // 7. A refused "again" neither stores nor clears a refused take; an applied one clears it. Riff is recorded at
    // take 5 (of 64) and its last take is 5: its ordinary click sends 6, "again" sends 5.
    box.answer = .error
    clickGenerate(state, shell, patternEntry(state, 1, riff), sends: 6, "clicks 7: the ticked Riff sends 6, refused")
    check(state.rolls.states[1].refusedTakes == [riff: 6] && patternEntry(state, 1, riff)?.take == 7,
          "clicks 7: the editor remembers take 6 and Riff's next click sends 7 "
            + "(\(patternEntry(state, 1, riff)?.take ?? -1))")
    let againSix = againEntry(state, 1)
    clickGenerate(state, shell, againSix, sends: 5,
                  "clicks 7: \"\(againSix?.menuTitle ?? "again")\" sends the recorded take 5, refused")
    check(state.rolls.states[1].refusedTakes == [riff: 6] && patternEntry(state, 1, riff)?.take == 7
            && againEntry(state, 1)?.take == 5,
          "clicks 7: the refused again neither stored nor cleared a take: refused still 6, Riff still sends 7, "
            + "again still 5 (Riff \(patternEntry(state, 1, riff)?.take ?? -1))")
    box.answer = .snapshot
    clickGenerate(state, shell, againEntry(state, 1), sends: 5, "clicks 7: again sends the recorded take 5, applied")
    check(state.rolls.states[1].refusedTakes.isEmpty && patternEntry(state, 1, riff)?.take == 6
            && patternEntry(state, 1, riff)?.menuTitle == "Riff · take 6 of 64",
          "clicks 7: the applied again cleared the refused take: Riff, still take 6 of 64, sends its last take 5 + 1 "
            + "(\(patternEntry(state, 1, riff)?.take ?? -1))")
    clickGenerate(state, shell, patternEntry(state, 1, riff), sends: 6,
                  "clicks 7: the next ordinary Riff click sends 6")
  }

  /// A generate the engine accepts but whose result equals the current notes (plan clarification 8: a no-op that
  /// records nothing; the snapshot it answers with keeps the content revision) is not an applied generate (plan
  /// clarification 4): it neither stores nor clears a refused take, and the menu keeps its tick and title.
  func checkGenerateUnchanged() {
    print("  -- a generate that changed nothing")
    let box = GenerateAnswerBox()
    let (state, shell) = generateState(box: box)
    let riff = GeneratePattern.bass(.riff)
    // Riff on Bass (1) three times: recorded at take 2 of 64, its last take 2.
    for take in 0..<3 {
      clickGenerate(state, shell, patternEntry(state, 1, riff), sends: take, "unchanged 1: Riff click \(take + 1)")
    }
    box.answer = .error
    clickGenerate(state, shell, patternEntry(state, 1, riff), sends: 3, "unchanged 2: the ticked Riff sends 3, refused")
    check(state.rolls.states[1].refusedTakes == [riff: 3], "unchanged 2: the editor remembers take 3")
    check(state.lastError != nil, "unchanged 2: the refusal shows its error")
    box.answer = .unchanged
    let revision = state.snapshot?.revision
    let errors = state.errorSerial
    clickGenerate(state, shell, patternEntry(state, 1, riff), sends: 4,
                  "unchanged 3: Riff sends the refused take 3 + 1, answered by an unchanged snapshot")
    let after = patternEntry(state, 1, riff)
    // A snapshot did arrive: only `applySnapshot` clears the refusal's error, so without this the check would also pass
    // if the unchanged answer sent nothing at all.
    check(state.lastError == nil,
          "unchanged 3: the answer is a snapshot, which cleared the refusal's error (\(state.lastError ?? "none"))")
    check(state.snapshot?.revision == revision && revision != nil && state.errorSerial == errors,
          "unchanged 3: the answer kept the revision (\(revision.map(String.init) ?? "none") -> "
            + "\(state.snapshot?.revision.map(String.init) ?? "none")) and carried no error")
    let recent = recentMenus(nativeGenerateMenu(state, 1)).first
    check(recent?.items.map(\.title) == ["Riff · take 3", "Riff · take 2", "Riff · take 1"],
          "recent: an accepted no-op leaves the recent takes unchanged")
    check(state.rolls.states[1].refusedTakes == [riff: 3] && after?.take == 4
            && after?.menuTitle == "Riff · take 3 of 64" && after?.isTicked == true,
          "unchanged 3: the refused take 3 is still remembered, Riff still sends 4 and still reads \"Riff · take 3 of "
            + "64\" (\(after?.menuTitle ?? "none"), sends \(after?.take ?? -1), refused "
            + "\(state.rolls.states[1].refusedTakes[riff] ?? -1))")
    clickGenerate(state, shell, after, sends: 4, "unchanged 4: the next click on Riff sends 4 again, unchanged")
    box.answer = .snapshot
    clickGenerate(state, shell, patternEntry(state, 1, riff), sends: 4, "unchanged 5: Riff sends 4, applied")
    check(state.rolls.states[1].refusedTakes.isEmpty
            && patternEntry(state, 1, riff)?.menuTitle == "Riff · take 5 of 64",
          "unchanged 5: the applied generate forgot the refused take; Riff reads take 5 of 64 "
            + "(\(patternEntry(state, 1, riff)?.menuTitle ?? "none"))")
  }

  /// An answer from another document (a host state load during the send): the menu shows that document's own tick and
  /// takes, from the replacement snapshot, and the editor forgets every refused take.
  func checkGenerateOtherDocument() {
    print("  -- an answer from another document")
    let box = GenerateAnswerBox()
    let (state, shell) = generateState(box: box)
    clickGenerate(state, shell, patternEntry(state, 1, .bass(.riff)), sends: 0, "lineage 1: Riff on Bass in doc-1")
    clickGenerate(state, shell, patternEntry(state, 2, .lead(.stepwise)), sends: 0,
                  "lineage 1: Stepwise on Lead in doc-1")
    seedRefusedTakes(state)
    box.answer = .otherLineage
    clickGenerate(state, shell, patternEntry(state, 2, .lead(.stepwise)), sends: 1,
                  "lineage 2: the ticked Stepwise, answered by doc-2's token and snapshot")
    check(state.clipboardToken == "doc-2" && refusedTakes(state).isEmpty,
          "lineage 2: the answer came from doc-2 and the editor forgot every refused take "
            + "(\(refusedTakes(state).count) left)")
    let motif = patternEntry(state, 2, .lead(.motif))
    check(toggledTitles(state, 2) == ["Motif · take 8 of 64"] && motif?.take == 8,
          "lineage 3: Lead shows doc-2's own tick, \"Motif · take 8 of 64\", sending 8 (ticked "
            + "\(toggledTitles(state, 2)), sends \(motif?.take ?? -1))")
    check(patternEntry(state, 2, .lead(.pentatonicRiff))?.take == 3
            && patternEntry(state, 2, .lead(.stepwise))?.isTicked == false
            && againEntry(state, 2)?.menuTitle == "Write Motif take 8 again" && againEntry(state, 2)?.take == 7,
          "lineage 3: doc-2's takes: Pentatonic riff sends 3, Stepwise is unticked, again writes Motif's take 7")
    let riff = patternEntry(state, 1, .bass(.riff))
    check(riff?.isTicked == false && riff?.take == 0 && againEntry(state, 1) == nil,
          "lineage 3: Bass has no record or take in doc-2: Riff unticked, sending 0, and no again")
  }

  /// The trailing check mark on submenus (plan clarification 6) as the roll draws their titles: the Arpeggio submenu
  /// after a ticked arpeggio, a nested "Lead line" or "Bass line" on the Other track in both groups, and never on the
  /// flat menu of a one-family track, whose section draws no submenu.
  func checkGenerateMenuMarks() {
    print("  -- the marks on submenus")
    let (state, shell) = generateState()

    // 1. Lead (2): the Arpeggio submenu.
    check(submenuTitles(state, 2) == ["Arpeggio"],
          "marks 1: before any generate the Arpeggio submenu reads \"Arpeggio\" (\(submenuTitles(state, 2)))")
    clickGenerate(state, shell, patternEntry(state, 2, .lead(.arpeggioDown)), sends: 0,
                  "marks 1: Down in the Arpeggio submenu")
    check(submenuTitles(state, 2) == ["Arpeggio  ✓"],
          "marks 1: after a ticked arpeggio the submenu reads \"Arpeggio  ✓\" (\(submenuTitles(state, 2)))")
    check(toggledTitles(state, 2) == ["Down"]
            && patternEntry(state, 2, .lead(.arpeggioDown))?.accessibilityLabel == "Down, wrote the current notes"
            && againEntry(state, 2)?.menuTitle == "Write Arpeggio, down, again",
          "marks 1: inside it Down's toggle is the only one on, read as \"Down, wrote the current notes\"; again reads "
            + "\"Write Arpeggio, down, again\" (\(againEntry(state, 2)?.menuTitle ?? "none"))")
    clickGenerate(state, shell, patternEntry(state, 2, .lead(.stepwise)), sends: 0,
                  "marks 1: Stepwise takes the tick out of the submenu")
    check(submenuTitles(state, 2) == ["Arpeggio"],
          "marks 1: the submenu reads \"Arpeggio\" again (\(submenuTitles(state, 2)))")

    // 2. Other (3): the families nest; the one holding the tick carries the mark, in both groups.
    check(familyTitles(state, 3) == [["Lead line", "Bass line"], ["Lead line", "Bass line"]],
          "marks 2: before any generate the Other track's submenus read Lead line, Bass line "
            + "(\(describeFamilyTitles(state, 3)))")
    clickGenerate(state, shell, patternEntry(state, 3, .bass(.riff)), sends: 0, "marks 2: Riff in the Bass line")
    check(familyTitles(state, 3) == [["Lead line", "Bass line  ✓"], ["Lead line", "Bass line  ✓"]],
          "marks 2: after a bass pattern \"Bass line  ✓\" in both groups (\(describeFamilyTitles(state, 3)))")
    clickGenerate(state, shell, patternEntry(state, 3, .lead(.arpeggioDown)), sends: 0,
                  "marks 2: Down in the Lead line's Arpeggio submenu")
    check(familyTitles(state, 3) == [["Lead line  ✓", "Bass line"], ["Lead line  ✓", "Bass line"]]
            && submenuTitles(state, 3) == ["Arpeggio  ✓"],
          "marks 2: after a lead arpeggio \"Lead line  ✓\" in both groups and \"Arpeggio  ✓\" inside it "
            + "(\(describeFamilyTitles(state, 3)), \(submenuTitles(state, 3)))")

    // 3. Bass (1), flat: the section holds the tick but draws no submenu, so no title carries it.
    clickGenerate(state, shell, patternEntry(state, 1, .bass(.riff)), sends: 0, "marks 3: Riff on the Bass track")
    let bass = generateMenu(state, trackId: 1)
    check(bass?.nestsFamilies == false && bass?.groups.allSatisfy({ $0.sections.first?.isTicked == true }) == true
            && familyTitles(state, 1) == [[nil], [nil]] && toggledTitles(state, 1) == ["Riff · take 1 of 64"],
          "marks 3: on the flat Bass menu the ticked section draws no submenu title "
            + "(\(describeFamilyTitles(state, 1))); Riff's own toggle carries the check (\(toggledTitles(state, 1)))")
  }
}

// MARK: - Fill the empty chords (fill the empty chords plan Task 6)

extension Harness {
  /// A track's `fill` as the engine writes it (fill the empty chords design F10): `chords` empty chords and, when
  /// given, the take `as` names.
  static func fillJSON(_ chords: Int, as written: GenerateDocument.Record? = nil) -> [String: Any] {
    var fill: [String: Any] = ["chords": chords]
    if let written { fill["as"] = written.json }
    return fill
  }

  /// The submenu of `menu`'s top-level item titled `title`; nil when it draws none.
  func submenu(_ menu: NSMenu?, _ title: String) -> NSMenu? {
    menu?.items.first { $0.title == title }?.submenu
  }

  /// The ten bass patterns' menu titles, in menu order.
  static var bassMenuTitles: [String] { GenerateOptions.bassPatterns.map(\.title) }

  /// `snapshot` (JSON) with one more active note on track `trackId`: what the engine's snapshot carries after a fill
  /// wrote that note.
  static func adding(noteId id: Int, pitch: Int, start: Int, length: Int, anchor: Int, trackId: Int,
                     to snapshot: Data) -> Data {
    guard var object = try? JSONSerialization.jsonObject(with: snapshot) as? [String: Any],
          var tracks = object["tracks"] as? [[String: Any]],
          let i = tracks.firstIndex(where: { ($0["id"] as? Int) == trackId }),
          var notes = tracks[i]["notes"] as? [String: [Any]] else { return snapshot }
    for (key, value) in [("id", id), ("pitch", pitch), ("start", start), ("length", length), ("velocity", 100),
                         ("anchor", anchor), ("offset", 0)] as [(String, Any)] {
      notes[key, default: []].append(value)
    }
    notes["active", default: []].append(true)
    tracks[i]["notes"] = notes
    object["tracks"] = tracks
    return (try? JSONSerialization.data(withJSONObject: object)) ?? snapshot
  }

  /// Bass (1) with `fill {chords 1, as riff take 2 of 64}`, built through `NSHostingMenu`: under Add sevenths (only a
  /// divider between) a "Fill the empty chord" submenu, holding "Riff, take 3, as before", a separator, then the ten
  /// bass rows, none checked; the Replace group follows as it does without Fill. No Fill on a track without `fill`.
  func checkGenerateFillMenu() {
    print("  -- the Fill submenu")
    let (state, _) = generateState()
    let plain = menuTitles(nativeGenerateMenu(state, 1))
    check(!plain.contains { $0.hasPrefix("Fill") }, "fill menu: without `fill` the menu draws no Fill item (\(plain))")
    let riff = GenerateDocument.Record(family: "bass", pattern: "riff", take: 2, takeCount: 64)
    state.applySnapshot(json: generateSnapshot(fill: [1: Self.fillJSON(1, as: riff)]))
    let native = nativeGenerateMenu(state, 1)
    let titles = menuTitles(native)
    let replaceTitle = "Replace notes in the 2 selected chords"
    guard let sevenths = titles.firstIndex(of: "Add sevenths"), let fill = titles.firstIndex(of: "Fill the empty chord"),
          let replace = titles.firstIndex(of: replaceTitle), let plainReplace = plain.firstIndex(of: replaceTitle),
          sevenths < fill, fill < replace else {
      check(false, "fill menu: Add sevenths, then \"Fill the empty chord\", then the Replace group (\(titles))")
      return
    }
    check(native?.items[(sevenths + 1)..<fill].allSatisfy(\.isSeparatorItem) == true,
          "fill menu: only a divider between Add sevenths and the Fill submenu (\(titles[(sevenths + 1)..<fill]))")
    let items = submenu(native, "Fill the empty chord")?.items ?? []
    check(items.map(\.title) == ["Riff, take 3, as before", ""] + Self.bassMenuTitles
            && items[1].isSeparatorItem && items.allSatisfy { $0.state == .off && $0.submenu == nil },
          "fill menu: inside it \"Riff, take 3, as before\", a separator, then the ten bass rows, none checked "
            + "(\(items.map { "\($0.title)\($0.state == .on ? " [on]" : "")" }))")
    check(Array(titles[replace...]) == Array(plain[plainReplace...]),
          "fill menu: the Replace group and everything after it are drawn as without Fill")
    check(!menuTitles(nativeGenerateMenu(state, 2)).contains { $0.hasPrefix("Fill") },
          "fill menu: Lead (2), which this snapshot gives no `fill`, draws no Fill item")
  }

  /// Bass (1), the record Riff take 3 (wire 2) after an undo, Riff's stored take 4 (wire 3), `fill {chords 1, as the
  /// record}`: three Riff actions that each send another take. The Fill submenu's Riff row sends its stored take, 3,
  /// with `"fill": true` and no scope, and refused remembers no take; the ticked Replace Riff row sends 4 with the
  /// selection's scope; "Riff, take 3, as before" sends 2, `"fill": true`; the stub answers with a snapshot without
  /// `fill` and one new note on chord 4: the next menu has no Fill item, and the roll, its viewport narrow with chord
  /// 4 outside it, scrolls to `revealedScroll` of that note alone.
  func checkGenerateFillClick() {
    print("  -- a Fill click")
    let box = GenerateAnswerBox()
    let (state, shell) = generateState(box: box)
    let riff = GenerateDocument.Record(family: "bass", pattern: "riff", take: 2, takeCount: 64)
    box.document = GenerateDocument(records: [1: riff], takes: [1: ["bass": ["riff": 3]]], recent: [1: [riff]],
                                    revision: 16)
    state.applySnapshot(json: generateSnapshot(box.document, fill: [1: Self.fillJSON(1, as: riff)]))
    var refuse = true
    let pitch = 28, start = 9 * 960   // chord 4 starts at beat 9
    shell.onCommand = { [weak state, unowned self] message in
      guard let state, Self.isGenerate(message) else { return }
      if refuse {
        state.applyError(json: Data(#"{"schema":1,"error":"a track holds at most 1024 notes"}"#.utf8))
        return
      }
      box.document.apply(message.json ?? [:])
      state.applySnapshot(json: Self.adding(noteId: 99, pitch: pitch, start: start, length: 960, anchor: 4, trackId: 1,
                                            to: generateSnapshot(box.document)))
    }
    let errors = state.errorSerial
    clickGenerateItem(submenu(nativeGenerateMenu(state, 1), "Fill the empty chord"), title: "Riff", state: state,
                      shell: shell, pattern: .bass(.riff), trackId: 1, sends: 3, fill: true,
                      "fill click: the Fill submenu's Riff row sends its stored take, 3")
    check(state.errorSerial == errors + 1 && refusedTakes(state).isEmpty,
          "fill click: the refused Fill row remembers no take (\(refusedTakes(state)))")
    clickGenerateItem(nativeGenerateMenu(state, 1), title: "Riff · take 3 of 64", state: state, shell: shell,
                      pattern: .bass(.riff), trackId: 1, sends: 4,
                      "fill click: the ticked Replace Riff row sends the next take, 4, over the selection")

    let viewport = CGSize(width: 300, height: 200)
    state.setRollViewport(trackId: 1, viewport)
    let before = state.rollState(trackId: 1)
    let chord4 = 9 * before.pxPerBeat
    check(chord4 < before.scroll.x || chord4 >= before.scroll.x + viewport.width,
          String(format: "fill click: chord 4 (x %.0f) starts outside the viewport (%.0f..<%.0f)", chord4,
                 before.scroll.x, before.scroll.x + viewport.width))
    refuse = false
    clickGenerateItem(submenu(nativeGenerateMenu(state, 1), "Fill the empty chord"), title: "Riff, take 3, as before",
                      state: state, shell: shell, pattern: .bass(.riff), trackId: 1, sends: 2, fill: true,
                      "fill click: \"Riff, take 3, as before\" sends Riff's take 3")
    check(generateMenu(state, trackId: 1)?.fill == nil
            && !menuTitles(nativeGenerateMenu(state, 1)).contains { $0.hasPrefix("Fill") },
          "fill click: the snapshot after the fill has no `fill`, and the next menu no Fill item")
    var expected = before
    if let timing = state.rollTiming {
      expected.reveal(RollNoteSpan(pitches: pitch...pitch, firstStart: start), viewport: viewport, timing: timing)
    }
    let after = state.rollState(trackId: 1).scroll
    check(after == expected.scroll && after != before.scroll,
          "fill click: the roll scrolled to the new note alone (\(before.scroll) -> \(after), expected "
            + "\(expected.scroll))")
  }

  /// An entry drawn for "Fill both empty chords" clicked after the snapshot says one chord is empty sends nothing,
  /// and so does one clicked after a lineage change; the entry of the menu drawn now sends.
  func checkGenerateFillStale() {
    print("  -- a stale Fill click")
    do {
      let (state, shell) = generateState()
      state.applySnapshot(json: generateSnapshot(fill: [1: Self.fillJSON(2)]))
      let drawn = generateMenu(state, trackId: 1)?.fill
      check(drawn?.title == "Fill both empty chords" && drawn?.asBefore == nil,
            "fill stale: the menu drawn for two empty chords reads \"Fill both empty chords\" (\(drawn?.title ?? "none"))")
      state.applySnapshot(json: generateSnapshot(fill: [1: Self.fillJSON(1)]))
      let sent = messages(shell) { if let entry = drawn?.entries.first { state.generate(entry) } }
      check(drawn?.entries.first != nil && sent.isEmpty,
            "fill stale: clicked after one chord is left, it sends nothing (\(Self.describe(sent)))")
      clickGenerate(state, shell, generateMenu(state, trackId: 1)?.fill?.entries.first, sends: 0,
                    "fill stale: the Roots row of the menu drawn now sends")
    }
    do {
      let (state, shell) = generateState()
      state.applySnapshot(json: generateSnapshot(fill: [1: Self.fillJSON(2)]))
      let drawn = generateMenu(state, trackId: 1)?.fill?.entries.first
      state.clipboardToken = "doc-2"
      state.applySnapshot(json: generateSnapshot(fill: [1: Self.fillJSON(2)]))
      let sent = messages(shell) { if let drawn { state.generate(drawn) } }
      check(drawn != nil && sent.isEmpty,
            "fill stale: clicked after another document was loaded, it sends nothing (\(Self.describe(sent)))")
    }
  }

  /// The Other track (3) with `fill {chords 3}`: its Fill submenu holds "Lead line" then "Bass line" (no "as before",
  /// no divider); Lead line the lead rows with the Arpeggio submenu of directions; Bass line the ten bass rows, then
  /// the Walking note last.
  func checkGenerateFillOther() {
    print("  -- Fill on the Other track")
    let (state, _) = generateState()
    state.applySnapshot(json: generateSnapshot(fill: [3: Self.fillJSON(3)]))
    let fill = submenu(nativeGenerateMenu(state, 3), "Fill the 3 empty chords")
    check(fill?.items.map(\.title) == ["Lead line", "Bass line"],
          "fill other: \"Fill the 3 empty chords\" holds Lead line then Bass line (\(fill?.items.map(\.title) ?? []))")
    let lead = submenu(fill, "Lead line")?.items.filter { !$0.isSeparatorItem }.map(\.title) ?? []
    let arpeggio = submenu(submenu(fill, "Lead line"), "Arpeggio")?.items.map(\.title) ?? []
    check(lead == ["Motif", "Pentatonic riff", "Held tone", "Keep a note", "Colour tone", "Guide tones", "Arpeggio",
                   "Stepwise", "Follow feel"] && arpeggio == ["Up", "Down", "Up and down", "Broken"],
          "fill other: Lead line holds the lead rows, the Arpeggio submenu its directions (\(lead), \(arpeggio))")
    let bass = submenu(fill, "Bass line")?.items.filter { !$0.isSeparatorItem }.map(\.title) ?? []
    check(bass == Self.bassMenuTitles + [GenerateOptions.walkingNote(loop: true)],
          "fill other: Bass line holds the ten bass rows, then the Walking note last (\(bass))")
  }
}
