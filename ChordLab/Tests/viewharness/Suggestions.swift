import AppKit
import SwiftUI

// MARK: - Presets that follow: the state (Task 9) and the popover's group (Task 10)

/// One editor state on a stub shell for the suggestion modes: the snapshot applied, nothing opened yet.
struct SuggestionRig {
  let state: ChordLabState
  let shell: ShellStub
  let defaults: MemoryDefaults
  let loads = PresetListLoads()
}

extension Scenario {
  /// The suggestion modes, one size each, no window size (the popover renders alone, the state modes render nothing).
  static let suggestions: [Scenario] = {
    let one = [ViewHarness.sizes[0]]
    let modes: [(String, @MainActor (Harness) -> Void)] = [
      ("suggestions-inline-answer", { $0.checkSuggestionsInlineAnswer() }),
      ("suggestions-message-isolation", { $0.checkSuggestionsMessageIsolation() }),
      ("suggestions-context-invalidation", { $0.checkSuggestionsContextInvalidation() }),
      ("suggestions-dedup-one-query", { $0.checkSuggestionsDedup() }),
      ("suggestions-follow-transition", { $0.checkSuggestionsFollowTransition() }),
      ("suggestions-editor-close", { $0.checkSuggestionsEditorClose() }),
      ("suggestions-failed-send", { $0.checkSuggestionsFailedSend() }),
      ("suggestions-replacement-send-fails", { $0.checkSuggestionsReplacementSendFails() }),
      ("suggestions-malformed-reply", { $0.checkSuggestionsMalformedReply() }),
      ("suggestions-stale-other-request", { $0.checkSuggestionsStaleOtherRequest() }),
      ("suggestions-silent-shell", { $0.checkSuggestionsSilentShell() }),
      ("suggestions-opening-state", { $0.checkSuggestionsOpeningState() }),
      ("suggestions-request-wraps", { $0.checkSuggestionsRequestWraps() }),
      ("suggestions-deferred-section-cannot-replace-newer-transport", { $0.checkSuggestionsDeferredSection() }),
      ("suggestions-section-gone-clears-opening", { $0.checkSuggestionsSectionGone() }),
      ("suggestions-old-section-dismissal-preserves-transport", { $0.checkSuggestionsOldSectionDismissal() }),
      ("presets-popover-suggestions", { $0.checkPresetsPopoverSuggestions() }),
      ("section-menu-suggestions", { $0.checkSectionMenuSuggestions() }),
      ("suggestions-old-transport-dismissal", { $0.checkSuggestionsOldTransportDismissal() }),
      ("suggestions-old-click-after-mode-round-trip", { $0.checkSuggestionsOldClickAfterModeRoundTrip() }),
      ("suggestions-old-click-after-loop-round-trip", { $0.checkSuggestionsOldClickAfterLoopRoundTrip() }),
      ("suggestions-click-after-replace-choice", { $0.checkSuggestionsClickAfterReplaceChoice() }),
      ("suggestions-open-in-replace-does-not-query", { $0.checkSuggestionsOpenInReplace() }),
      ("suggestions-return-to-add-queries-again", { $0.checkSuggestionsReturnToAdd() }),
      ("suggestions-loop-round-trip-before-redraw-repopulates", { $0.checkSuggestionsLoopRoundTripBeforeRedraw() }),
      ("suggestions-empty-result-no-requery", { $0.checkSuggestionsEmptyResult() }),
      ("suggestions-late-click-after-load", { $0.checkSuggestionsLateClickAfterLoad() }),
      ("suggestions-late-answer-during-load", { $0.checkSuggestionsLateAnswerDuringLoad() }),
      ("suggestions-refusal-keeps-rows", { $0.checkSuggestionsRefusalKeepsRows() }),
      ("suggestions-other-editor-replace", { $0.checkSuggestionsOtherEditorReplace() }),
    ]
    return modes.map { name, run in Scenario.custom(name: name, sizes: one) { h, _ in run(h) } }
  }()
}

extension Harness {
  // MARK: Rig

  /// A state on `snapshot` (the home progression: revision 10, Loop on, C Ionian, 4/4, Verse 1 and Chorus 2) whose
  /// stub shell answers a suggestion ask inside the send with `answer` (nil: silent).
  func suggestionRig(snapshot: Data? = nil, mode: PresetLoadMode = .append,
                     answer: (@MainActor (Harness, ChordLabState, ShellStub.Message) -> Data?)? = { h, state, message in
                       h.suggestionReply(to: message, state: state)
                     }) -> SuggestionRig {
    let defaults = MemoryDefaults()
    defaults.set(mode.rawValue, forKey: PresetLoadMode.storageKey)
    let shell = ShellStub()
    let state = ChordLabState(sendCommand: { tag, data in shell.receive(tag: tag, data: data) },
                              mouseButtonsDown: { false }, clipboardToken: "doc-1", defaults: defaults,
                              followDismissals: FollowDismissals())
    state.applySnapshot(json: snapshot ?? data("snapshot-home-progression.json"))
    if let answer {
      // The state holds its sender, which holds the shell: the shell's answer holds the state weakly (no cycle).
      shell.onSuggestPresets = { [unowned self, weak state] message in
        guard let state else { return }
        if let reply = answer(self, state, message) { state.applyPresetSuggestions(json: reply) }
      }
    }
    return SuggestionRig(state: state, shell: shell, defaults: defaults)
  }

  /// What the shell would answer to `message` for the state's live opening: the rows of `rowsFrom` (a result fixture)
  /// under the echo of the context the ask was sent in (request, revision, Loop, key, meter, place, section), with
  /// `edit` applied last.
  func suggestionReply(to message: ShellStub.Message, state: ChordLabState,
                       rowsFrom: String = "suggestions-after-axis.json",
                       reference: [String: Any]? = nil,
                       edit: ((inout [String: Any]) -> Void)? = nil) -> Data? {
    guard let ask = message.json, let request = ask["request"] as? Int, let placeName = ask["place"] as? String,
          let place = SuggestionPlace(rawValue: placeName), let opening = state.liveOpening,
          let context = state.suggestionContext(opening: opening, place: place, sectionId: ask["sectionId"] as? Int)
    else { return nil }
    return json(rowsFrom) { object in
      object["request"] = request
      object["revision"] = context.revision
      object["loop"] = context.loop
      object["key"] = context.projectKeyName
      object["meter"] = ["num": context.meter.num, "den": context.meter.den]
      object["place"] = place.rawValue
      object["sectionId"] = context.sectionId.map { $0 as Any } ?? NSNull()
      if let reference {
        object["reference"] = reference
      } else if place == .end {
        object["reference"] = ["sectionId": NSNull(), "name": NSNull()]
      } else {
        object["reference"] = ["sectionId": context.sectionId ?? 0, "name": "Ref"]
      }
      edit?(&object)
    }
  }

  /// The suggestion asks `shell` has recorded.
  func suggestionAsks(_ shell: ShellStub) -> [[String: Any]] {
    shell.sent.filter { $0.tag == kMsgTagSuggestPresets }.compactMap(\.json)
  }

  /// The `loadPreset` / `loadPresetAtSection` commands `shell` has recorded.
  func presetLoads(_ shell: ShellStub) -> [[String: Any]] {
    shell.sent.filter { $0.tag == kMsgTagCommand }.compactMap(\.json)
      .filter { ($0["cmd"] as? String).map { $0 == "loadPreset" || $0 == "loadPresetAtSection" } == true }
  }

