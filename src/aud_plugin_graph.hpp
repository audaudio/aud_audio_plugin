// @license
// Copyright (c) Audanika. All Rights Reserved.
//
// Use of this source code is governed by terms that can be
// found in the LICENSE file in the root of this package.

// The graph of an instance in the hands of its editor: the message `graph` of
// the shell protocol (AudShellGraph, version 4). A shell hands the messages
// of an editor to a session and sends the editor what the session says; what
// is between runs on the engine's control thread.
//
// From the editor, by `kind`:
// - open: asks for the document and the node types
// - edit: `id` and `edits`, a list of aud_host_edit, as one transaction. The
//   nodes it creates as temporary ones are never saved and end with the session
// - message: `id`, `node`, `message` (an AudOscMessage as JSON), and if wanted
//   the sample position `at` and the cancel id `event`
// - midi: `id`, `node` and `bytes`, a MIDI 1.0 channel voice message for this
//   node alone, and if wanted its event input `port`, 0 without one, the sample
//   position `at`, the next block without one, and the cancel id `event`, from 1
//   to 16777215. What is held ends with the session, each note at its input,
//   and what was sent ahead does not sound any more
// - cancel: `id`, and `node`, `event` or both: takes back the MIDI the editor sent
//   ahead, all of it for the node without an `event`, and with one the messages
//   under it. Nothing another one sent ahead goes with it
// - closeNotes: `id`, `node` and if wanted `port`: ends what sounds at that input,
//   whoever plays it
//
// To the editor:
// - document: `revision`, `document`, the ids of the nodes in it that are
//   `temporary` and, for an open, `types`; sent again whenever somebody else
//   changed the graph, e.g. a preset of the host. An instance that does not say
//   which are temporary knows no such nodes. `playsInputs` is true for one that
//   reads `port`, `at` and `event` of a message `midi` and the kinds `cancel` and
//   `closeNotes`; an older one plays the first input at once and passes over the
//   others
// - result: `id`, and `revision` or `code` and `message`; with both, the edits
//   are in but for the values at the places `refused`. Only an edit is answered
//   when it was taken
// - adopted: the `revision` the audio thread renders now
// - message: `node`, `message` and `samplePosition` of a message a node sent
//
// An editor that never opened the graph hears none of it, so one of an older
// version meets no message it does not know.
//
// The session also sends an editor of version 4 the message `transport`
// (AudShellTransport) while a view of it is open or, for one that stays without
// a view, as long as it runs, and one of version 5 the
// message `midiStatus` (AudShellMidiStatus) when a count of its MIDI changed,
// and `remoteMidi` (AudShellRemoteMidi) with what arrived at the second MIDI
// input. One of version 7 hears with `audioInputs` (AudShellAudioInputs) which
// audio inputs the host has switched on.

#ifndef AUD_PLUGIN_GRAPH_HPP
#define AUD_PLUGIN_GRAPH_HPP

#include <atomic>
#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <tuple>

#include "aud_audio_graph.h"
#include "aud_json.hpp"

#include "aud_plugin_editor_midi.hpp"
#include "aud_plugin_engine.hpp"
#include "aud_plugin_played_note.hpp"

namespace aud_plugin {

// #############################################################################
// The first version of the protocol with the messages of a session; an editor
// whose hello names an older one gets none.
constexpr int64_t kGraphProtocolVersion = 4;

// #############################################################################
// The first version with the MIDI ports of an instance: `midiStatus`,
// `remoteMidi`, AudShellMidi.port and AudShellPortNames.
constexpr int64_t kPortsProtocolVersion = 5;

// #############################################################################
// The first version with the audio inputs of an instance: `audioInputs`.
constexpr int64_t kInputsProtocolVersion = 7;

// #############################################################################
// The audio inputs that are on, as the welcome and the message `audioInputs` list
// them: the numbers from 1. Input n, from 1, is bit n - 1 of `on`.
aud::Json audioInputsOn(uint32_t on);

// #############################################################################
// The conversation of one editor with the graph of one engine; see above.
class GraphSession : public EngineListener {
 public:
  // ...........................................................................
  // Called with every message for the editor, on the control thread: an object
  // with the type `graph` or `transport`, to which the shell adds the instance.
  using Sender = std::function<void(aud::Json message)>;

  // ...........................................................................
  // Creates the session of an editor of `engine`, which outlives it.
  GraphSession(Engine& engine, Sender send);

