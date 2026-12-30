// @license
// Copyright (c) Audanika. All Rights Reserved.
//
// Use of this source code is governed by terms that can be
// found in the LICENSE file in the root of this package.

// The ring of the second MIDI input (aud_plugin_remote.hpp).

#include "aud_plugin_remote.hpp"

#include <atomic>
#include <thread>
#include <vector>

#include "aud_plugin_harness.hpp"

using namespace aud_plugin;
using aud_plugin_test::expectEqual;
using aud_plugin_test::group;
using aud_plugin_test::test;

namespace {

RemoteEvent note(uint8_t key, int64_t at) {
  RemoteEvent event;
  event.bytes[0] = 0x90;
  event.bytes[1] = key;
  event.bytes[2] = 100;
  event.size = 3;
  event.at = at;
  return event;
}

}  // namespace

int main() {
  group("the ring", [] {
    test("hands the messages on in the order they came", [] {
      RemoteMidi remote;
      remote.push(note(60, 10));
      remote.push(note(61, 5));
      std::vector<RemoteEvent> events;
      remote.take(&events);
      expectEqual(events.size(), size_t{2});
      expectEqual(static_cast<int>(events[0].bytes[1]), 60);
      expectEqual(events[1].at, int64_t{5});
      events.clear();
      remote.take(&events);
      expectEqual(events.empty(), true);
    });
    test("counts what finds no room", [] {
      RemoteMidi remote;
      for (uint32_t i = 0; i < RemoteMidi::kCapacity; ++i) {
        expectEqual(remote.push(note(60, i)), true);
      }
      expectEqual(remote.push(note(60, 0)), false);
      expectEqual(remote.push(note(60, 0)), false);
      expectEqual(remote.lost(), uint64_t{2});
      std::vector<RemoteEvent> events;
      remote.take(&events);
      expectEqual(events.size(), size_t{RemoteMidi::kCapacity});
      expectEqual(remote.push(note(60, 0)), true);
    });
    test("passes from the realtime thread to a reader", [] {
      RemoteMidi remote;
      std::atomic<bool> done{false};
      uint64_t refused = 0;
      std::thread audio([&] {
        for (int i = 0; i < 100000; ++i) {
          while (!remote.push(note(static_cast<uint8_t>(i % 128), i))) {
            ++refused;
            std::this_thread::yield();
          }
        }
        done = true;
      });
      std::vector<RemoteEvent> events;
      while (!done || events.size() < 100000) {
        remote.take(&events);
        std::this_thread::yield();
      }
      audio.join();
      bool ordered = true;
      for (size_t i = 0; i < events.size(); ++i) ordered = ordered && events[i].at == int64_t(i);
      expectEqual(ordered, true);
      expectEqual(events.size(), size_t{100000});
      expectEqual(remote.lost(), refused);
    });
  });
  return aud_plugin_test::finish();
}
