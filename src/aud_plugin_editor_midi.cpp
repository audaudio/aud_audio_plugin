// @license
// Copyright (c) Audanika. All Rights Reserved.
//
// Use of this source code is governed by terms that can be
// found in the LICENSE file in the root of this package.

#include "aud_plugin_editor_midi.hpp"

#include <algorithm>

#include "aud_plugin_midi.hpp"

namespace aud_plugin {

namespace {

// The messages on their way to the next block, timed ones included.
constexpr size_t kQueue = 2 * EditorMidi::kMaxWaiting;

// Whether a message ends notes or lifts the sustain pedal.
bool ends(const EditorMidiMessage& m) {
  switch (m.status & 0xF0) {
    case 0x80:
      return true;
    case 0x90:
      return m.data2 == 0;
    case 0xB0:
      return (m.data1 == 64 && m.data2 < 64) || (m.data1 >= 120 && m.data1 <= 123);
    default:
      return false;
  }
}

}  // namespace

// #############################################################################
EditorMidi::EditorMidi()
    : queue_(kQueue), waiting_(std::make_unique<Entry[]>(kMaxWaiting)) {}

// .............................................................................
bool EditorMidi::play(const std::vector<uint8_t>& bytes,
                      std::optional<int64_t> at, bool hostOnly,
                      int64_t position, double sampleRate) {
  const double latest = static_cast<double>(position) + kMaxAhead * sampleRate;
  const bool isTooFar = at && static_cast<double>(*at) > latest;
  bool all = true;
  size_t i = 0;
  while (i < bytes.size()) {
    const uint32_t count = midiDataBytes(bytes[i]);
    if (count == 0) {
      ++i;
      continue;
    }
    // A message cut off at the end.
    if (i + count >= bytes.size()) break;
    Entry entry;
    entry.message.status = bytes[i];
    entry.message.data1 = bytes[i + 1] & 0x7F;
    entry.message.data2 = count == 2 ? bytes[i + 2] & 0x7F : 0;
    entry.message.hostOnly = hostOnly;
    entry.timed = at.has_value();
    entry.at = at.value_or(0);
    entry.editor = released_.load(std::memory_order_relaxed);
    i += 1 + count;
    if (entry.timed) {
      const bool isEnd = ends(entry.message);
      if (isTooFar) {
        all = false;
        if (!isEnd) continue;
        entry.at = static_cast<int64_t>(latest);
      }
      if (timed_.load(std::memory_order_acquire) >=
          (isEnd ? kMaxWaiting : kMaxWaiting / 2)) {
        all = false;
        continue;
      }
      timed_.fetch_add(1, std::memory_order_relaxed);
    }
    if (!queue_.push(entry)) {
      if (entry.timed) forget();
      all = false;
    }
  }
  return all;
}

// .............................................................................
void EditorMidi::release() { released_.fetch_add(1, std::memory_order_release); }

// Keeps held_ in step with a message that sounds.
void EditorMidi::follow(const EditorMidiMessage& m) AUD_PLUGIN_NONBLOCKING {
  const size_t channel =
      (m.hostOnly ? kNotes / 2 : 0) + static_cast<size_t>(m.status & 0x0F) * 128;
  switch (m.status & 0xF0) {
    case 0x90:
      held_.set(channel + m.data1, m.data2 > 0);
      break;
    case 0x80:
      held_.reset(channel + m.data1);
      break;
    case 0xB0:
      // All sound off, all notes off.
      if (m.data1 == 120 || m.data1 == 123) {
        for (size_t key = 0; key < 128; ++key) held_.reset(channel + key);
      }
      if (m.data1 == kSustain) sustained_.set(channel / 128, m.data2 >= 64);
      if (m.data1 == 121) sustained_.reset(channel / 128);
      break;
    default:
      break;
  }
}

// Puts a message behind those of the same time or an earlier one.
void EditorMidi::wait(const Entry& entry) AUD_PLUGIN_NONBLOCKING {
  uint32_t place = numWaiting_;
  while (place > 0 && waiting_[place - 1].at > entry.at) {
    waiting_[place] = waiting_[place - 1];
    --place;
  }
  waiting_[place] = entry;
  ++numWaiting_;
}

// Takes the first `count` messages out of the list.
void EditorMidi::drop(uint32_t count) AUD_PLUGIN_NONBLOCKING {
  if (count == 0) return;
  std::copy(waiting_.get() + count, waiting_.get() + numWaiting_,
            waiting_.get());
  numWaiting_ -= count;
}

}  // namespace aud_plugin
