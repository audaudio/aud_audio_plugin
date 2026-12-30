// @license
// Copyright (c) Audanika. All Rights Reserved.
//
// Use of this source code is governed by terms that can be
// found in the LICENSE file in the root of this package.

// The MIDI an editor plays (AudShellMidi) on its way to the block that plays
// it: at once with the next block, or at a sample position of the graph, for
// which it waits in a heap the realtime thread owns. A message goes to the
// graph and to the host, to the host only, or to one of the further MIDI
// outputs of the instance only.
//
// The notes an editor holds are known where they sound, on the realtime
// thread. An editor that goes leaves with release(): first what waits is
// dropped, then the held notes end, each on the way it was sent. The other
// order would let a waiting note start behind its end.
//
// What play() refused and what came behind its time are counted, for the
// editor to learn (AudShellMidiStatus).

#ifndef AUD_PLUGIN_EDITOR_MIDI_HPP
#define AUD_PLUGIN_EDITOR_MIDI_HPP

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
  // The further output it leaves at, from 1; 0 for the first one or the graph,
  // as hostOnly says. A message with a port is for the host only.
  uint32_t port = 0;
};

// #############################################################################
// The messages of the editors of one instance; see above. One thread at a time
// calls play() and release(), the realtime thread take(); prepare() comes
// before all of them.
class EditorMidi {
 public:
  // ...........................................................................
  // The most messages that wait for their time in an instance without further
  // outputs; one with them has kWaitingPerOutput for each, and never less. The
  // second half is for what ends a note or lifts the pedal, which must find
  // room behind all others.
  static constexpr uint32_t kMaxWaiting = 1024;
  static constexpr uint32_t kWaitingPerOutput = 256;

  // ...........................................................................
  // How far ahead a message may be timed, in seconds.
  static constexpr double kMaxAhead = 10;

  // ...........................................................................
  // Room for an instance without further outputs.
  EditorMidi();

  // ...........................................................................
  // [non-realtime] Makes room for `outputs` further outputs: the places that
  // wait, the queue and the held notes of each. Before the first block and
  // before play(); it allocates.
  void prepare(uint32_t outputs);

  // ...........................................................................
  // The further outputs prepare() made room for.
  uint32_t outputs() const { return outputs_; }

  // ...........................................................................
  // The most messages that wait for their time.
  uint32_t capacity() const { return capacity_; }

  // ...........................................................................
  // [any thread] The messages play() refused, and the timed ones that came
  // behind their time and played at the start of a block.
  uint64_t refused() const { return refused_.load(std::memory_order_relaxed); }
  uint64_t late() const { return late_.load(std::memory_order_relaxed); }

  // ...........................................................................
  // [non-realtime] Plays the channel voice messages in `bytes`; a data byte
  // without its status and system messages are passed over. `at` is a sample
  // position of the graph, whose next block starts at `position`; without one
  // they play at once, as does what is late. False when some were refused:
  // the queue is full, the time is more than kMaxAhead away, or `port` is
  // beyond outputs(). What ends a note or lifts the pedal is not refused for
  // its time, it comes earlier: the note would never end. A `port` from 1 on
  // sends them to that output only.
  bool play(const std::vector<uint8_t>& bytes, std::optional<int64_t> at,
            bool hostOnly, int64_t position, double sampleRate,
            uint32_t port = 0);

  // ...........................................................................
  // [non-realtime] The editor goes: with the next block what waits is dropped
  // and what it holds ends, notes and sustain pedals. What is played afterwards belongs to the next one.
  void release();

  // ...........................................................................
  // [realtime] Hands the messages of the block of `frames` frames at
  // `position` to `emit(message, offset)`, ordered by their offsets, and
  // those of one time in the order they were played. What plays at once comes
  // behind what is late already: the end of a note must not overtake its begin.
  // An `emit` that returns false could not take the message, as the list of the
  // host is full: it comes again with the next block, and all behind it.
  template <class Emit>
  void take(int64_t position, uint32_t frames, Emit emit) AUD_PLUGIN_NONBLOCKING {
    const uint32_t released = released_.load(std::memory_order_acquire);
    while (hasNext_ || queue_->pop(next_)) {
      // The time of one without a time is the block it came with.
      if (!hasNext_ && !next_.timed) next_.at = position;
      hasNext_ = true;
      if (!takeNext(position, released, emit)) return;
      hasNext_ = false;
    }
    // An editor may have gone since `released` was read; its successor's
    // messages have ended it above.
    if (editor_ < released && !end(released, emit)) return;
    takeDue(position, position + static_cast<int64_t>(frames), emit);
  }

 private:
  struct Entry {
    EditorMidiMessage message;
    bool timed = false;
    int64_t at = 0;
    // The number of editors that went before the one that played it.
    uint32_t editor = 0;
    // The order of arrival among those of one time.
    uint64_t arrival = 0;
  };

  // The ways a note sounds on: the graph, the first output alone, then each
  // further output. Per way 16 channels of 128 keys, in words of 64 bits.
  static constexpr size_t kKeys = 16 * 128;
  static constexpr size_t kWordsPerWay = kKeys / 64;
  static constexpr uint8_t kSustain = 64;

