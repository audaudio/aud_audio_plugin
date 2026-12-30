// @license
// Copyright (c) Audanika. All Rights Reserved.
//
// Use of this source code is governed by terms that can be
// found in the LICENSE file in the root of this package.

// The MIDI an editor plays (AudShellMidi) on its way to the block that plays
// it: at once with the next block, or at a sample position of the graph, for
// which it waits in a heap the realtime thread owns. A message goes to the
// graph and to the host, to the host only, or to one of the further MIDI outputs
// of the instance (aud_plugin_ports.hpp) and nowhere else.
//
// The notes an editor holds are known where they sound, on the realtime
// thread. An editor that goes leaves with release(): first what waits is
// dropped, then the held notes end, each on the way it was sent. The other
// order would let a waiting note start behind its end.

#ifndef AUD_PLUGIN_EDITOR_MIDI_HPP
#define AUD_PLUGIN_EDITOR_MIDI_HPP

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <type_traits>
#include <vector>

#include "aud_spsc_queue.hpp"

#include "aud_plugin_config.hpp"

namespace aud_plugin {

// #############################################################################
// A MIDI 1.0 channel voice message as a block plays it.
struct EditorMidiMessage {
  uint8_t status = 0;
  uint8_t data1 = 0;
  uint8_t data2 = 0;
  // To the host's MIDI output, not into the graph.
  bool hostOnly = false;
  // The further output it leaves at, from 1, which only the host hears; 0 for
  // "MIDI Out".
  uint8_t port = 0;
};

// #############################################################################
// The messages of the editors of one instance; see above. One thread at a time
// calls play() and release(), the realtime thread take().
class EditorMidi {
 public:
  // ...........................................................................
  // The most messages that wait for their time, without further outputs. The
  // second half is for what ends a note or lifts the pedal, which must find room
  // behind all others.
  static constexpr uint32_t kMaxWaiting = 1024;

  // ...........................................................................
  // The messages each further output brings room for: enough for a controller
  // every few milliseconds, half a second ahead.
  static constexpr uint32_t kWaitingPerPort = 256;

  // ...........................................................................
  // How far ahead a message may be timed, in seconds.
  static constexpr double kMaxAhead = 10;

  // ...........................................................................
  EditorMidi();

  // ...........................................................................
  // [non-realtime] Makes room for `ports` further outputs, before the first
  // message and the first block.
  void prepare(uint32_t ports);

  // ...........................................................................
  // The most messages that wait for their time now.
  uint32_t maxWaiting() const { return maxWaiting_; }

  // ...........................................................................
  // [non-realtime] Plays the channel voice messages in `bytes`; a data byte
  // without its status and system messages are passed over. `at` is a sample
  // position of the graph, whose next block starts at `position`; without one
  // they play at once, as does what is late. False when some were refused:
  // the queue is full, or the time is more than kMaxAhead away. What ends a note
  // or lifts the pedal is not refused for its time, it comes earlier: the note
  // would never end. With a `port` they leave at that further output; one the
  // instance does not have is refused.
  bool play(const std::vector<uint8_t>& bytes, std::optional<int64_t> at,
            bool hostOnly, int64_t position, double sampleRate,
            uint32_t port = 0);

  // ...........................................................................
  // [non-realtime] The editor goes: with the next block what waits is dropped
  // and what it holds ends, notes and sustain pedals. What is played afterwards belongs to the next one.
  void release();

  // ...........................................................................
  // [realtime] Hands the messages of the block of `frames` frames at
  // `position` to `emit(message, offset)`, ordered by their offsets. An `emit` that
  // returns false could not take the message, as the list of the host is full: it
  // comes again with the next block, and all behind it.
  template <class Emit>
  void take(int64_t position, uint32_t frames, Emit emit) AUD_PLUGIN_NONBLOCKING {
    const uint32_t released = released_.load(std::memory_order_acquire);
    while (hasNext_ || queue_->pop(next_)) {
      hasNext_ = true;
      // The first message of a new editor: the old one is gone.
      if (next_.editor != editor_ && !end(next_.editor, emit)) return;
      if (!next_.timed) {
        if (!send(next_.message, 0, emit)) return;
      } else if (next_.editor < released) {
        // It would only wait to be dropped below.
        forget();
      } else {
        wait(next_);
      }
      hasNext_ = false;
    }
    // An editor may have gone since `released` was read; its successor's
    // messages have ended it above.
    if (editor_ < released && !end(released, emit)) return;
    const int64_t last = position + static_cast<int64_t>(frames);
    while (numWaiting_ > 0 && waiting_[0].at < last) {
      const Entry& due = waiting_[0];
      const int64_t offset = std::max<int64_t>(0, due.at - position);
      if (!send(due.message, static_cast<uint32_t>(offset), emit)) return;
      if (due.at < position) late_.fetch_add(1, std::memory_order_relaxed);
      pop();
      forget();
    }
  }

