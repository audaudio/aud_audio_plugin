// @license
// Copyright (c) Audanika. All Rights Reserved.
//
// Use of this source code is governed by terms that can be
// found in the LICENSE file in the root of this package.

// The second MIDI input of an instance on its way to the editor
// (aud_plugin_remote.hpp), and what the session of an editor tells of MIDI that
// got lost (aud_plugin_graph.hpp).

#include "aud_plugin_remote.hpp"

#include <algorithm>
#include <chrono>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "aud_plugin_graph.hpp"
#include "aud_plugin_harness.hpp"
#include "aud_plugin_midi.hpp"

using namespace aud_plugin;
using aud::Json;
using aud_plugin_test::expectEqual;
using aud_plugin_test::group;
using aud_plugin_test::test;

namespace {

const char* const kDocument = R"({
  "schema": 1, "outputChannels": [2],
  "nodes": [{ "id": "out", "type": "aud.graph.mixer", 
              "inputChannels": [2, 2, 2, 2, 2, 2, 2, 2], "outputChannels": [2] }],
  "connections": [{ "from": "out", "to": "graph" }]
})";

constexpr uint32_t kFrames = 256;

using Clock = std::chrono::steady_clock;

std::string textOf(const Json& json) {
  std::string text;
  aud::writeJson(json, 0, &text);
  return text;
}

// An engine whose blocks the test renders.
struct Opened {
  Opened() {
    std::string error;
    if (!engine.open(kDocument, "", 48000, kFrames, &error) ||
        !engine.setActive(true)) {
      aud_plugin_test::fail("open: " + error, __FILE__, __LINE__);
    }
  }

  void render() {
    std::vector<float> left(kFrames), right(kFrames);
    float* outputs[] = {left.data(), right.data()};
    EngineBlock block;
    block.outputs = outputs;
    block.channels = 2;
    block.frames = kFrames;
    engine.render(block);
  }

  Engine engine;
};

// The far end of a session, with what it hears as text.
struct Editor {
  Editor(Engine& engine, int64_t version, const EditorMidi* midi = nullptr)
      : session(
            engine,
            [this](Json message) {
              std::lock_guard<std::mutex> lock(mutex);
              heard.push_back(textOf(message));
            },
            version, midi) {}

  // What it heard so far, after `wait` milliseconds.
  std::vector<std::string> after(int wait) {
    std::this_thread::sleep_for(std::chrono::milliseconds(wait));
    std::lock_guard<std::mutex> lock(mutex);
    return heard;
  }

  // Waits until it heard `count` messages; the milliseconds it took.
  double until(size_t count) {
    const auto start = Clock::now();
    double passed = 0;
    while (passed < 2000) {
      {
        std::lock_guard<std::mutex> lock(mutex);
        if (heard.size() >= count) break;
      }
      std::this_thread::sleep_for(std::chrono::microseconds(100));
      passed = std::chrono::duration<double, std::milli>(Clock::now() - start).count();
    }
    return passed;
  }

  std::mutex mutex;
  std::vector<std::string> heard;
  GraphSession session;
};

using Heard = std::vector<std::string>;

}  // namespace

