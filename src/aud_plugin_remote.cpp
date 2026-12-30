// @license
// Copyright (c) Audanika. All Rights Reserved.
//
// Use of this source code is governed by terms that can be
// found in the LICENSE file in the root of this package.

#include "aud_plugin_remote.hpp"

#include <algorithm>

namespace aud_plugin {

// #############################################################################
RemoteMidi::RemoteMidi() : ring_(kCapacity) {}

// .............................................................................
bool RemoteMidi::push(const RemoteEvent& event) AUD_PLUGIN_NONBLOCKING {
  if (ring_.push(event)) {
    ++pushed_;
    return true;
  }
  lost_.fetch_add(1, std::memory_order_relaxed);
  return false;
}

// .............................................................................
bool RemoteMidi::publish() AUD_PLUGIN_NONBLOCKING {
  if (published_.load(std::memory_order_relaxed) == pushed_) return false;
  published_.store(pushed_, std::memory_order_release);
  return true;
}

// .............................................................................
void RemoteMidi::take(std::vector<RemoteEvent>* events) {
  const auto first = static_cast<std::ptrdiff_t>(events->size());
  const uint64_t published = published_.load(std::memory_order_acquire);
  RemoteEvent event;
  while (taken_ < published && ring_.pop(event)) {
    ++taken_;
    events->push_back(event);
  }
  std::stable_sort(events->begin() + first, events->end(),
                   [](const RemoteEvent& a, const RemoteEvent& b) { return a.at < b.at; });
}

}  // namespace aud_plugin
