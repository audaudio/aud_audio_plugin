// @license
// Copyright (c) Audanika. All Rights Reserved.
//
// Use of this source code is governed by terms that can be
// found in the LICENSE file in the root of this package.

// The MIDI of the second input of an instance, on its way from the realtime
// thread to the editor: what arrives there plays the editor, not the graph. A
// message carries the sample position of the graph at its frame, the clock an
// editor names the times of its own messages on, so that an answer can leave a
// fixed time behind its cause.

#ifndef AUD_PLUGIN_REMOTE_HPP
#define AUD_PLUGIN_REMOTE_HPP

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <vector>

#include "aud_audio_graph.h"
#include "aud_json.hpp"
#include "aud_spsc_queue.hpp"

#include "aud_plugin_config.hpp"

namespace aud_plugin {

// #############################################################################
// A MIDI 1.0 channel voice message and the sample position it arrived at.
struct RemoteMessage {
  int64_t at = 0;
  uint8_t status = 0;
  uint8_t data1 = 0;
  uint8_t data2 = 0;
};

// #############################################################################
// The messages between the realtime thread, which pushes them, and the control
// thread, which takes them.
class RemoteMidi {
 public:
  // ...........................................................................
  // The messages that find room between two looks of the control thread.
  static constexpr size_t kCapacity = 4096;

  // ...........................................................................
  RemoteMidi();

  // ...........................................................................
  // [realtime] Takes `event`, a MIDI event of the block that starts at
  // `position`. Without room it is lost and counted.
  void push(const AudEvent& event, int64_t position) AUD_PLUGIN_NONBLOCKING;

  // ...........................................................................
  // [realtime] The events of a block are complete: take() gives them from now on,
  // never a part of them. False when there were none.
  bool publish() AUD_PLUGIN_NONBLOCKING;

  // ...........................................................................
  // [control thread] What was published since the last call, by time; what arrived
  // at the same time is in its order.
  std::vector<RemoteMessage> take();

  // ...........................................................................
  // [any thread] The messages lost since the start.
  uint64_t lost() const { return lost_.load(std::memory_order_relaxed); }

 private:
  AudSpscQueue<RemoteMessage> queue_;
  // The messages in the queue since the start: those pushed (realtime thread), those
  // of whole blocks, and those taken (control thread).
  uint64_t pushed_ = 0;
  std::atomic<uint64_t> published_{0};
  uint64_t taken_ = 0;
  std::atomic<uint64_t> lost_{0};
};

// #############################################################################
// The message `remoteMidi` (AudShellRemoteMidi) with `messages`.
aud::Json remoteMidiJson(const std::vector<RemoteMessage>& messages);

}  // namespace aud_plugin

#endif  // AUD_PLUGIN_REMOTE_HPP