  /// The transport list opened and its current End context.
  func openTransport(_ rig: SuggestionRig) -> SuggestionContext? {
    rig.state.openTransportPresets()
    guard let opening = rig.state.transportPresets?.serial else { return nil }
    return rig.state.suggestionContext(opening: opening, place: .end, sectionId: nil)
  }

  /// Section `sectionId`'s list at `place` opened through the deferred path, and its context.
  func openSection(_ rig: SuggestionRig, sectionId: Int, place: SectionPlace) -> SuggestionContext? {
    if let target = rig.state.sectionPresetTarget(sectionId, place: place) { rig.state.openSectionPresets(target) }
    drainMainQueue()
    guard let shown = rig.state.sectionPresets else { return nil }
    return rig.state.suggestionContext(opening: shown.serial, place: SuggestionPlace(place), sectionId: sectionId)
  }

  /// The home progression with `edit` applied.
  func progression(_ edit: @escaping (inout [String: Any]) -> Void) -> Data {
    json("snapshot-home-progression.json", edit: edit)
  }

  /// The transport list's group as drawn now, with the picker at `mode`.
  func transportGroup(_ rig: SuggestionRig, mode: PresetLoadMode = .append) -> PresetSuggestionGroup? {
    rig.state.suggestionGroup(opening: rig.state.transportPresets?.serial, target: nil, pickerMode: mode)
  }

  /// A suggestion row's click as its Button runs it, from a list built as the transport bar builds it, the picker
  /// read live from `mode`.
  func clickSuggestion(_ rig: SuggestionRig, _ row: PresetSuggestionRow, mode: Binding<PresetLoadMode>,
                       dismissed: @escaping () -> Void = {}) {
    let list: PresetsPopoverView
    if case .section(let shown) = row.load {
      list = PresetsPopoverView(target: shown, dismiss: dismissed)
    } else {
      list = PresetsPopoverView(transport: rig.state.transportPresets, dismiss: dismissed)
    }
    list.suggestionAction(row, mode: mode, state: rig.state, loads: rig.loads)()
  }

  /// A plain binding over a local mode, as the popover's `@AppStorage` (`MemoryDefaults` has no observation).
  func modeBox(_ initial: PresetLoadMode) -> (Binding<PresetLoadMode>, () -> PresetLoadMode) {
    final class Box { var value: PresetLoadMode; init(_ v: PresetLoadMode) { value = v } }
    let box = Box(initial)
    return (Binding(get: { box.value }, set: { box.value = $0 }), { box.value })
  }

  // MARK: Task 9: the state

  func checkSuggestionsInlineAnswer() {
    let rig = suggestionRig()
    guard let context = openTransport(rig) else { return check(false, "the transport list has an End context") }
    check(context.revision == 10 && context.loop && context.projectKeyName == "C Ionian"
            && context.meter == MeterJSON(num: 4, den: 4) && context.place == .end && context.sectionId == nil
            && context.clipboardToken == "doc-1", "the End context reads the snapshot and the lineage")
    rig.state.askSuggestions(context)
    let asks = suggestionAsks(rig.shell)
    check(asks.count == 1, "one ask was sent (\(asks.count))")
    if let ask = asks.first {
      check(ask["schema"] as? Int == 1 && ask["request"] as? Int == 1 && ask["place"] as? String == "end"
              && ask["sectionId"] == nil && ask["lineage"] as? String == "doc-1",
            "the ask carries schema 1, request 1, place end, no sectionId, the lineage (\(ask))")
    }
    check(rig.state.pendingSuggestion == nil, "nothing is pending once the send returned")
    check(rig.state.acceptedSuggestions?.request == 1 && rig.state.acceptedSuggestions?.context == context,
          "the inline answer was accepted for request 1 in the context it was asked in")
    let group = transportGroup(rig)
    check(group?.rows.map(\.presetId) == ["sensitive", "royal-road", "open-add9"],
          "the group holds the answer's three rows (\(group?.rows.map(\.presetId) ?? []))")
    check(group?.heading == "Suggestions", "an unsectioned reference heads it \"Suggestions\"")
    check(rig.shell.sent.filter { $0.tag == kMsgTagRequestSnapshot || $0.tag == kMsgTagCommand }.isEmpty,
          "the ask sent no command and no snapshot request")
  }

  func checkSuggestionsMessageIsolation() {
    let rig = suggestionRig()
    guard let context = openTransport(rig) else { return check(false, "the transport list has an End context") }
    // A real load watch armed: a catalogue row's click whose answer has not come (the stub answers no command).
    var dismissed = 0
    rig.loads.load("axis", target: nil, mode: .append, state: rig.state, dismiss: { dismissed += 1 })
    check(rig.loads.watch != nil, "a load watch is armed")
    let snapshot = rig.state.snapshot, errors = rig.state.errorSerial, count = rig.state.appliedSnapshotCount
    let watch = rig.loads.watch
    rig.state.askSuggestions(context)
    check(rig.state.acceptedSuggestions != nil, "the reply was accepted")
    check(rig.state.snapshot == snapshot, "the reply left the snapshot unchanged")
    check(rig.state.errorSerial == errors, "the reply left errorSerial unchanged")
    check(rig.state.appliedSnapshotCount == count, "the reply left the snapshot serial unchanged (\(count))")
    rig.loads.checkAnswer(state: rig.state, dismiss: { dismissed += 1 })
    check(rig.loads.watch?.snapshot == watch?.snapshot && rig.loads.watch?.errorSerial == watch?.errorSerial
            && dismissed == 0, "the load watch is still waiting, and the list was not dismissed")
  }

  func checkSuggestionsContextInvalidation() {
    let edits: [(String, (inout [String: Any]) -> Void)] = [
      ("a new revision", { $0["revision"] = 11 }),
      ("Loop off", { $0["progressionLoop"] = false }),
      ("another key", { $0["projectKeyName"] = "D Ionian" }),
      ("another meter", { $0["meter"] = ["num": 3, "den": 4] }),
    ]
    for (what, edit) in edits {
      let rig = suggestionRig()
      guard let context = openTransport(rig) else { return check(false, "the transport list has an End context") }
      rig.state.askSuggestions(context)
      let opening = context.opening
      check(rig.state.acceptedSuggestions != nil, "\(what): accepted before")
      rig.state.applySnapshot(json: progression(edit))
      check(rig.state.acceptedSuggestions == nil, "\(what): the accepted answer is cleared by the snapshot")
      check(rig.state.liveOpening == opening && rig.state.transportPresets?.serial == opening,
            "\(what): the presentation and the live opening stay")
      let now = rig.state.suggestionContext(opening: opening, place: .end, sectionId: nil)
      check(now != nil && now != context, "\(what): the current context moved on")
      check(PresetsPopoverView.queryContext(state: rig.state, opening: opening, target: nil, mode: .append) == now,
            "\(what): the list asks again for the new context")
    }
    // The same snapshot again changes no context: the answer stays.
    let rig = suggestionRig()
    if let context = openTransport(rig) {
      rig.state.askSuggestions(context)
      rig.state.applySnapshot(json: progression { _ in })
      check(rig.state.acceptedSuggestions != nil, "the same snapshot again keeps the answer")
    }
  }

