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
//   node alone, in the next block. What is held ends with the session
//
// To the editor:
// - document: `revision`, `document`, the ids of the nodes in it that are
//   `temporary` and, for an open, `types`; sent again whenever somebody else
//   changed the graph, e.g. a preset of the host. An instance that does not say
//   which are temporary knows no such nodes
// - result: `id`, and `revision` or `code` and `message`; with both, the edits
//   are in but for the values at the places `refused`. A message is only
//   answered when it is refused
// - adopted: the `revision` the audio thread renders now
// - message: `node`, `message` and `samplePosition` of a message a node sent
//
// An editor that never opened the graph hears none of it, so one of an older
// version meets no message it does not know.
//
// The session also sends an editor of version 4 the message `transport`
// (AudShellTransport) while a view of it is open, and one of version 5:
// - remoteMidi (AudShellRemoteMidi): what arrived at the second MIDI input
// - midiStatus (AudShellMidiStatus): how much of its MIDI the instance could not
//   take or played late, and what of the second input was lost, since the session
//   started; sent when a number changed, ten times a second at most

#ifndef AUD_PLUGIN_GRAPH_HPP
#define AUD_PLUGIN_GRAPH_HPP

#include <cstdint>
#include <functional>
#include <set>
#include <string>
#include <tuple>
#include <vector>

#include "aud_audio_graph.h"
#include "aud_json.hpp"

#include "aud_plugin_editor_midi.hpp"
#include "aud_plugin_engine.hpp"

namespace aud_plugin {

// #############################################################################
// The first version of the protocol with the messages of a session; an editor
// whose hello names an older one gets none.
constexpr int64_t kGraphProtocolVersion = 4;

// #############################################################################
// The first version with further MIDI outputs, a second MIDI input and the
// message about the MIDI that was lost.
constexpr int64_t kPortsProtocolVersion = 5;

// #############################################################################
// The conversation of one editor with the graph of one engine; see above.
class GraphSession : public EngineListener {
 public:
  // ...........................................................................
  // Called with every message for the editor, on the control thread: an object
  // with the type `graph` or `transport`, to which the shell adds the instance.
  using Sender = std::function<void(aud::Json message)>;

  // ...........................................................................
  // Creates the session of an editor of `engine`, which outlives it. The editor
  // said hello with `version`; of `midi`, which plays its MIDI and outlives the
  // session as well, it hears what was not taken.
  GraphSession(Engine& engine, Sender send,
               int64_t version = kGraphProtocolVersion,
               const EditorMidi* midi = nullptr);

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
  // names version 4 or later, while a view of it is open.
  void setHearsTransport(bool hears);

  // ...........................................................................
  // [control thread] What the engine tells.
  bool awaitsAdoption() const override;
  void graphAdopted(uint32_t revision) override;
  void graphMessage(const AudGraphMessage& message) override;
  void graphChanged() override;
  void transportSeen(const TransportState& state) override;
  void remotePlayed(const std::vector<RemoteMessage>& messages) override;
  void looked() override;

 private:
  // What of the MIDI got lost.
  struct MidiCounts {
    uint64_t refused = 0;
    uint64_t late = 0;
    uint64_t remoteLost = 0;
  };

  MidiCounts countMidi() const;
  void handle(const aud::Json& message);
  bool sendDocument(bool withTypes);
  void edit(const aud::Json& message);
  void sendToNode(const aud::Json& message);
  void playNode(const aud::Json& message);
  void endNotes();
  void keepTemporary(const aud::Json& edits);
  void removeTemporary();
  void refuse(const aud::Json& message, int32_t code, const std::string& text);

  Engine& engine_;
  Sender send_;
  const int64_t version_;
  const EditorMidi* midi_;
  // The counts when the session started, those the editor knows, and when it was
  // told and the log written last.
  MidiCounts firstCounts_;
  MidiCounts counts_;
  int64_t countsToldNs_ = 0;
  int64_t countsLoggedNs_ = 0;
  // Whether the editor opened the graph.
  bool opened_ = false;
  bool hearsTransport_ = false;
  TransportFilter transport_;
  // The last revision a result named, and the last one reported as adopted.
  uint32_t revision_ = 0;
  uint32_t adopted_ = 0;
  // The notes the editor holds: the node, the channel and the key.
  std::set<std::tuple<int32_t, uint32_t, uint32_t>> held_;
  // The temporary nodes the editor created, by their handles, which no other
  // node ever gets.
  std::set<int32_t> temporary_;
};

}  // namespace aud_plugin

#endif  // AUD_PLUGIN_GRAPH_HPP