  // ...........................................................................
  // [non-realtime] Ends the session: the notes the editor holds end, and its
  // temporary nodes go. `send` is not called afterwards. Not to be called with a
  // lock `send` takes.
  ~GraphSession() override;

  // ...........................................................................
  // Not copyable: the engine knows the session.
  GraphSession(const GraphSession&) = delete;
  GraphSession& operator=(const GraphSession&) = delete;

  // ...........................................................................
  // [non-realtime] Takes a message `graph` of the editor and returns; the
  // answers come through the sender.
  void receive(aud::Json message);

  // ...........................................................................
  // [non-realtime] Whether the editor hears the transport: one whose hello
  // names version 4 or later, while a view of it is open or it stays without one.
  void setHearsTransport(bool hears);

  // ...........................................................................
  // [non-realtime] The MIDI of the editor, whose counts the session sends as
  // `midiStatus`, ten times a second at most, when one changed, with those of
  // the second input, which it sends as `remoteMidi`; null for an editor whose
  // hello names a version below 5, which hears neither. `midi` outlives the
  // session.
  void watchMidi(const EditorMidi* midi);

  // ...........................................................................
  // [non-realtime] The audio inputs the host has switched on, a bit per input as
  // audioInputsOn() reads them, which the shell writes on any thread. The session
  // sends them as `audioInputs`: once at the start, so that a change behind the
  // welcome is not lost, and then when they differ, ten times a second at most.
  // Null for an editor whose hello names a version below 7, and for a plugin
  // without inputs. `on` outlives the session.
  void watchInputs(const std::atomic<uint32_t>* on);

  // ...........................................................................
  // [control thread] What the engine tells.
  bool awaitsAdoption() const override;
  void graphAdopted(uint32_t revision) override;
  void graphMessage(const AudGraphMessage& message) override;
  void graphChanged() override;
  void transportSeen(const TransportState& state) override;
  void periodPassed(int64_t nowNs) override;
  void remoteMidi(const std::vector<RemoteEvent>& events) override;

 private:
  void handle(const aud::Json& message);
  bool sendDocument(bool withTypes);
  void edit(const aud::Json& message);
  void sendToNode(const aud::Json& message);
  void playNode(const aud::Json& message);
  void cancel(const aud::Json& message);
  void closeNotes(const aud::Json& message);
  void endNotes();
  void forgetPast(int64_t now);
  int64_t position() const;
  int64_t longestBlock() const;
  void keepTemporary(const aud::Json& edits);
  void removeTemporary();
  void refuse(const aud::Json& message, int32_t code, const std::string& text);
  void tellInputs(int64_t nowNs);
  void tellMidiCounts(int64_t nowNs);

  Engine& engine_;
  Sender send_;
  // Whether the editor opened the graph.
  bool opened_ = false;
  bool hearsTransport_ = false;
  TransportFilter transport_;
  // The last revision a result named, and the last one reported as adopted.
  uint32_t revision_ = 0;
  uint32_t adopted_ = 0;
  // The notes the editor plays: the node, the input, the channel and the key.
  using Key = std::tuple<int32_t, uint32_t, uint32_t, uint32_t>;
  std::map<Key, PlayedNote> played_;
  // The number of notes that are kept before those that are over go.
  size_t keptAtMost_;
  // The first of the cancel ids of this session, see kEditorIds.
  const uint32_t firstId_;
  // The temporary nodes the editor created, by their handles, which no other
  // node ever gets.
  std::set<int32_t> temporary_;
  // The MIDI whose counts the editor hears, the counts it heard last, when,
  // and when the log heard of them.
  struct MidiCounts {
    uint64_t refused = 0;
    uint64_t late = 0;
    uint64_t remoteLost = 0;
    bool operator==(const MidiCounts& other) const {
      return refused == other.refused && late == other.late &&
             remoteLost == other.remoteLost;
    }
  };
  const EditorMidi* midi_ = nullptr;
  MidiCounts counted_;
  int64_t countedNs_ = 0;
  int64_t loggedNs_ = 0;
  // The audio inputs that are on, those the editor heard of last, and when.
  const std::atomic<uint32_t>* inputsOn_ = nullptr;
  std::optional<uint32_t> toldInputs_;
  int64_t toldInputsNs_ = 0;
};

}  // namespace aud_plugin

#endif  // AUD_PLUGIN_GRAPH_HPP
