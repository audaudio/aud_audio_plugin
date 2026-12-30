// @license
// Copyright (c) Audanika. All Rights Reserved.
//
// Use of this source code is governed by terms that can be
// found in the LICENSE file in the root of this package.

#include "aud_plugin_editor_midi.hpp"

#include <algorithm>

#include "aud_plugin_midi.hpp"
#include "aud_plugin_ports.hpp"

namespace aud_plugin {

namespace {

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
EditorMidi::EditorMidi() { prepare(0); }

// .............................................................................
void EditorMidi::prepare(uint32_t ports) {
  ports_ = std::min(ports, kMaxMidiPorts);
  maxWaiting_ = std::max(kMaxWaiting, ports_ * kWaitingPerPort);
  // What is on its way to the next block, timed messages included.
  queue_ = std::make_unique<AudSpscQueue<Entry>>(2 * size_t{maxWaiting_});
  waiting_ = std::make_unique<Entry[]>(maxWaiting_);
  numWays_ = 2 + size_t{ports_};
  held_ = std::make_unique<Held[]>(numWays_);
}

// .............................................................................
bool EditorMidi::play(const std::vector<uint8_t>& bytes,
                      std::optional<int64_t> at, bool hostOnly,
                      int64_t position, double sampleRate, uint32_t port) {
  const double latest = static_cast<double>(position) + kMaxAhead * sampleRate;
  const bool isTooFar = at && static_cast<double>(*at) > latest;
  bool all = true;
  const auto refuse = [&] {
    refused_.fetch_add(1, std::memory_order_relaxed);
    all = false;
  };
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
    entry.message.hostOnly = hostOnly || port > 0;
    entry.message.port = static_cast<uint8_t>(port);
    entry.timed = at.has_value();
    entry.at = at.value_or(0);
    entry.editor = released_.load(std::memory_order_relaxed);
    i += 1 + count;
    if (port > ports_) {
      refuse();
      continue;
    }
    if (entry.timed) {
      const bool isEnd = ends(entry.message);
      if (isTooFar) {
        if (!isEnd) {
          refuse();
          continue;
        }
        all = false;
        entry.at = static_cast<int64_t>(latest);
      }
      if (timed_.load(std::memory_order_acquire) >=
          (isEnd ? maxWaiting_ : maxWaiting_ / 2)) {
        refuse();
        continue;
      }
      timed_.fetch_add(1, std::memory_order_relaxed);
    }
    if (!queue_->push(entry)) {
      if (entry.timed) forget();
      refuse();
    }
  }
  return all;
}

// .............................................................................
void EditorMidi::release() { released_.fetch_add(1, std::memory_order_release); }

// Keeps held_ in step with a message that sounds.
void EditorMidi::follow(const EditorMidiMessage& m) AUD_PLUGIN_NONBLOCKING {
  Held& held = held_[wayOf(m)];
  const uint32_t channel = m.status & 0x0F;
  uint64_t& keys = held.keys[channel][m.data1 / 64];
  const uint64_t key = uint64_t{1} << (m.data1 % 64);
  const auto pedal = static_cast<uint16_t>(1u << channel);
  switch (m.status & 0xF0) {
    case 0x90:
      keys = m.data2 > 0 ? keys | key : keys & ~key;
      break;
    case 0x80:
      keys &= ~key;
      break;
    case 0xB0:
      // All sound off, all notes off.
      if (m.data1 == 120 || m.data1 == 123) {
        held.keys[channel][0] = held.keys[channel][1] = 0;
      }
      if (m.data1 == kSustain && m.data2 >= 64) {
        held.pedals = static_cast<uint16_t>(held.pedals | pedal);
      } else if (m.data1 == kSustain || m.data1 == 121) {
        held.pedals = static_cast<uint16_t>(held.pedals & ~pedal);
      }
      break;
    default:
      break;
  }
}

// Whether `a` is due behind `b`: later, or at the same time and arrived after
// it. The count of arrivals may start again.
bool EditorMidi::isLater(const Entry& a, const Entry& b) {
  return a.at != b.at ? a.at > b.at : static_cast<int32_t>(a.order - b.order) > 0;
}

// Puts a message into the heap.
void EditorMidi::wait(const Entry& entry) AUD_PLUGIN_NONBLOCKING {
  Entry& last = waiting_[numWaiting_++];
  last = entry;
  last.order = nextOrder_++;
  std::push_heap(waiting_.get(), waiting_.get() + numWaiting_, isLater);
}

// Takes the message that is due first.
EditorMidi::Entry EditorMidi::pop() AUD_PLUGIN_NONBLOCKING {
  std::pop_heap(waiting_.get(), waiting_.get() + numWaiting_, isLater);
  return waiting_[--numWaiting_];
}

}  // namespace aud_plugin