  func checkSuggestionsDedup() {
    var asked = 0
    let rig = suggestionRig(answer: { h, state, message in
      asked += 1
      // Re-entrant: the same context asked again while its ask is pending sends nothing.
      if let pending = state.pendingSuggestion { state.askSuggestions(pending.context) }
      return h.suggestionReply(to: message, state: state)
    })
    guard let context = openTransport(rig) else { return check(false, "the transport list has an End context") }
    rig.state.askSuggestions(context)
    check(asked == 1 && suggestionAsks(rig.shell).count == 1, "one ask for one context, also when asked again while pending")
    check(PresetsPopoverView.queryContext(state: rig.state, opening: context.opening, target: nil, mode: .append) == nil,
          "once answered, the list has nothing more to ask")
  }

  func checkSuggestionsFollowTransition() {
    let rig = suggestionRig()
    guard let context = openTransport(rig) else { return check(false, "the transport list has an End context") }
    rig.state.askSuggestions(context)
    rig.state.applyLinkState(json: Scenario.follower(self, status: "playing"))
    check(rig.state.acceptedSuggestions == nil && rig.state.pendingSuggestion == nil, "following drops the answer")
    check(rig.state.suggestionContext(opening: context.opening, place: .end, sectionId: nil) == nil,
          "no context while following")
    rig.state.askSuggestions(context)
    check(suggestionAsks(rig.shell).count == 1, "no ask while following")
    check(transportGroup(rig) == nil, "no group while following")
  }

  func checkSuggestionsEditorClose() {
    let rig = suggestionRig()
    guard let context = openTransport(rig) else { return check(false, "the transport list has an End context") }
    rig.state.askSuggestions(context)
    rig.state.tearDownSuggestions()
    check(rig.state.liveOpening == nil && rig.state.transportPresets == nil && rig.state.sectionPresets == nil
            && rig.state.acceptedSuggestions == nil && rig.state.pendingSuggestion == nil,
          "the teardown ends the opening, its presentation and its suggestions")
    check(rig.state.suggestionContext(opening: context.opening, place: .end, sectionId: nil) == nil,
          "the closed opening has no context")
    let section = suggestionRig()
    _ = openSection(section, sectionId: 2, place: .after)
    section.state.tearDownSuggestions()
    check(section.state.sectionPresets == nil && section.state.liveOpening == nil, "a section list ends too")
  }

  func checkSuggestionsFailedSend() {
    let rig = suggestionRig()
    rig.state.encodeSuggestionRequest = { _ in nil }
    guard let context = openTransport(rig) else { return check(false, "the transport list has an End context") }
    let errors = rig.state.errorSerial
    rig.state.askSuggestions(context)
    check(suggestionAsks(rig.shell).isEmpty, "a request that does not encode is not sent")
    check(rig.state.pendingSuggestion == nil && rig.state.acceptedSuggestions == nil, "nothing pending, nothing accepted")
    check(rig.state.errorSerial == errors, "no error is reported")
    check(PresetsPopoverView.queryContext(state: rig.state, opening: context.opening, target: nil, mode: .append) == context,
          "the query context is unchanged, so the trigger does not fire again by itself")
  }

  func checkSuggestionsReplacementSendFails() {
    let rig = suggestionRig()
    guard let context = openTransport(rig) else { return check(false, "the transport list has an End context") }
    rig.state.askSuggestions(context)
    check(rig.state.acceptedSuggestions?.request == 1, "the first answer was accepted")
    rig.state.encodeSuggestionRequest = { _ in nil }
    rig.state.askSuggestions(context)
    check(rig.state.acceptedSuggestions == nil, "a new ask clears the old accepted answer, even when its send fails")
    check(rig.state.pendingSuggestion == nil, "nothing new is pending")
    check(transportGroup(rig) == nil, "no group is drawn")
  }