  // ...........................................................................
  // [any thread] The messages play() could not take since the start, and those
  // that came behind their time and played at once.
  uint64_t refused() const { return refused_.load(std::memory_order_relaxed); }
  uint64_t late() const { return late_.load(std::memory_order_relaxed); }

 private:
  struct Entry {
    int64_t at = 0;
    // The place in the order of arrival, given by the realtime thread.
    uint32_t order = 0;
    // The number of editors that went before the one that played it.
    uint32_t editor = 0;
    EditorMidiMessage message;
    bool timed = false;
  };

  // The notes and pedals held one way: 128 keys on each of 16 channels.
  struct Held {
    uint64_t keys[16][2] = {};
    uint16_t pedals = 0;
  };

  static constexpr uint8_t kSustain = 64;

  // The ways of a message: the graph with "MIDI Out", "MIDI Out" alone, and the
  // further outputs.
  static constexpr size_t kGraph = 0;
  static constexpr size_t kHostOnly = 1;
  static size_t wayOf(const EditorMidiMessage& message) {
    return message.port > 0 ? kHostOnly + message.port
                            : (message.hostOnly ? kHostOnly : kGraph);
  }

  // A message of `way`.
  static EditorMidiMessage on(size_t way, uint8_t status, uint8_t data1) {
    EditorMidiMessage message;
    message.status = status;
    message.data1 = data1;
    message.hostOnly = way != kGraph;
    message.port = static_cast<uint8_t>(way > kHostOnly ? way - kHostOnly : 0);
    return message;
  }

  // Hands a message over; false when it was not taken. An `emit` without a result
  // takes everything.
  template <class Emit>
  static bool isTaken(const EditorMidiMessage& message, uint32_t offset, Emit& emit) {
    if constexpr (std::is_void_v<decltype(emit(message, offset))>) {
      emit(message, offset);
      return true;
    } else {
      return emit(message, offset);
    }
  }

  template <class Emit>
  bool send(const EditorMidiMessage& message, uint32_t offset, Emit& emit) {
    if (!isTaken(message, offset, emit)) return false;
    follow(message);
    return true;
  }

  // Ends the editor before `next`: what it left waiting, then its notes. False when
  // some of them were not taken; the next call goes on with them.
  template <class Emit>
  bool end(uint32_t next, Emit& emit) {
    for (uint32_t i = 0; i < numWaiting_; ++i) forget();
    numWaiting_ = 0;
    for (size_t way = 0; way < numWays_; ++way) {
      for (uint32_t channel = 0; channel < 16; ++channel) {
        for (uint32_t word = 0; word < 2; ++word) {
          uint64_t& held = held_[way].keys[channel][word];
          for (uint32_t bit = 0; held != 0; ++bit) {
            const uint64_t key = uint64_t{1} << bit;
            if ((held & key) == 0) continue;
            if (!isTaken(on(way, static_cast<uint8_t>(0x80 | channel),
                            static_cast<uint8_t>(word * 64 + bit)),
                         0, emit)) {
              return false;
            }
            held &= ~key;
          }
        }
      }
    }
    // Behind all notes, which a pedal would hold.
    for (size_t way = 0; way < numWays_; ++way) {
      uint16_t& pedals = held_[way].pedals;
      for (uint32_t channel = 0; pedals != 0; ++channel) {
        const auto bit = static_cast<uint16_t>(1u << channel);
        if ((pedals & bit) == 0) continue;
        if (!isTaken(on(way, static_cast<uint8_t>(0xB0 | channel), kSustain), 0, emit)) {
          return false;
        }
        pedals = static_cast<uint16_t>(pedals & ~bit);
      }
    }
    editor_ = next;
    return true;
  }

  void follow(const EditorMidiMessage& message) AUD_PLUGIN_NONBLOCKING;
  void wait(const Entry& entry) AUD_PLUGIN_NONBLOCKING;
  void pop() AUD_PLUGIN_NONBLOCKING;
  static bool isLater(const Entry& a, const Entry& b);
  void forget() { timed_.fetch_sub(1, std::memory_order_release); }

  std::unique_ptr<AudSpscQueue<Entry>> queue_;
  uint32_t maxWaiting_ = kMaxWaiting;
  uint32_t ports_ = 0;
  // The timed messages in the queue and in the heap.
  std::atomic<uint32_t> timed_{0};
  std::atomic<uint32_t> released_{0};
  std::atomic<uint64_t> refused_{0};
  std::atomic<uint64_t> late_{0};

  // Realtime thread: the messages that wait, a heap whose first one is due next;
  // the editor that plays, and what it holds on every way.
  std::unique_ptr<Entry[]> waiting_;
  uint32_t numWaiting_ = 0;
  uint32_t nextOrder_ = 0;
  // The message out of the queue that is next, while the host did not take it.
  Entry next_;
  bool hasNext_ = false;
  uint32_t editor_ = 0;
  std::unique_ptr<Held[]> held_;
  size_t numWays_ = 0;
};

}  // namespace aud_plugin

#endif  // AUD_PLUGIN_EDITOR_MIDI_HPP
