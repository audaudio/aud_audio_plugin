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
EditorMidi::EditorMidi() { allocate(0); }

// .............................................................................
void EditorMidi::prepare(uint32_t outputs) {
  if (outputs != outputs_) allocate(outputs);
}

void EditorMidi::allocate(uint32_t outputs) {
  outputs_ = outputs;
  capacity_ = std::max(kMaxWaiting, kWaitingPerOutput * outputs);
  ways_ = 2 + static_cast<size_t>(outputs);
  // The messages on their way to the next block, timed ones included.
  queue_ = std::make_unique<AudSpscQueue<Entry>>(2 * size_t{capacity_});
  waiting_ = std::make_unique<Entry[]>(capacity_);
  held_ = std::make_unique<uint64_t[]>(ways_ * kWordsPerWay);
  sustained_ = std::make_unique<uint16_t[]>(ways_);
  merges_ = std::make_unique<Merge[]>(outputs);
  numWaiting_ = 0;
}

// .............................................................................
bool EditorMidi::play(const std::vector<uint8_t>& bytes,
                      std::optional<int64_t> at, bool hostOnly,
                      int64_t position, double sampleRate, uint32_t port,
                      std::optional<uint32_t> source) {
  const double latest = static_cast<double>(position) + kMaxAhead * sampleRate;
  const bool isTooFar = at && static_cast<double>(*at) > latest;
  uint64_t refused = 0;
  // An output the instance does not have, or a source it does not tell apart.
  if (port > outputs_ || (port > 0 && source && *source >= kSources)) {
    for (size_t i = 0; i < bytes.size(); ++i) {
      const uint32_t count = midiDataBytes(bytes[i]);
      if (count == 0) continue;
      if (i + count >= bytes.size()) break;
      ++refused;
      i += count;
    }
    refused_.fetch_add(std::max<uint64_t>(refused, 1), std::memory_order_relaxed);
    return false;
  }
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
    entry.message.port = port;
    if (port > 0 && source) entry.message.source = static_cast<uint8_t>(*source);
    entry.timed = at.has_value();
    entry.at = at.value_or(0);
    entry.editor = released_.load(std::memory_order_relaxed);
    i += 1 + count;
    if (entry.timed) {
      const bool isEnd = ends(entry.message);
      if (isTooFar) {
        ++refused;
        if (!isEnd) continue;
        entry.at = static_cast<int64_t>(latest);
      }
      if (timed_.load(std::memory_order_acquire) >=
          (isEnd ? capacity_ : capacity_ / 2)) {
        ++refused;
        continue;
      }
      timed_.fetch_add(1, std::memory_order_relaxed);
    }
    if (!queue_->push(entry)) {
      if (entry.timed) forget();
      ++refused;
    }
  }
  if (refused > 0) refused_.fetch_add(refused, std::memory_order_relaxed);
  return refused == 0;
}

// .............................................................................
bool EditorMidi::setRetrigger(uint32_t port, uint16_t channels) {
  if (port == 0 || port > outputs_) return false;
  Entry entry;
  entry.isSwitch = true;
  entry.channels = channels;
  entry.message.port = port;
  entry.editor = released_.load(std::memory_order_relaxed);
  return queue_->push(entry);
}

// .............................................................................
void EditorMidi::release() { released_.fetch_add(1, std::memory_order_release); }

// Keeps the held notes and pedals of the way of a message that sounds in step
// with it.
void EditorMidi::follow(const EditorMidiMessage& m) AUD_PLUGIN_NONBLOCKING {
  const size_t w = way(m);
  if (w >= ways_) return;
  const size_t channel = static_cast<size_t>(m.status & 0x0F);
  uint64_t* keys = held_.get() + w * kWordsPerWay + channel * 2;
  const auto set = [keys](uint8_t key, bool on) {
    const uint64_t bit = uint64_t{1} << (key % 64);
    keys[key / 64] = on ? keys[key / 64] | bit : keys[key / 64] & ~bit;
  };
  const uint16_t pedal = static_cast<uint16_t>(1u << channel);
  switch (m.status & 0xF0) {
    case 0x90:
      set(m.data1, m.data2 > 0);
      break;
    case 0x80:
      set(m.data1, false);
      break;
    case 0xB0:
      // All sound off, all notes off.
      if (m.data1 == 120 || m.data1 == 123) keys[0] = keys[1] = 0;
      if (m.data1 == kSustain) {
        sustained_[w] = static_cast<uint16_t>(
            m.data2 >= 64 ? sustained_[w] | pedal : sustained_[w] & ~pedal);
      }
      if (m.data1 == 121) sustained_[w] = static_cast<uint16_t>(sustained_[w] & ~pedal);
      break;
    default:
      break;
  }
}

// Puts a message into the heap, behind those of its time that came before.
void EditorMidi::wait(Entry entry) AUD_PLUGIN_NONBLOCKING {
  if (numWaiting_ >= capacity_) {
    // play() keeps the count below the room; nothing gets here.
    forget();
    return;
  }
  entry.arrival = arrivals_++;
  uint32_t place = numWaiting_++;
  while (place > 0) {
    const uint32_t parent = (place - 1) / 2;
    if (!earlier(entry, waiting_[parent])) break;
    waiting_[place] = waiting_[parent];
    place = parent;
  }
  waiting_[place] = entry;
}

// Takes the first message out of the heap.
void EditorMidi::popFirst() AUD_PLUGIN_NONBLOCKING {
  const Entry last = waiting_[--numWaiting_];
  uint32_t place = 0;
  while (true) {
    uint32_t child = 2 * place + 1;
    if (child >= numWaiting_) break;
    if (child + 1 < numWaiting_ && earlier(waiting_[child + 1], waiting_[child])) {
      ++child;
    }
    if (!earlier(waiting_[child], last)) break;
    waiting_[place] = waiting_[child];
    place = child;
  }
  if (numWaiting_ > 0) waiting_[place] = last;
}

}  // namespace aud_plugin
