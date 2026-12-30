// @license
// Copyright (c) Audanika. All Rights Reserved.
//
// Use of this source code is governed by terms that can be
// found in the LICENSE file in the root of this package.

#include "aud_plugin_remote.hpp"

#include <algorithm>
#include <utility>

#include "aud_plugin_midi.hpp"

namespace aud_plugin {

using aud::Json;

// #############################################################################
RemoteMidi::RemoteMidi() : queue_(kCapacity) {}

// .............................................................................
void RemoteMidi::push(const AudEvent& event,
                      int64_t position) AUD_PLUGIN_NONBLOCKING {
  const uint32_t word = event.words[0];
  RemoteMessage message;
  message.at = position + event.sample_offset;
  message.status = static_cast<uint8_t>(word >> 16);
  message.data1 = static_cast<uint8_t>(word >> 8 & 0x7F);
  message.data2 = static_cast<uint8_t>(word & 0x7F);
  if (queue_.push(message)) {
    ++pushed_;
  } else {
    lost_.fetch_add(1, std::memory_order_relaxed);
  }
}

// .............................................................................
bool RemoteMidi::publish() AUD_PLUGIN_NONBLOCKING {
  if (published_.load(std::memory_order_relaxed) == pushed_) return false;
  published_.store(pushed_, std::memory_order_release);
  return true;
}

// .............................................................................
std::vector<RemoteMessage> RemoteMidi::take() {
  std::vector<RemoteMessage> messages;
  RemoteMessage message;
  const uint64_t published = published_.load(std::memory_order_acquire);
  while (taken_ < published && queue_.pop(message)) {
    ++taken_;
    messages.push_back(message);
  }
  // A host hands over the controllers of a block apart from its notes.
  std::stable_sort(messages.begin(), messages.end(),
                   [](const RemoteMessage& a, const RemoteMessage& b) {
                     return a.at < b.at;
                   });
  return messages;
}

// #############################################################################
Json remoteMidiJson(const std::vector<RemoteMessage>& messages) {
  Json events = Json::ofArray();
  for (const RemoteMessage& message : messages) {
    Json bytes = Json::ofArray();
    bytes.push(Json::ofNumber(message.status));
    bytes.push(Json::ofNumber(message.data1));
    if (midiDataBytes(message.status) == 2) {
      bytes.push(Json::ofNumber(message.data2));
    }
    Json event = Json::ofObject();
    event.set("bytes", std::move(bytes));
    event.set("at", Json::ofNumber(static_cast<double>(message.at)));
    events.push(std::move(event));
  }
  Json json = Json::ofObject();
  json.set("type", Json::ofString("remoteMidi"));
  json.set("events", std::move(events));
  return json;
}

}  // namespace aud_plugin