  static size_t way(const EditorMidiMessage& m) {
    return m.port > 0 ? 1 + m.port : (m.hostOnly ? 1 : 0);
  }

  static EditorMidiMessage onWay(size_t way, uint8_t status, uint8_t data1) {
    EditorMidiMessage m;
    m.status = status;
    m.data1 = data1;
    m.hostOnly = way > 0;
    m.port = way > 1 ? static_cast<uint32_t>(way - 1) : 0;
    return m;
  }

  // Whether `a` is due before `b`.
  static bool earlier(const Entry& a, const Entry& b) {
    return a.at < b.at || (a.at == b.at && a.arrival < b.arrival);
  }

  // Hands a message over; false when it was not taken. An `emit` without a
  // result takes everything.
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

  // Sends the message out of the queue behind what was due before it, or puts it
  // to those that wait. False when it was not taken.
  template <class Emit>
  bool takeNext(int64_t position, uint32_t released, Emit& emit) {
    // The first message of a new editor: the old one is gone.
    if (next_.editor != editor_ && !end(next_.editor, emit)) return false;
    // What waits of an editor that has gone is dropped.
    const bool isGone = next_.editor < released;
    if (!next_.timed) {
      if (!isGone && !takeDue(position, next_.at, emit)) return false;
      return send(next_.message, 0, emit);
    }
    if (isGone) {
      forget();
    } else {
      wait(next_);
    }
    return true;
  }

  // Sends what is due before the sample position `until` with the block at
  // `position`. False when some of it was not taken.
  template <class Emit>
  bool takeDue(int64_t position, int64_t until, Emit& emit) {
    while (numWaiting_ > 0 && waiting_[0].at < until) {
      const int64_t offset = waiting_[0].at - position;
      if (!send(waiting_[0].message,
                offset > 0 ? static_cast<uint32_t>(offset) : 0, emit)) {
        return false;
      }
      if (offset < 0) late_.fetch_add(1, std::memory_order_relaxed);
      popFirst();
      forget();
    }
    return true;
  }

  // Ends the editor before `next`: what it left waiting, then its notes, word
  // by word of the set, then its pedals. False when some of them were not taken;
  // the next call goes on with them.
  template <class Emit>
  bool end(uint32_t next, Emit& emit) {
    for (uint32_t i = 0; i < numWaiting_; ++i) forget();
    numWaiting_ = 0;
    for (size_t way = 0; way < ways_; ++way) {
      for (size_t word = 0; word < kWordsPerWay; ++word) {
        uint64_t& bits = held_[way * kWordsPerWay + word];
        for (size_t bit = 0; bits != 0 && bit < 64; ++bit) {
          if ((bits >> bit & 1) == 0) continue;
          const size_t key = word * 64 + bit;
          if (!isTaken(onWay(way, static_cast<uint8_t>(0x80 | (key / 128)),
                             static_cast<uint8_t>(key % 128)),
                       0u, emit)) {
            return false;
          }
          bits &= ~(uint64_t{1} << bit);
        }
      }
    }
    for (size_t way = 0; way < ways_; ++way) {
      for (uint8_t channel = 0; sustained_[way] != 0 && channel < 16; ++channel) {
        if ((sustained_[way] >> channel & 1) == 0) continue;
        if (!isTaken(onWay(way, static_cast<uint8_t>(0xB0 | channel), kSustain), 0u,
                     emit)) {
          return false;
        }
        sustained_[way] = static_cast<uint16_t>(sustained_[way] & ~(1u << channel));
      }
    }
    editor_ = next;
    return true;
  }

  void follow(const EditorMidiMessage& message) AUD_PLUGIN_NONBLOCKING;
  void wait(Entry entry) AUD_PLUGIN_NONBLOCKING;
  void popFirst() AUD_PLUGIN_NONBLOCKING;
  void forget() { timed_.fetch_sub(1, std::memory_order_release); }
  void allocate(uint32_t outputs);

  uint32_t outputs_ = 0;
  uint32_t capacity_ = kMaxWaiting;
  size_t ways_ = 2;
  std::unique_ptr<AudSpscQueue<Entry>> queue_;
  std::atomic<uint64_t> refused_{0};
  std::atomic<uint64_t> late_{0};
  // The timed messages in the queue and in the list.
  std::atomic<uint32_t> timed_{0};
  std::atomic<uint32_t> released_{0};

  // Realtime thread: the messages that wait, a heap by their time and arrival;
  // the editor that plays, and the notes and pedals it holds on each way.
  std::unique_ptr<Entry[]> waiting_;
  uint32_t numWaiting_ = 0;
  uint64_t arrivals_ = 0;
  // The message out of the queue that is next, while the host did not take it.
  Entry next_;
  bool hasNext_ = false;
  uint32_t editor_ = 0;
  std::unique_ptr<uint64_t[]> held_;
  std::unique_ptr<uint16_t[]> sustained_;
};

}  // namespace aud_plugin

#endif  // AUD_PLUGIN_EDITOR_MIDI_HPP
