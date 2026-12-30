// @license
// Copyright (c) Audanika. All Rights Reserved.
//
// Use of this source code is governed by terms that can be
// found in the LICENSE file in the root of this package.

// The messages of the second MIDI input of an instance on their way from the
// realtime thread to the editor, which answers them; they never reach the
// graph. A ring of fixed size between the realtime thread and one reader; what
// finds no room is counted.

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
  // [the reader] Appends what waits in the ring to `events`, oldest first.
  void take(std::vector<RemoteEvent>* events);

  // ...........................................................................
  // [any thread] The messages that found no room since the start.
  uint64_t lost() const { return lost_.load(std::memory_order_relaxed); }

 private:
  AudSpscQueue<RemoteEvent> ring_;
  std::atomic<uint64_t> lost_{0};
};

}  // namespace aud_plugin

#endif  // AUD_PLUGIN_REMOTE_HPP