  func checkSuggestionsMalformedReply() {
    let replies: [(String, (Int) -> Data)] = [
      ("rows not a list", { Data(#"{"schema":1,"request":\#($0),"rows":"x"}"#.utf8) }),
      ("not JSON", { _ in Data("{".utf8) }),
      ("keeps with one chord", { request in
        self.json("suggestions-after-axis.json") { object in
          object["request"] = request
          var rows = object["rows"] as! [[String: Any]]
          rows[0]["reason"] = ["form": "keeps", "chords": [["root": 0, "type": "maj", "symbol": "C"]], "note": NSNull()]
          object["rows"] = rows
        }
      }),
    ]
    for (what, reply) in replies {
      let rig = suggestionRig(answer: { _, _, message in reply(message.json?["request"] as? Int ?? 0) })
      guard let context = openTransport(rig) else { return check(false, "the transport list has an End context") }
      let errors = rig.state.errorSerial
      rig.state.askSuggestions(context)
      check(rig.state.acceptedSuggestions == nil && rig.state.pendingSuggestion == nil,
            "\(what): nothing accepted, nothing pending")
      check(rig.state.errorSerial == errors, "\(what): no error reported")
    }
  }

  func checkSuggestionsStaleOtherRequest() {
    var lateReply: Data?
    let rig = suggestionRig(answer: { h, state, message in
      if let late = lateReply {
        state.applyPresetSuggestions(json: late)
        h.check(state.pendingSuggestion?.request == message.json?["request"] as? Int,
                "a reply for another request leaves the pending ask in place")
      }
      return h.suggestionReply(to: message, state: state)
    })
    guard let context = openTransport(rig) else { return check(false, "the transport list has an End context") }
    rig.state.askSuggestions(context)
    let first = rig.state.acceptedSuggestions
    check(first?.request == 1, "request 1 accepted")
    // An old request's reply, after the fact: nothing changes.
    rig.state.applyPresetSuggestions(json: suggestionReply(to: ShellStub.Message(
      tag: kMsgTagSuggestPresets, json: ["request": 99, "place": "end"]), state: rig.state)!)
    check(rig.state.acceptedSuggestions == first, "a reply for another request changes nothing")
    // During a new ask, a late reply of request 1 arrives first.
    lateReply = suggestionReply(to: ShellStub.Message(tag: kMsgTagSuggestPresets, json: ["request": 1, "place": "end"]),
                                state: rig.state)
    rig.state.askSuggestions(context)
    check(rig.state.acceptedSuggestions?.request == 2, "the pending ask's own reply is the one accepted")
    // Stale: the pending ask is answered stale, nothing is accepted.
    let stale = suggestionRig(answer: { _, _, message in
      Data(#"{"request":\#(message.json?["request"] as? Int ?? 0),"rows":[],"schema":1,"stale":true}"#.utf8)
    })
    if let staleContext = openTransport(stale) {
      stale.state.askSuggestions(staleContext)
      check(stale.state.acceptedSuggestions == nil && stale.state.pendingSuggestion == nil,
            "a stale answer is not accepted and clears the pending ask")
    }
  }

  func checkSuggestionsSilentShell() {
    let rig = suggestionRig(answer: nil)
    guard let context = openTransport(rig) else { return check(false, "the transport list has an End context") }
    rig.state.askSuggestions(context)
    check(suggestionAsks(rig.shell).count == 1, "the ask was sent")
    check(rig.state.pendingSuggestion == nil, "a silent shell leaves nothing pending once the send returns")
    check(rig.state.acceptedSuggestions == nil, "nothing is accepted")
  }

  func checkSuggestionsOpeningState() {
    let rig = suggestionRig()
    guard let first = openTransport(rig) else { return check(false, "the transport list has an End context") }
    rig.state.askSuggestions(first)
    guard let second = openTransport(rig) else { return check(false, "a reopened list has an End context") }
    check(second.opening != first.opening && rig.state.liveOpening == second.opening,
          "a reopen is a new opening, the live one (\(first.opening) then \(second.opening))")
    check(rig.state.acceptedSuggestions == nil, "the older opening's answer went with it")
    check(rig.state.suggestionContext(opening: first.opening, place: .end, sectionId: nil) == nil,
          "an older serial is never live")
    rig.state.askSuggestions(second)
    let accepted = rig.state.acceptedSuggestions
    rig.state.endOpening(first.opening)
    check(rig.state.liveOpening == second.opening && rig.state.transportPresets?.serial == second.opening
            && rig.state.acceptedSuggestions == accepted && accepted != nil,
          "ending an older serial changes nothing of the newer opening")
    rig.state.endOpening(second.opening)
    check(rig.state.liveOpening == nil && rig.state.transportPresets == nil && rig.state.acceptedSuggestions == nil,
          "ending the live opening clears it all")
    check(rig.state.suggestionContext(opening: second.opening, place: .end, sectionId: nil) == nil,
          "a closed opening has no context")
  }

  func checkSuggestionsRequestWraps() {
    let rig = suggestionRig()
    for _ in 0..<4 { _ = openTransport(rig) }   // a few openings: serials are not request numbers
    guard let context = openTransport(rig) else { return check(false, "the transport list has an End context") }
    rig.state.askSuggestions(context)
    check(rig.state.acceptedSuggestions?.request == 1 && context.opening != 1,
          "the first request is 1, whatever the opening serial (\(context.opening))")
    rig.state.lastSuggestionRequest = Int(Int32.max) - 1
    rig.state.invalidateSuggestions()
    rig.state.askSuggestions(context)
    check(rig.state.acceptedSuggestions?.request == Int(Int32.max), "then Int32.max")
    rig.state.invalidateSuggestions()
    rig.state.askSuggestions(context)
    check(rig.state.acceptedSuggestions?.request == 1, "after Int32.max the next request is 1")
    check(suggestionAsks(rig.shell).map { $0["request"] as? Int } == [1, Int(Int32.max), 1],
          "the asks carried 1, Int32.max, 1")
  }

  func checkSuggestionsDeferredSection() {
    let rig = suggestionRig()
    if let target = rig.state.sectionPresetTarget(2, place: .after) { rig.state.openSectionPresets(target) }
    rig.state.openTransportPresets()   // before the deferred turn
    let transport = rig.state.transportPresets?.serial
    drainMainQueue()
    check(rig.state.sectionPresets == nil, "the deferred section list never presents")
    check(transport != nil && rig.state.transportPresets?.serial == transport && rig.state.liveOpening == transport,
          "the transport opening stays live")
  }

  func checkSuggestionsSectionGone() {
    let rig = suggestionRig()
    guard let context = openSection(rig, sectionId: 2, place: .after) else {
      return check(false, "Chorus's list has an after context")
    }
    rig.state.askSuggestions(context)
    check(rig.state.acceptedSuggestions?.context == context, "the section's answer was accepted")
    rig.state.applySnapshot(json: progression { object in
      object["revision"] = 11
      object["sections"] = Array((object["sections"] as! [[String: Any]]).prefix(1))
    })
    check(rig.state.sectionPresets == nil, "the section gone closes its list")
    check(rig.state.liveOpening == nil && rig.state.acceptedSuggestions == nil && rig.state.pendingSuggestion == nil,
          "nothing stays live")
    // The other path: a row click on a list whose opening is no longer the open one sends nothing and leaves the
    // newer opening alone.
    let other = suggestionRig()
    guard let shown = openSection(other, sectionId: 2, place: .after).flatMap({ _ in other.state.sectionPresets }) else {
      return check(false, "Chorus's list opened")
    }
    other.state.openTransportPresets()
    let transport = other.state.transportPresets?.serial
    check(other.state.loadPresetAtSection(presetId: "axis", shown: shown) == false,
          "an ended section opening loads nothing")
    check(other.state.liveOpening == transport && transport != nil, "the newer transport opening stays live")
  }

  func checkSuggestionsOldSectionDismissal() {
    let rig = suggestionRig()
    _ = openSection(rig, sectionId: 2, place: .after)
    guard let shown = rig.state.sectionPresets else { return check(false, "Chorus's list opened") }
    let binding = SectionsHeaderView.presentation(2, state: rig.state)
    guard let context = openTransport(rig) else { return check(false, "the transport list has an End context") }
    rig.state.askSuggestions(context)
    binding.wrappedValue = nil                         // the old section popover's late dismissal
    rig.state.dismissSectionPresets(shown)             // and its content's
    check(rig.state.transportPresets?.serial == context.opening && rig.state.liveOpening == context.opening,
          "the transport list stays open and live")
    check(rig.state.acceptedSuggestions?.context == context, "with its answer")
  }

  // MARK: Task 10: the popover

  /// One Presets list kept mounted in its offscreen window: the same hosting view, window and probe across changes, so
  /// a change reaches the list already open (not a new one whose `.onChange(initial: true)` fires again).
  @MainActor final class MountedList {
    let list: PresetsPopoverView
    let probe: FrameProbe
    let host: NSView
    let window: NSWindow

    init(list: PresetsPopoverView, probe: FrameProbe, host: NSView, window: NSWindow) {
      self.list = list
      self.probe = probe
      self.host = host
      self.window = window
    }

    var frames: [String: CGRect] { probe.frames }
    var texts: [String: String] { probe.texts }

    /// The views of the hosting view's tree of type `T`, depth first.
    func views<T: NSView>(_ type: T.Type) -> [T] {
      var found: [T] = []
      var stack: [NSView] = [host]
      while let view = stack.popLast() {
        if let match = view as? T { found.append(match) }
        stack.append(contentsOf: view.subviews.reversed())
      }
      return found
    }
  }

  /// The Presets list mounted alone with a stub that answers inline: the transport list (`sectionId` nil) or a
  /// section's. The trigger in the view asks; the answer is drawn by the layout passes `render` settles.
  func mountSuggestions(_ name: String, rig: SuggestionRig, sectionId: Int? = nil, canvas: CGSize? = nil) -> MountedList {
    print("  -- \(name)")
    let canvas = canvas ?? Self.presetsPopoverCanvas
    let probe = FrameProbe()
    let list: PresetsPopoverView
    if sectionId != nil {
      list = PresetsPopoverView(target: rig.state.sectionPresets) { [weak state = rig.state] in
        if let state, let shown = state.sectionPresets { state.dismissSectionPresets(shown) }
      }
    } else {
      list = TransportBarView.presetsList(rig.state.transportPresets ?? TransportPresetsShown(serial: -1), state: rig.state)
    }
    let root = list
      .probeFrame("presets.container")
      .environmentObject(rig.state)
      .environment(\.frameProbe, probe)
      .defaultAppStorage(rig.defaults)
      .frame(width: canvas.width, height: canvas.height, alignment: .topLeading)
      .background(Color(nsColor: .windowBackgroundColor))
    let (host, window) = render(root, size: canvas, probe: probe)
    check(window.isVisible == false, "\(name): the window was never on screen")
    return MountedList(list: list, probe: probe, host: host, window: window)
  }

  /// Prints the mounted list's frames and suggestion texts and writes its PNG as `<mode>-<name>-<w>x<h>.png`.
  func snapshotMounted(_ mounted: MountedList, _ name: String) {
    printFrames(mounted.frames)
    for key in mounted.texts.keys.sorted() where key.hasPrefix("suggest.") {
      print("  text  \(key) = \(mounted.texts[key]!)")
    }
    let size = mounted.host.bounds.size
    writePNG(mounted.host, to: out.appendingPathComponent("\(currentMode)-\(name)-\(Int(size.width))x\(Int(size.height)).png"))
  }

  func unmount(_ mounted: MountedList) {
    mounted.window.contentView = nil
    mounted.window.close()
  }

  /// The Presets list rendered once and taken down (`mountSuggestions`); returns what the probe saw.
  @discardableResult
  func renderSuggestions(_ name: String, rig: SuggestionRig, sectionId: Int? = nil, canvas: CGSize? = nil)
    -> (frames: [String: CGRect], texts: [String: String]) {
    let mounted = mountSuggestions(name, rig: rig, sectionId: sectionId, canvas: canvas)
    snapshotMounted(mounted, name)
    let result = (mounted.frames, mounted.texts)
    unmount(mounted)
    return result
  }

  /// Each accepted row's preset id and its number of chords.
  func acceptedChordCounts(_ rig: SuggestionRig) -> [String: Int] {
    Dictionary(uniqueKeysWithValues: (rig.state.acceptedSuggestions?.result.rows ?? []).map { ($0.presetId, $0.chords.count) })
  }

  /// The id of the last catalogue row the transport list shows for `snapshot` (its sections in order).
  func lastCatalogueRow(_ snapshot: Snapshot?) -> String? {
    guard let snapshot else { return nil }
    let sections = PresetStyle.sections(snapshot.presets ?? [], keyName: KeyNames.displayName(snapshot.projectKey),
                                        tonicName: KeyNames.tonicName(snapshot.projectKey.tonic))
    return sections.flatMap(\.groups).flatMap(\.presets).last?.id
  }

  /// Scrolls the mounted list's scroll view to its end and checks the last catalogue row comes inside the viewport
  /// (the group added above it takes nothing away from the list).
  func checkLastRowScrollsIntoView(_ name: String, mounted: MountedList, rig: SuggestionRig) {
    guard let last = lastCatalogueRow(rig.state.snapshot) else { return check(false, "\(name): the list has rows") }
    guard let scroll = mounted.frames["presets.scroll"], let before = mounted.frames["presets.row.\(last)"] else {
      return check(false, "\(name): the scroll view and the last row (\(last)) were laid out")
    }
    check(!inside(before, scroll), "\(name): before scrolling, the last row \(last) is below the viewport")
    guard let scrollView = mounted.views(NSScrollView.self).max(by: {
      ($0.documentView?.frame.height ?? 0) < ($1.documentView?.frame.height ?? 0)
    }), let document = scrollView.documentView else { return check(false, "\(name): the list's NSScrollView was found") }
    let clip = scrollView.contentView.bounds.height
    let y = document.isFlipped ? max(0, document.frame.height - clip) : 0
    scrollView.contentView.scroll(to: NSPoint(x: 0, y: y))
    scrollView.reflectScrolledClipView(scrollView.contentView)
    settle(mounted.host, probe: mounted.probe)
    guard let after = mounted.frames["presets.row.\(last)"] else {
      return check(false, "\(name): the last row is still laid out after scrolling")
    }
    check(inside(after, scroll, tolerance: 1), "\(name): scrolled to the end, the last row \(last) lies inside the viewport "
            + "(\(after) in \(scroll))")
  }

  /// The layout of D24 on one render: the group first inside the scroll view, under the heading or picker and above
  /// the first section; every part inside the content width; chord tokens one line high, inside their row, never
  /// overlapping on a line; the reason as tall as its text; `multiLine` rows wrap to more than one line of chords.
  func checkSuggestionLayout(_ name: String, frames: [String: CGRect], texts: [String: String],
                             rows: [String: Int], targeted: Bool, contentWidth: CGFloat, multiLine: Set<String> = []) {
    guard let container = frames["presets.container"], let group = frames["suggest.group"],
          let scroll = frames["presets.scroll"] else {
      return check(false, "\(name): the popover, its scroll view and the group were laid out")
    }
    let content = CGRect(x: container.minX + PresetsPopoverView.padding, y: container.minY, width: contentWidth,
                         height: container.height)
    check(group.minY >= scroll.minY - 0.5, "\(name): the group is inside the scroll view")
    // The transport list's picker, a section list's heading: whichever this list has, the group is under it.
    let aboveName = targeted ? "presets.heading" : "presets.picker"
    if let above = frames[aboveName] {
      check(group.minY >= above.maxY - 0.5, "\(name): the group is under \(aboveName)")
    } else {
      check(false, "\(name): \(aboveName) was laid out")
    }
    if let section = frames["presets.section.0"] {
      check(group.maxY <= section.minY + 0.5, "\(name): the group is above the first section")
    } else {
      check(false, "\(name): the first section (presets.section.0) was laid out")
    }
    check(scroll.height <= 440.5, "\(name): the scroll view keeps its 440-pt cap (\(scroll.height))")
    check(inside(group, content), "\(name): the group lies inside the content width")
    for (id, chordCount) in rows.sorted(by: { $0.key < $1.key }) {
      guard let row = frames["suggest.row.\(id)"], let reason = frames["suggest.row.\(id).reason"] else {
        check(false, "\(name): row \(id) and its reason were laid out")
        continue
      }
      check(inside(row, content), "\(name): row \(id) lies inside the content width")
      let tokens = (0...).prefix { frames["suggest.row.\(id).chord.\($0)"] != nil }.map { frames["suggest.row.\(id).chord.\($0)"]! }
      let probed = frames.keys.filter { $0.hasPrefix("suggest.row.\(id).chord.") }.count
      check(tokens.count == chordCount && probed == chordCount,
            "\(name): row \(id) shows exactly its \(chordCount) chords (\(tokens.count) in order, \(probed) probed)")
      check(tokens.allSatisfy { inside($0, row) }, "\(name): row \(id)'s chords lie inside the row")
      check(tokens.allSatisfy { $0.height < 20 }, "\(name): row \(id)'s chords are each one line high")
      var overlap = false
      for (i, a) in tokens.enumerated() {
        for b in tokens.dropFirst(i + 1) where abs(a.minY - b.minY) < 0.5 && a.intersects(b) && a.intersection(b).width > 0.5 {
          overlap = true
        }
      }
      check(!overlap, "\(name): row \(id)'s chords never overlap on a line")
      let lines = Set(tokens.map { ($0.minY * 2).rounded() }).count
      if multiLine.contains(id) {
        check(lines > 1, "\(name): row \(id)'s chords wrap to more than one line (\(lines))")
      }
      check(inside(reason, row), "\(name): row \(id)'s reason lies inside the row")
      // The reason is never cut: at least as tall as its text needs at its width (`.caption`).
      if let text = texts["suggest.row.\(id).reason"] {
        let font = NSFont.preferredFont(forTextStyle: .caption1)
        let needed = (text as NSString).boundingRect(with: CGSize(width: reason.width, height: .greatestFiniteMagnitude),
                                                     options: [.usesLineFragmentOrigin, .usesFontLeading],
                                                     attributes: [.font: font]).height
        check(reason.height + 1 >= needed, "\(name): row \(id)'s reason is as tall as its text (\(reason.height) >= \(needed))")
      }
      if let tokensMax = tokens.map(\.maxY).max() {
        check(reason.minY >= tokensMax - 0.5, "\(name): row \(id)'s reason is under its chords")
      }
    }
  }

  func checkPresetsPopoverSuggestions() {
    // The transport list on the end-transport answer (Section 3 is the last section), 360 pt and 450 pt wide.
    let reference: [String: Any] = ["sectionId": 3, "name": "Section 3"]
    for (label, wide) in [("360", false), ("450", true)] {
      let snapshot = wide ? json("snapshot-tracks.json") { _ in } : data("snapshot-home-progression.json")
      let rig = suggestionRig(snapshot: snapshot, answer: { h, state, message in
        h.suggestionReply(to: message, state: state, rowsFrom: "suggestions-end-transport.json", reference: reference)
      })
      rig.state.openTransportPresets()
      let mounted = mountSuggestions("transport-\(label)", rig: rig)
      snapshotMounted(mounted, "transport-\(label)")
      let (frames, texts) = (mounted.frames, mounted.texts)
      check(suggestionAsks(rig.shell).count == 1, "\(label): opening the list asked once")
      check(texts["suggest.heading"] == "Suggestions after Section 3",
            "\(label): the heading reads \"Suggestions after Section 3\" (\(texts["suggest.heading"] ?? "none"))")
      check(texts["suggest.row.circle"]?.hasPrefix("Add to end: ") == true,
            "\(label): the row's label starts \"Add to end: \" (\(texts["suggest.row.circle"] ?? "none"))")
      checkSuggestionLayout(label, frames: frames, texts: texts, rows: acceptedChordCounts(rig), targeted: false,
                            contentWidth: PresetsPopoverView.contentWidth(tracksHaveNotes: wide))
      if let container = frames["presets.container"] {
        check(abs(container.width - PresetStyle.popoverWidth(tracksHaveNotes: wide)) < 0.5,
              "\(label): nothing widens the list (\(container.width))")
      }
      checkLastRowScrollsIntoView(label, mounted: mounted, rig: rig)
      unmount(mounted)
    }
    // Twelve chords (Jazz blues) wrap; accidentals, 6/9 and 7#5#9 chords show as glyphs; a 64-byte reference name
    // wraps inside the heading.
    let longName = String(repeating: "Wide name ", count: 6) + "end!"
    let rig = suggestionRig(answer: { h, state, message in
      h.suggestionReply(to: message, state: state, rowsFrom: "suggestions-end-blues.json",
                        reference: ["sectionId": 3, "name": longName]) { object in
        var rows = object["rows"] as! [[String: Any]]
        var odd = rows[0]
        odd["presetId"] = "odd"
        odd["chords"] = [["root": 10, "type": "maj", "symbol": "Bb"], ["root": 6, "type": "7#9", "symbol": "F#7#9"],
                         ["root": 0, "type": "69", "symbol": "C6/9"], ["root": 7, "type": "7#5#9", "symbol": "G7#5#9"],
                         ["root": 7, "type": "dim7", "symbol": "Fxdim7"]]
        odd["reason"] = ["form": "sharedNote", "chords": [], "note": ["pc": 10, "name": "Bb"]]
        rows.append(odd)
        object["rows"] = rows
      }
    })
    rig.state.openTransportPresets()
    let (frames, texts) = renderSuggestions("transport-blues", rig: rig)
    let ids = rig.state.acceptedSuggestions?.result.rows.map(\.presetId) ?? []
    check(ids.count == 3, "blues: three rows accepted (\(ids))")
    // Jazz blues: twelve chords with the longest symbols (F♯dim7, A7♭9, G7♯5) take more than one line at 324 pt.
    let long = ids.first { id in
      guard let row = rig.state.acceptedSuggestions?.result.rows.first(where: { $0.presetId == id }) else { return false }
      return row.chords.count >= 12 && row.chords.contains { $0.symbol.count >= 4 }
    }
    checkSuggestionLayout("blues", frames: frames, texts: texts, rows: acceptedChordCounts(rig), targeted: false,
                          contentWidth: PresetsPopoverView.contentWidth(tracksHaveNotes: false),
                          multiLine: Set([long].compactMap { $0 }))
    check(long == "jazz-blues", "blues: Jazz blues (twelve chords, long symbols) is among them")
    check(texts["suggest.heading"] == "Suggestions after \(longName)", "blues: the heading carries the 64-byte name")
    if let heading = frames["suggest.heading"], let group = frames["suggest.group"] {
      check(heading.height > 25 && heading.width <= group.width + 0.5, "blues: the long heading wraps inside the group")
    }
    let odd = texts["suggest.row.odd"] ?? ""
    check(odd.contains("B flat major, F sharp seventh sharp nine, C six nine, G seventh sharp five sharp nine, F double sharp diminished seventh")
            && odd.hasSuffix("Every chord in both has B flat."),
          "odd: the label speaks every chord and the note (\(odd))")
    check(texts["suggest.row.odd.reason"] == "Every chord in both has B♭.", "odd: the reason shows the glyph")
  }

  func checkSectionMenuSuggestions() {
    let rig = suggestionRig(snapshot: data("snapshot-tracks.json"))
    _ = openSection(rig, sectionId: 1, place: .after)
    guard rig.state.sectionPresets != nil else { return check(false, "Verse's list opened") }
    let (frames, texts) = renderSuggestions("section-after", rig: rig, sectionId: 1)
    check(suggestionAsks(rig.shell).count == 1, "opening the section list asked once")
    if let ask = suggestionAsks(rig.shell).first {
      check(ask["place"] as? String == "after" && ask["sectionId"] as? Int == 1, "the ask names after section 1 (\(ask))")
    }
    check(texts["suggest.heading"] == "Suggestions", "a section list's heading is \"Suggestions\"")
    check(texts["suggest.row.sensitive"]?.hasPrefix("Insert after Verse: ") == true,
          "the row's label starts with the list's heading (\(texts["suggest.row.sensitive"] ?? "none"))")
    check(acceptedChordCounts(rig).keys.sorted() == ["open-add9", "royal-road", "sensitive"], "three rows accepted")
    checkSuggestionLayout("section-after", frames: frames, texts: texts, rows: acceptedChordCounts(rig), targeted: true,
                          contentWidth: PresetsPopoverView.contentWidth(targeted: true, tracksHaveNotes: true))
    // A replace of Chorus, whose chords own notes, says so in every label; a click loads into this opening.
    let replace = suggestionRig(snapshot: data("snapshot-tracks.json"))
    _ = openSection(replace, sectionId: 2, place: .replace)
    let (_, replaceTexts) = renderSuggestions("section-replace", rig: replace, sectionId: 2)
    check(replaceTexts["suggest.row.sensitive"]?.hasPrefix("Replace Chorus and its notes: ") == true,
          "a replace's label says \"and its notes\" (\(replaceTexts["suggest.row.sensitive"] ?? "none"))")
    guard let shown = replace.state.sectionPresets,
          let row = replace.state.suggestionGroup(opening: shown.serial, target: shown, pickerMode: .replace)?.rows.first
    else { return check(false, "the section group is drawn whatever the transport picker") }
    let (mode, _) = modeBox(.replace)
    clickSuggestion(replace, row, mode: mode)
    check(isOneSectionLoad(presetLoads(replace.shell), presetId: row.presetId, sectionId: 2, place: "replace"),
          "a section row's click sends one loadPresetAtSection into its own opening, whatever the picker")
  }

  func checkSuggestionsOldTransportDismissal() {
    let rig = suggestionRig()
    guard let first = openTransport(rig) else { return check(false, "the transport list has an End context") }
    let binding = TransportBarView.presentation(state: rig.state)
    rig.state.askSuggestions(first)
    binding.wrappedValue = nil                         // closed
    guard let second = openTransport(rig) else { return check(false, "the list reopened") }
    rig.state.askSuggestions(second)
    binding.wrappedValue = nil                         // the old popover's late dismissal
    check(rig.state.transportPresets?.serial == second.opening && rig.state.liveOpening == second.opening,
          "the new list stays open and live")
    check(transportGroup(rig)?.rows.count == 3, "with its rows")
    let (frames, _) = renderSuggestions("reopened", rig: rig)
    check(frames["suggest.group"] != nil, "and draws them")
    check(suggestionAsks(rig.shell).count == 2, "drawing it asked nothing more")
  }

  /// Selects segment `index` of `picker` as a click does: the control's action, to its target.
  func choose(_ index: Int, in picker: NSSegmentedControl) {
    picker.selectedSegment = index
    _ = picker.sendAction(picker.action, to: picker.target)
  }

  /// Whether `commands` is exactly one `loadPreset` of `presetId` with the literal mode append, stamped with doc-1.
  func isOneAppend(_ commands: [[String: Any]], presetId: String) -> Bool {
    commands.count == 1 && commands[0]["cmd"] as? String == "loadPreset" && commands[0]["id"] as? String == presetId
      && commands[0]["mode"] as? String == "append" && commands[0]["lineage"] as? String == "doc-1"
  }

  /// The transport list mounted on a stub that answers inline, its first answer settled and drawn; the first row's
  /// action built and kept as its Button holds it (picker binding at Add to end).
  func mountedTransport(_ name: String) -> (SuggestionRig, MountedList, PresetSuggestionRow, () -> Void)? {
    let rig = suggestionRig()
    rig.state.openTransportPresets()
    let mounted = mountSuggestions(name, rig: rig)
    guard let old = transportGroup(rig)?.rows.first, mounted.frames["suggest.row.\(old.presetId)"] != nil else {
      check(false, "\(name): the first answer is drawn")
      unmount(mounted)
      return nil
    }
    check(suggestionAsks(rig.shell).count == 1 && old.request == 1, "\(name): the open list asked once (request 1)")
    let (box, _) = modeBox(.append)
    let action = mounted.list.suggestionAction(old, mode: box, state: rig.state, loads: rig.loads)
    return (rig, mounted, old, action)
  }

  /// After a round trip on the list still mounted: exactly one more query, request 2 accepted and drawn, the kept
  /// action of the first answer sends nothing, a fresh row's action sends one append.
  func checkRefreshedInPlace(_ name: String, rig: SuggestionRig, mounted: MountedList, oldAction: () -> Void) {
    settle(mounted.host, probe: mounted.probe)
    snapshotMounted(mounted, name)
    check(suggestionAsks(rig.shell).count == 2, "\(name): the open list asked exactly once more (\(suggestionAsks(rig.shell).count) asks)")
    check(rig.state.acceptedSuggestions?.request == 2, "\(name): a fresh answer (request 2) is accepted")
    guard let fresh = transportGroup(rig)?.rows.first else { return check(false, "\(name): a fresh group is drawn") }
    check(mounted.frames["suggest.group"] != nil && mounted.frames["suggest.row.\(fresh.presetId)"] != nil,
          "\(name): the open list shows the fresh rows")
    oldAction()
    check(presetLoads(rig.shell).isEmpty, "\(name): the first answer's kept action sends nothing")
    let (box, _) = modeBox(.append)
    mounted.list.suggestionAction(fresh, mode: box, state: rig.state, loads: rig.loads)()
    check(isOneAppend(presetLoads(rig.shell), presetId: fresh.presetId),
          "\(name): a fresh row's action sends one loadPreset append with the lineage (\(presetLoads(rig.shell)))")
  }

  func checkSuggestionsOldClickAfterModeRoundTrip() {
    guard let (rig, mounted, _, oldAction) = mountedTransport("mode-round-trip") else { return }
    defer { unmount(mounted) }
    guard let picker = mounted.views(NSSegmentedControl.self).first, picker.segmentCount == 2 else {
      return check(false, "the mounted list's Add to end / Replace progression picker was found")
    }
    // Replace then Add on the open list's own picker, no run-loop turn in between.
    choose(1, in: picker)
    check(rig.defaults.string(forKey: PresetLoadMode.storageKey) == PresetLoadMode.replace.rawValue
            && rig.state.acceptedSuggestions == nil, "choosing Replace progression stores it and drops the answer at once")
    choose(0, in: picker)
    check(rig.defaults.string(forKey: PresetLoadMode.storageKey) == PresetLoadMode.append.rawValue, "back to Add to end")
    checkRefreshedInPlace("mode-round-trip", rig: rig, mounted: mounted, oldAction: oldAction)
  }

  func checkSuggestionsOldClickAfterLoopRoundTrip() {
    guard let (rig, mounted, _, oldAction) = mountedTransport("loop-round-trip") else { return }
    defer { unmount(mounted) }
    rig.state.applySnapshot(json: progression { $0["progressionLoop"] = false })
    rig.state.applySnapshot(json: progression { _ in })   // Loop off and on, no run-loop turn in between
    checkRefreshedInPlace("loop-round-trip", rig: rig, mounted: mounted, oldAction: oldAction)
  }

  func checkSuggestionsLoopRoundTripBeforeRedraw() {
    guard let (rig, mounted, old, _) = mountedTransport("loop-before-redraw") else { return }
    defer { unmount(mounted) }
    rig.state.applySnapshot(json: progression { $0["progressionLoop"] = false })
    rig.state.applySnapshot(json: progression { _ in })
    check(rig.state.acceptedSuggestions == nil && suggestionAsks(rig.shell).count == 1,
          "two Loop changes before any redraw drop the answer and ask nothing yet")
    settle(mounted.host, probe: mounted.probe)
    snapshotMounted(mounted, "loop-before-redraw")
    check(suggestionAsks(rig.shell).count == 2, "the redraw asks once (\(suggestionAsks(rig.shell).count) asks)")
    check(rig.state.acceptedSuggestions?.request == 2 && mounted.frames["suggest.row.\(old.presetId)"] != nil
            && mounted.frames["suggest.group"] != nil, "the open list repopulates with request 2")
  }

  func checkSuggestionsClickAfterReplaceChoice() {
    let rig = suggestionRig()
    guard let context = openTransport(rig) else { return check(false, "the transport list has an End context") }
    rig.state.askSuggestions(context)
    guard let row = transportGroup(rig)?.rows.first else { return check(false, "a group was drawn") }
    let list = TransportBarView.presetsList(rig.state.transportPresets!, state: rig.state)
    // The action built and kept while the picker reads Add to end; then the picker's value alone changes (the answer
    // is not invalidated): only the live read at the click can stop it.
    let (mode, _) = modeBox(.append)
    let action = list.suggestionAction(row, mode: mode, state: rig.state, loads: rig.loads)
    mode.wrappedValue = .replace
    check(rig.state.acceptedSuggestions != nil, "the answer is still accepted")
    action()
    check(presetLoads(rig.shell).isEmpty, "the kept action sends nothing while the picker reads Replace progression")
    mode.wrappedValue = .append
    action()
    check(isOneAppend(presetLoads(rig.shell), presetId: row.presetId),
          "the same kept action sends one append once the picker reads Add to end again")
    // Through the picker's own setter: the answer goes at once and the row sends nothing.
    let other = suggestionRig()
    guard let otherContext = openTransport(other) else { return check(false, "a second list has an End context") }
    other.state.askSuggestions(otherContext)
    guard let otherRow = transportGroup(other)?.rows.first else { return check(false, "a group was drawn") }
    let (otherMode, _) = modeBox(.append)
    let otherList = TransportBarView.presetsList(other.state.transportPresets!, state: other.state)
    let otherAction = otherList.suggestionAction(otherRow, mode: otherMode, state: other.state, loads: other.loads)
    otherList.pickerBinding(otherMode, state: other.state).wrappedValue = .replace
    check(other.state.acceptedSuggestions == nil, "choosing Replace progression drops the answer")
    otherAction()
    check(presetLoads(other.shell).isEmpty, "the still-drawn row sends nothing after Replace progression is chosen")
  }

  func checkSuggestionsOtherEditorReplace() {
    // Another editor chooses Replace progression: only the stored mode changes, and `observeDefaults` sees it.
    let rig = suggestionRig()
    guard let context = openTransport(rig) else { return check(false, "the transport list has an End context") }
    rig.state.askSuggestions(context)
    rig.defaults.set(PresetLoadMode.replace.rawValue, forKey: PresetLoadMode.storageKey)
    NotificationCenter.default.post(name: UserDefaults.didChangeNotification, object: rig.defaults)
    drainMainQueue()
    check(rig.state.acceptedSuggestions == nil, "the transport list's answer is dropped")
    check(rig.state.transportPresets?.serial == context.opening && rig.state.liveOpening == context.opening,
          "the transport list stays open and live")
    let section = suggestionRig()
    guard let sectionContext = openSection(section, sectionId: 2, place: .after) else {
      return check(false, "Chorus's list has an after context")
    }
    section.state.askSuggestions(sectionContext)
    section.defaults.set(PresetLoadMode.replace.rawValue, forKey: PresetLoadMode.storageKey)
    NotificationCenter.default.post(name: UserDefaults.didChangeNotification, object: section.defaults)
    drainMainQueue()
    check(section.state.acceptedSuggestions?.context == sectionContext, "a section list's answer stays")
  }

  func checkSuggestionsOpenInReplace() {
    let rig = suggestionRig(mode: .replace)
    rig.state.openTransportPresets()
    let (frames, _) = renderSuggestions("replace", rig: rig)
    check(suggestionAsks(rig.shell).isEmpty, "a list opened in Replace progression asks nothing")
    check(frames["suggest.group"] == nil && frames["suggest.heading"] == nil, "and draws no group")
    check(frames["presets.picker"] != nil, "the picker is there")
  }

  func checkSuggestionsReturnToAdd() {
    let rig = suggestionRig(mode: .replace)
    guard let context = openTransport(rig) else { return check(false, "the transport list has an End context") }
    check(PresetsPopoverView.queryContext(state: rig.state, opening: context.opening, target: nil, mode: .replace) == nil,
          "nothing to ask in Replace progression")
    rig.defaults.set(PresetLoadMode.append.rawValue, forKey: PresetLoadMode.storageKey)
    let now = PresetsPopoverView.queryContext(state: rig.state, opening: context.opening, target: nil, mode: .append)
    check(now == context, "back to Add to end: the context to ask for")
    let (frames, _) = renderSuggestions("back-to-add", rig: rig)
    check(suggestionAsks(rig.shell).count == 1, "the list asks once")
    check(frames["suggest.group"] != nil, "and draws the group")
  }

  func checkSuggestionsEmptyResult() {
    let rig = suggestionRig(answer: { h, state, message in
      h.suggestionReply(to: message, state: state, rowsFrom: "suggestions-empty-song.json")
    })
    rig.state.openTransportPresets()
    let (frames, texts) = renderSuggestions("empty", rig: rig)
    check(rig.state.acceptedSuggestions?.result.rows.isEmpty == true, "the empty answer is accepted")
    check(frames["suggest.group"] == nil && texts["suggest.heading"] == nil, "no heading, no group")
    renderSuggestions("empty-again", rig: rig)
    check(suggestionAsks(rig.shell).count == 1, "drawing it again sends no further query")
  }

  func checkSuggestionsLateClickAfterLoad() {
    let rig = suggestionRig()
    rig.shell.onCommand = { [unowned self, weak state = rig.state] message in
      guard message.json?["cmd"] as? String == "loadPreset" else { return }
      state?.applySnapshot(json: self.progression { $0["revision"] = 11 })
    }
    guard let context = openTransport(rig) else { return check(false, "the transport list has an End context") }
    rig.state.askSuggestions(context)
    guard let row = transportGroup(rig)?.rows.first else { return check(false, "a group was drawn") }
    var dismissed = 0
    let (mode, _) = modeBox(.append)
    clickSuggestion(rig, row, mode: mode) { dismissed += 1 }
    check(presetLoads(rig.shell).count == 1 && dismissed == 1, "the click loads and the list closes")
    clickSuggestion(rig, row, mode: mode) { dismissed += 1 }
    check(presetLoads(rig.shell).count == 1, "a late click after the load sends nothing")
  }

  func checkSuggestionsLateAnswerDuringLoad() {
    let rig = suggestionRig()
    guard let context = openTransport(rig) else { return check(false, "the transport list has an End context") }
    rig.state.askSuggestions(context)
    guard let row = transportGroup(rig)?.rows.first else { return check(false, "a group was drawn") }
    var dismissed = 0
    let (mode, _) = modeBox(.append)
    clickSuggestion(rig, row, mode: mode) { dismissed += 1 }   // no answer yet: the load is in flight
    check(rig.loads.watch != nil && dismissed == 0, "the load is in flight")
    rig.state.invalidateSuggestions()
    rig.state.askSuggestions(context)                       // a suggestion answer arrives meanwhile
    rig.loads.checkAnswer(state: rig.state) { dismissed += 1 }
    check(rig.loads.watch != nil && dismissed == 0, "a suggestion answer neither loads nor refuses the click")
    rig.state.applySnapshot(json: progression { $0["revision"] = 11 })
    rig.loads.checkAnswer(state: rig.state) { dismissed += 1 }
    check(dismissed == 1, "the load's own snapshot closes the list")
  }

  func checkSuggestionsRefusalKeepsRows() {
    let rig = suggestionRig()
    rig.shell.onCommand = { [weak state = rig.state] message in
      guard message.json?["cmd"] as? String == "loadPreset" else { return }
      state?.applyError(json: Data(#"{"schema":1,"error":"refused"}"#.utf8))
    }
    guard let context = openTransport(rig) else { return check(false, "the transport list has an End context") }
    rig.state.askSuggestions(context)
    guard let row = transportGroup(rig)?.rows.first else { return check(false, "a group was drawn") }
    var dismissed = 0
    let (mode, _) = modeBox(.append)
    clickSuggestion(rig, row, mode: mode) { dismissed += 1 }
    check(dismissed == 0 && rig.loads.watch == nil, "a refusal keeps the list open")
    check(transportGroup(rig)?.rows.first == row, "the rows stay")
    clickSuggestion(rig, row, mode: mode) { dismissed += 1 }
    check(presetLoads(rig.shell).count == 2, "and still load on a click")
  }
}
