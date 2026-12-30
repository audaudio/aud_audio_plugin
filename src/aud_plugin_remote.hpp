// @license
// Copyright (c) Audanika. All Rights Reserved.
//
// Use of this source code is governed by terms that can be
// found in the LICENSE file in the root of this package.

// The messages of the second MIDI input of an instance on their way from the
// realtime thread to the editor, which answers them; they never reach the
// graph. A ring of fixed size between the realtime thread and one reader, which
// gets the messages of whole blocks by their time; what finds no room is
// counted.

#ifndef AUD_PLUGIN_REMOTE_HPP
#define AUD_PLUGIN_REMOTE_HPP

#include <atomic>
#include <cstdint>
#include <vector>

#include "aud_spsc_queue.hpp"

#include "aud_plugin_config.hpp"

namespace aud_plugin {

// #############################################################################
// One MIDI 1.0 channel voice message of the second input and the sample
// position of the graph it arrived at.
struct RemoteEvent {
  uint8_t bytes[3] = {0, 0, 0};
  // 2 or 3.
  uint8_t size = 0;
  int64_t at = 0;
};

// #############################################################################
// The ring; see above.
class RemoteMidi {
 public:
  // ...........................................................................
  // The messages that fit into the ring.
  static constexpr uint32_t kCapacity = 4096;

  // ...........................................................................
  RemoteMidi();

  // ...........................................................................
  // [realtime] Puts `event` into the ring; false and counted when it is full.
  bool push(const RemoteEvent& event) AUD_PLUGIN_NONBLOCKING;

  // ...........................................................................
  // [realtime] The messages of a block are complete: take() gives them from now
  // on, never a part of them. False when there were none.
  bool publish() AUD_PLUGIN_NONBLOCKING;

  // ...........................................................................
  // [the reader] Appends what was published since the last call to `events`, by
  // its time; what arrived at one time stays in its order. A host hands over the
  // controllers of a block apart from its notes.
  void take(std::vector<RemoteEvent>* events);

  // ...........................................................................
  // [any thread] The messages that found no room since the start.
  uint64_t lost() const { return lost_.load(std::memory_order_relaxed); }

 private:
  AudSpscQueue<RemoteEvent> ring_;
  // The messages in the ring since the start: those pushed (realtime thread),
  // those of whole blocks, and those taken (the reader).
  uint64_t pushed_ = 0;
  std::atomic<uint64_t> published_{0};
  uint64_t taken_ = 0;
  std::atomic<uint64_t> lost_{0};
};

}  // namespace aud_plugin

#endif  // AUD_PLUGIN_REMOTE_HPP