int main() {
  group("RemoteMidi", [] {
    test("gives the messages by their time", [] {
      RemoteMidi remote;
      // A host hands over the controllers of a block first.
      remote.push(controlChangeEvent(0, 74, 10, 30), 1000);
      remote.push(controlChangeEvent(0, 74, 11, 200), 1000);
      remote.push(noteOnEvent(1, 60, 1, 30), 1000);
      remote.push(noteOffEvent(1, 60, 0, 0), 1000);
      // Not a part of a block.
      expectEqual(remote.take().size(), size_t{0});
      expectEqual(remote.publish(), true);
      expectEqual(remote.publish(), false);
      const std::vector<RemoteMessage> messages = remote.take();
      Heard heard;
      for (const RemoteMessage& m : messages) {
        heard.push_back(std::to_string(m.at) + ":" + std::to_string(m.status) + " " +
                        std::to_string(m.data1) + " " + std::to_string(m.data2));
      }
      expectEqual(heard, Heard({"1000:129 60 0", "1030:176 74 10", "1030:145 60 127",
                                "1200:176 74 11"}));
      expectEqual(remote.take().size(), size_t{0});
    });
    test("counts what finds no room", [] {
      RemoteMidi remote;
      for (size_t i = 0; i < RemoteMidi::kCapacity + 7; ++i) {
        remote.push(noteOnEvent(0, 60, 1, 0), 0);
      }
      remote.publish();
      expectEqual(remote.lost(), uint64_t{7});
      expectEqual(remote.take().size(), RemoteMidi::kCapacity);
      remote.push(noteOnEvent(0, 60, 1, 0), 0);
      remote.publish();
      expectEqual(remote.lost(), uint64_t{7});
      expectEqual(remote.take().size(), size_t{1});
    });
  });

  group("remoteMidiJson", [] {
    test("has the bytes a message has", [] {
      expectEqual(
          textOf(remoteMidiJson({{7, 0x90, 60, 100}, {9, 0xD3, 5, 0}, {9, 0xE0, 0, 64}})),
          std::string(R"({"type":"remoteMidi","events":[{"bytes":[144,60,100],"at":7},)"
                      R"({"bytes":[211,5],"at":9},{"bytes":[224,0,64],"at":9}]})"));
    });
  });

  group("an editor", [] {
    test("hears the second input with the frame it arrived at", [] {
      Opened opened;
      Editor editor(opened.engine, kPortsProtocolVersion);
      opened.render();
      opened.render();
      opened.engine.pushRemote(noteOnEvent(0, 60, 1, 0));
      opened.engine.pushRemote(noteOnEvent(0, 61, 1, 100));
      opened.engine.pushRemote(noteOnEvent(0, 62, 1, kFrames - 1));
      opened.engine.publishRemote();
      opened.render();
      editor.until(1);
      std::string heard;
      for (const std::string& text : editor.after(20)) heard += text;
      for (const char* at : {"\"at\":512}", "\"at\":612}", "\"at\":767}"}) {
        expectEqual(heard.find(at) != std::string::npos, true);
      }
    });
    test("hears it at once", [] {
      Opened opened;
      Editor editor(opened.engine, kPortsProtocolVersion);
      std::vector<double> waits;
      for (size_t i = 1; i <= 21; ++i) {
        opened.engine.pushRemote(noteOnEvent(0, 60, 1, 0));
        opened.engine.publishRemote();
        waits.push_back(editor.until(i));
        std::this_thread::sleep_for(std::chrono::milliseconds(3));
      }
      std::sort(waits.begin(), waits.end());
      // In the round of the notifications it were 16 ms.
      expectEqual(waits[10] < 8, true);
    });
    test("of an older version hears none of it", [] {
      Opened opened;
      EditorMidi midi;
      Editor editor(opened.engine, kGraphProtocolVersion, &midi);
      opened.engine.pushRemote(noteOnEvent(0, 60, 1, 0));
      opened.engine.publishRemote();
      midi.play({0x90, 60, 100}, std::nullopt, false, 0, 48000, 3);
      expectEqual(editor.after(200), Heard());
    });
    test("hears how much MIDI got lost since it came", [] {
      Opened opened;
      EditorMidi midi;
      // Of another editor before.
      midi.play({0x90, 60, 100}, std::nullopt, false, 0, 48000, 3);
      Editor editor(opened.engine, kPortsProtocolVersion, &midi);
      expectEqual(editor.after(150), Heard());
      midi.play({0x90, 60, 100, 0x80, 60, 0}, std::nullopt, false, 0, 48000, 3);
      editor.until(1);
      expectEqual(editor.after(200),
                  Heard({R"({"type":"midiStatus","refused":2,"late":0,"remoteLost":0})"}));
      midi.play({0x90, 60, 100}, 10, false, 100, 48000);
      midi.take(100, 64, [](const EditorMidiMessage&, uint32_t) {});
      editor.until(2);
      expectEqual(editor.after(200).back(),
                  std::string(R"({"type":"midiStatus","refused":2,"late":1,"remoteLost":0})"));
      expectEqual(editor.after(0).size(), size_t{2});
    });
    test("hears of a second input that was too much", [] {
      Opened opened;
      Editor editor(opened.engine, kPortsProtocolVersion);
      // The control thread is busy meanwhile.
      opened.engine.run([&] {
        for (size_t i = 0; i < RemoteMidi::kCapacity + 5; ++i) {
          opened.engine.pushRemote(controlChangeEvent(0, 1, i % 128, 0));
        }
        opened.engine.publishRemote();
      });
      editor.until(2);
      expectEqual(editor.after(50).back(),
                  std::string(R"({"type":"midiStatus","refused":0,"late":0,"remoteLost":5})"));
    });
  });

  return aud_plugin_test::finish();
}
