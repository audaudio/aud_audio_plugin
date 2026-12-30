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
// Several sources of an editor may play one further output, e.g. an arpeggiator
// and a keyboard. A message that names its source goes through the rules of its
// output (NoteMergeRules), so that a tone several of them play leaves once: with
// the first note on and the last note off. They count a message when it sounds,
// not when it was sent. One without a source leaves as it came.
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
#include <vector>

#include "aud_graph_note_merge_rules.hpp"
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
  // Who plays that output, 0 to 63; none for a message past its rules.
  std::optional<uint8_t> source;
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
  // The sources a further output tells apart.
  static constexpr uint32_t kSources = 64;

  // ...........................................................................
  // How far ahead a message may be timed, in seconds.
  static constexpr double kMaxAhead = 10;

  // ...........................................................................
  // Room for an instance without further outputs.
  EditorMidi();

  // ...........................................................................
  // [non-realtime] Makes room for `outputs` further outputs: the places that
  // wait, the queue, the held notes and the rules of each. Before the first block and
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
  // sends them to that output only. A `source` below kSources plays that output
  // by its rules, one beyond is refused; without a port it does not count.
  bool play(const std::vector<uint8_t>& bytes, std::optional<int64_t> at,
            bool hostOnly, int64_t position, double sampleRate,
            uint32_t port = 0, std::optional<uint32_t> source = std::nullopt);

  // ...........................................................................
  // [non-realtime] Says on which channels of the output `port` a note on of a
  // tone that sounds strikes it again, bit n for MIDI channel n + 1; on the
  // others it is dropped. It holds for what is played afterwards at once and for
  // what sounds afterwards, until the editor goes; without it every channel
  // strikes again. False for an output the instance does not have, and when the
  // queue is full.
  bool setRetrigger(uint32_t port, uint16_t channels);

  // ...........................................................................
  // [non-realtime] The editor goes: with the next block what waits is dropped
  // and what it holds ends, notes and sustain pedals. What is played afterwards belongs to the next one.
  void release();

  // ...........................................................................
  // [realtime] Hands the messages of the block of `frames` frames at
  // `position` to `emit(message, offset)`, ordered by their offsets, and
  // those of one time in the order they were played.
  template <class Emit>
  void take(int64_t position, uint32_t frames, Emit emit) AUD_PLUGIN_NONBLOCKING {
    const uint32_t released = released_.load(std::memory_order_acquire);
    Entry entry;
    while (queue_->pop(entry)) {
      // The first message of a new editor: the old one is gone.
      if (entry.editor != editor_) end(entry.editor, emit);
      if (entry.isSwitch) {
        merges_[entry.message.port - 1].retrigger = entry.channels;
      } else if (!entry.timed) {
        play(entry.message, 0, emit);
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
    uint32_t late = 0;
    while (numWaiting_ > 0 &&
           waiting_[0].at < position + static_cast<int64_t>(frames)) {
      const Entry due = waiting_[0];
      popFirst();
      forget();
      const int64_t offset = due.at - position;
      if (offset < 0) ++late;
      play(due.message, offset > 0 ? static_cast<uint32_t>(offset) : 0, emit);
    }
    if (late > 0) late_.fetch_add(late, std::memory_order_relaxed);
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
    // Sets the channels that strike again at the output of `message`.
    bool isSwitch = false;
    uint16_t channels = 0;
  };

  // What several sources play at one further output.
  struct Merge {
    aud::NoteMergeRules rules;
    uint32_t retrigger = kEveryChannel;
  };

  // The ways a note sounds on: the graph, the first output alone, then each
  // further output. Per way 16 channels of 128 keys, in words of 64 bits.
  static constexpr size_t kKeys = 16 * 128;
  static constexpr size_t kWordsPerWay = kKeys / 64;
  static constexpr uint8_t kSustain = 64;
  static constexpr uint16_t kEveryChannel = 0xFFFF;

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

  // Sends a message, by the rules of its output if it names a source.
  template <class Emit>
  void play(const EditorMidiMessage& message, uint32_t offset, Emit& emit) {
    if (message.port == 0 || !message.source) {
      send(message, offset, emit);
      return;
    }
    Merge& merge = merges_[message.port - 1];
    const uint32_t word =
        aud_ump_midi1_word(0, message.status, message.data1, message.data2);
    const bool taken = merge.rules.take(
        *message.source, &word, merge.retrigger,
        [&](const uint32_t* words, uint32_t) {
          EditorMidiMessage left = message;
          left.status = static_cast<uint8_t>(words[0] >> 16);
          left.data1 = static_cast<uint8_t>(aud_ump_midi1_data1(words[0]));
          left.data2 = static_cast<uint8_t>(aud_ump_midi1_data2(words[0]));
          send(left, offset, emit);
        });
    if (!taken) refused_.fetch_add(1, std::memory_order_relaxed);
  }

  template <class Emit>
  void send(const EditorMidiMessage& message, uint32_t offset, Emit& emit) {
    follow(message);
    emit(message, offset);
  }

  // Ends the editor before `next`: what it left waiting, then its notes, word
  // by word of the set, then its pedals.
  template <class Emit>
  void end(uint32_t next, Emit& emit) {
    for (uint32_t i = 0; i < numWaiting_; ++i) forget();
    numWaiting_ = 0;
    for (size_t way = 0; way < ways_; ++way) {
      for (size_t word = 0; word < kWordsPerWay; ++word) {
        uint64_t& bits = held_[way * kWordsPerWay + word];
        for (size_t bit = 0; bits != 0 && bit < 64; ++bit) {
          if ((bits >> bit & 1) == 0) continue;
          bits &= ~(uint64_t{1} << bit);
          const size_t key = word * 64 + bit;
          emit(onWay(way, static_cast<uint8_t>(0x80 | (key / 128)),
                     static_cast<uint8_t>(key % 128)),
               0u);
        }
      }
    }
    for (size_t way = 0; way < ways_; ++way) {
      for (uint8_t channel = 0; sustained_[way] != 0 && channel < 16; ++channel) {
        if ((sustained_[way] >> channel & 1) == 0) continue;
        sustained_[way] = static_cast<uint16_t>(sustained_[way] & ~(1u << channel));
        EditorMidiMessage up = onWay(way, static_cast<uint8_t>(0xB0 | channel), kSustain);
        emit(up, 0u);
      }
    }
    // What the sources held has ended above, from what left the outputs.
    for (uint32_t port = 0; port < outputs_; ++port) {
      merges_[port].rules.clear();
      merges_[port].retrigger = kEveryChannel;
    }
    editor_ = next;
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
  uint32_t editor_ = 0;
  std::unique_ptr<uint64_t[]> held_;
  std::unique_ptr<uint16_t[]> sustained_;
  // The rules of each further output.
  std::unique_ptr<Merge[]> merges_;
};

}  // namespace aud_plugin

#endif  // AUD_PLUGIN_EDITOR_MIDI_HPP
