// @license
// Copyright (c) Audanika. All Rights Reserved.
//
// Use of this source code is governed by terms that can be
// found in the LICENSE file in the root of this package.

// The MIDI an editor plays (AudShellMidi) on its way to the block that plays
// it: at once with the next block, or at a sample position of the graph, for
// which it waits in a list the realtime thread owns. A message goes to the
// graph and to the host, or to the host only.
//
// The notes an editor holds are known where they sound, on the realtime
// thread. An editor that goes leaves with release(): first what waits is
// dropped, then the held notes end, each on the way it was sent. The other
// order would let a waiting note start behind its end.

#ifndef AUD_PLUGIN_EDITOR_MIDI_HPP
#define AUD_PLUGIN_EDITOR_MIDI_HPP

#include <atomic>
#include <bitset>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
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
};

// #############################################################################
// The messages of the editors of one instance; see above. One thread at a time
// calls play() and release(), the realtime thread take().
class EditorMidi {
 public:
  // ...........................................................................
  // The most messages that wait for their time. The second half is for what
  // ends a note or lifts the pedal, which must find room behind all others.
  static constexpr uint32_t kMaxWaiting = 1024;

  // ...........................................................................
  // How far ahead a message may be timed, in seconds.
  static constexpr double kMaxAhead = 10;

  // ...........................................................................
  EditorMidi();

  // ...........................................................................
  // [non-realtime] Plays the channel voice messages in `bytes`; a data byte
  // without its status and system messages are passed over. `at` is a sample
  // position of the graph, whose next block starts at `position`; without one
  // they play at once, as does what is late. False when some were refused:
  // the queue is full, or the time is more than kMaxAhead away. What ends a note
  // or lifts the pedal is not refused for its time, it comes earlier: the note
  // would never end.
  bool play(const std::vector<uint8_t>& bytes, std::optional<int64_t> at,
            bool hostOnly, int64_t position, double sampleRate);

  // ...........................................................................
  // [non-realtime] The editor goes: with the next block what waits is dropped
  // and what it holds ends, notes and sustain pedals. What is played afterwards belongs to the next one.
  void release();

  // ...........................................................................
  // [realtime] Hands the messages of the block of `frames` frames at
  // `position` to `emit(message, offset)`, ordered by their offsets.
  template <class Emit>
  void take(int64_t position, uint32_t frames, Emit emit) AUD_PLUGIN_NONBLOCKING {
    const uint32_t released = released_.load(std::memory_order_acquire);
    Entry entry;
    while (queue_.pop(entry)) {
      // The first message of a new editor: the old one is gone.
      if (entry.editor != editor_) end(entry.editor, emit);
      if (!entry.timed) {
        send(entry.message, 0, emit);
      } else if (entry.editor < released) {
        // It would only wait to be dropped below.
        forget();
      } else {
        wait(entry);
      }
    }
    // An editor may have gone since `released` was read; its successor's
    // messages have ended it above.
    if (editor_ < released) end(released, emit);
    uint32_t due = 0;
    while (due < numWaiting_ &&
           waiting_[due].at < position + static_cast<int64_t>(frames)) {
      const int64_t offset = waiting_[due].at - position;
      send(waiting_[due].message,
           offset > 0 ? static_cast<uint32_t>(offset) : 0, emit);
      ++due;
      forget();
    }
    drop(due);
  }

 private:
  struct Entry {
    EditorMidiMessage message;
    bool timed = false;
    int64_t at = 0;
    // The number of editors that went before the one that played it.
    uint32_t editor = 0;
  };

  // Both ways, 16 channels, 128 keys.
  static constexpr size_t kNotes = 2 * 16 * 128;
  static constexpr size_t kChannels = 2 * 16;
  static constexpr uint8_t kSustain = 64;

  template <class Emit>
  void send(const EditorMidiMessage& message, uint32_t offset, Emit& emit) {
    follow(message);
    emit(message, offset);
  }

  // Ends the editor before `next`: what it left waiting, then its notes.
  template <class Emit>
  void end(uint32_t next, Emit& emit) {
    for (uint32_t i = 0; i < numWaiting_; ++i) forget();
    numWaiting_ = 0;
    for (size_t note = 0; note < kNotes && held_.any(); ++note) {
      if (!held_.test(note)) continue;
      held_.reset(note);
      EditorMidiMessage off;
      off.status = static_cast<uint8_t>(0x80 | (note / 128 % 16));
      off.data1 = static_cast<uint8_t>(note % 128);
      off.hostOnly = note >= kNotes / 2;
      emit(off, 0u);
    }
    for (size_t channel = 0; channel < kChannels && sustained_.any(); ++channel) {
      if (!sustained_.test(channel)) continue;
      sustained_.reset(channel);
      EditorMidiMessage up;
      up.status = static_cast<uint8_t>(0xB0 | (channel % 16));
      up.data1 = kSustain;
      up.hostOnly = channel >= kChannels / 2;
      emit(up, 0u);
    }
    editor_ = next;
  }

  void follow(const EditorMidiMessage& message) AUD_PLUGIN_NONBLOCKING;
  void wait(const Entry& entry) AUD_PLUGIN_NONBLOCKING;
  void drop(uint32_t count) AUD_PLUGIN_NONBLOCKING;
  void forget() { timed_.fetch_sub(1, std::memory_order_release); }

  AudSpscQueue<Entry> queue_;
  // The timed messages in the queue and in the list.
  std::atomic<uint32_t> timed_{0};
  std::atomic<uint32_t> released_{0};

  // Realtime thread: the messages that wait, by their time; the editor that
  // plays, and the notes and pedals it holds.
  std::unique_ptr<Entry[]> waiting_;
  uint32_t numWaiting_ = 0;
  uint32_t editor_ = 0;
  std::bitset<kNotes> held_;
  std::bitset<kChannels> sustained_;
};

}  // namespace aud_plugin

#endif  // AUD_PLUGIN_EDITOR_MIDI_HPP
