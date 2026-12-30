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
    test("hands the messages of whole blocks on by their time", [] {
      RemoteMidi remote;
      // A host hands over the controllers of a block first.
      remote.push(note(60, 1030));
      remote.push(note(61, 1200));
      remote.push(note(62, 1030));
      remote.push(note(63, 1000));
      std::vector<RemoteEvent> events;
      // Not a part of a block.
      remote.take(&events);
      expectEqual(events.empty(), true);
      expectEqual(remote.publish(), true);
      expectEqual(remote.publish(), false);
      remote.push(note(64, 1300));
      remote.take(&events);
      std::vector<int> keys;
      for (const RemoteEvent& event : events) keys.push_back(event.bytes[1]);
      expectEqual(keys, std::vector<int>({63, 60, 62, 61}));
      expectEqual(events[0].at, int64_t{1000});
      // Behind those that are there already.
      remote.publish();
      remote.take(&events);
      expectEqual(events.size(), size_t{5});
      expectEqual(events[4].at, int64_t{1300});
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
      remote.publish();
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
            remote.publish();
            std::this_thread::yield();
          }
          if (i % 10 == 9) remote.publish();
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
