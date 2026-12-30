// @license
// Copyright (c) Audanika. All Rights Reserved.
//
// Use of this source code is governed by terms that can be
// found in the LICENSE file in the root of this package.

#include "aud_plugin_remote.hpp"

namespace aud_plugin {

// #############################################################################
RemoteMidi::RemoteMidi() : ring_(kCapacity) {}

// .............................................................................
bool RemoteMidi::push(const RemoteEvent& event) AUD_PLUGIN_NONBLOCKING {
  if (ring_.push(event)) return true;
  lost_.fetch_add(1, std::memory_order_relaxed);
  return false;
}

// .............................................................................
void RemoteMidi::take(std::vector<RemoteEvent>* events) {
  RemoteEvent event;
  while (ring_.pop(event)) events->push_back(event);
}

}  // namespace aud_plugin
