// @license
// Copyright (c) Audanika. All Rights Reserved.
//
// Use of this source code is governed by terms that can be
// found in the LICENSE file in the root of this package.

// The MIDI of an editor (aud_plugin_editor_midi.hpp): when a block plays it,
// which way it goes, and what is left when the editor goes.

#include "aud_plugin_editor_midi.hpp"

#include <algorithm>
#include <atomic>
#include <random>
#include <string>
#include <thread>
#include <vector>

#include "aud_plugin_harness.hpp"

using namespace aud_plugin;
using aud_plugin_test::expectEqual;
using aud_plugin_test::group;
using aud_plugin_test::test;

namespace {

constexpr double kRate = 48000;

using Bytes = std::vector<uint8_t>;

// Plays blocks and writes down what sounds as "<sample>:<status> <key>",
// with an h for the host only and @<port> for a further output.
struct Player {
  explicit Player(uint32_t ports = 0) { midi.prepare(ports); }

  bool play(const Bytes& bytes, std::optional<int64_t> at = std::nullopt,
            bool hostOnly = false, uint32_t port = 0) {
    return midi.play(bytes, at, hostOnly, position, kRate, port);
  }

  bool playAt(uint32_t port, const Bytes& bytes,
              std::optional<int64_t> at = std::nullopt) {
    return play(bytes, at, false, port);
  }

  std::vector<std::string> block(uint32_t frames) {
    std::vector<std::string> heard;
    midi.take(position, frames, [&](const EditorMidiMessage& m, uint32_t offset) {
      if (heard.size() >= room) return false;
      char text[32];
      std::snprintf(text, sizeof(text), "%lld:%02x %d%s",
                    static_cast<long long>(position + offset), m.status, m.data1,
                    m.hostOnly ? "h" : "");
      heard.push_back(text + (m.port > 0 ? "@" + std::to_string(m.port) : ""));
      return true;
    });
    position += frames;
    return heard;
  }

  // Everything until the sample `end`.
  std::vector<std::string> until(int64_t end, uint32_t frames) {
    std::vector<std::string> heard;
    while (position < end) {
      for (std::string& text : block(frames)) heard.push_back(std::move(text));
    }
    return heard;
  }

  EditorMidi midi;
  int64_t position = 0;
  // The messages the host takes with one block.
  size_t room = SIZE_MAX;
};

using Heard = std::vector<std::string>;

// The list the messages waited in before there was a heap: one is put behind
// those of the same time or an earlier one.
struct Listed {
  void play(int64_t at, uint8_t key) {
    auto place = waiting.end();
    while (place != waiting.begin() && (place - 1)->first > at) --place;
    waiting.insert(place, {at, key});
  }

  Heard until(int64_t end) {
    Heard heard;
    while (!waiting.empty() && waiting.front().first < end) {
      heard.push_back(std::to_string(waiting.front().first) + ":90 " +
                      std::to_string(waiting.front().second));
      waiting.erase(waiting.begin());
    }
    return heard;
  }

  std::vector<std::pair<int64_t, uint8_t>> waiting;
};

}  // namespace

int main() {
  group("play", [] {
    test("without a time sounds with the next block", [] {
      Player p;
      p.block(64);
      expectEqual(p.play({0x90, 60, 100, 0xC1, 5, 0x90, 60, 0}), true);
      expectEqual(p.block(64), Heard({"64:90 60", "64:c1 5", "64:90 60"}));
      expectEqual(p.block(64), Heard());
    });
    test("passes over what is no channel voice message", [] {
      Player p;
      expectEqual(p.play({60, 0xF8, 0x91, 61, 100, 0x91, 62}), true);
      expectEqual(p.block(64), Heard({"0:91 61"}));
    });
    test("sounds at its sample whatever the blocks are", [] {
      for (const uint32_t frames : {64u, 512u, 1000u, 1001u}) {
        Player p;
        p.play({0x80, 60, 0}, 1500);
        p.play({0x90, 60, 100}, 1000);
        p.play({0x90, 62, 100}, 1000);
        expectEqual(p.until(4000, frames),
                    Heard({"1000:90 60", "1000:90 62", "1500:80 60"}));
      }
    });
    test("sounds at once when its time is over", [] {
      Player p;
      p.until(1024, 256);
      p.play({0x90, 60, 100}, 1000);
      expectEqual(p.block(256), Heard({"1024:90 60"}));
    });
    test("refuses a time too far ahead", [] {
      Player p;
      p.until(1024, 256);
      expectEqual(p.play({0x90, 60, 100}, 1024 + 480000), true);
      expectEqual(p.play({0x90, 60, 100}, 1024 + 480001), false);
      // The end of a note comes earlier instead: the note would never end.
      expectEqual(p.play({0x80, 60, 0}, 1024 + 500000), false);
      expectEqual(p.play({0x90, 60, 0}, INT64_MAX), false);
      expectEqual(p.until(600000, 4096),
                  Heard({"481024:90 60", "481024:80 60", "481024:90 60"}));
    });
    test("refuses the message beyond those that can wait", [] {
      Player p;
      constexpr uint32_t kNotes = EditorMidi::kMaxWaiting / 2;
      for (uint32_t i = 0; i < kNotes; ++i) {
        expectEqual(p.play({0x90, 60, 100}, 1000 + i), true);
      }
      expectEqual(p.play({0x90, 60, 100}, 900), false);
      p.block(1);
      expectEqual(p.play({0x90, 60, 100}, 900), false);
      // At once there is room.
      expectEqual(p.play({0x90, 61, 100}), true);
      expectEqual(p.block(1000).size(), size_t(2));
      expectEqual(p.play({0x90, 60, 100}, 1100), true);
      // There is room for the end of every note.
      for (uint32_t i = 0; i < kNotes; ++i) {
        expectEqual(p.play({0x80, 60, 0}, 2000 + i), true);
      }
      expectEqual(p.play({0x80, 60, 0}, 2000), false);
    });
    test("finds room for the end of a note behind everything else", [] {
      Player p;
      expectEqual(p.play({0xB0, 64, 127, 0x90, 60, 100}, 100), true);
      bool all = true;
      for (int i = 0; i < 1100; ++i) all = p.play({0xE0, 0, 64}, 200) && all;
      expectEqual(all, false);
      expectEqual(p.play({0x80, 60, 0, 0xB0, 64, 0}, 300), true);
      const Heard heard = p.until(1024, 256);
      expectEqual(heard[heard.size() - 2], std::string("300:80 60"));
      expectEqual(heard.back(), std::string("300:b0 64"));
    });
    test("refuses more than the queue holds while no block renders", [] {
      Player p;
      bool all = true;
      for (int i = 0; i < 3000 && all; ++i) all = p.play({0x90, 60, 100});
      expectEqual(all, false);
      p.block(64);
      expectEqual(p.play({0x90, 60, 100}), true);
    });
    test("goes to the host only when it says so", [] {
      Player p;
      p.play({0x90, 60, 100}, std::nullopt, true);
      p.play({0x90, 61, 100}, 10, true);
      expectEqual(p.block(64), Heard({"0:90 60h", "10:90 61h"}));
    });
  });

  group("a message with a port", [] {
    test("leaves there and nowhere else", [] {
      Player p(3);
      expectEqual(p.playAt(1, {0x90, 60, 100}), true);
      expectEqual(p.playAt(3, {0xB0, 1, 100, 0xE0, 0, 64, 0xD0, 9}, 10), true);
      expectEqual(p.block(64), Heard({"0:90 60h@1", "10:b0 1h@3", "10:e0 0h@3",
                                      "10:d0 9h@3"}));
    });
    test("is refused when the instance has no such output", [] {
      Player p(3);
      expectEqual(p.playAt(4, {0x90, 60, 100, 0x80, 60, 0}), false);
      expectEqual(p.playAt(0xFFFFFFFF, {0x90, 60, 100}, 10), false);
      expectEqual(p.midi.refused(), uint64_t{3});
      expectEqual(p.block(64), Heard());
      Player without;
      expectEqual(without.playAt(1, {0x90, 60, 100}), false);
      expectEqual(without.midi.refused(), uint64_t{1});
    });
  });

  group("the room", [] {
    test("grows with the outputs", [] {
      for (const auto& [ports, room] :
           std::vector<std::pair<uint32_t, uint32_t>>{{0, 1024}, {1, 1024}, {64, 16384}}) {
        Player p(ports);
        expectEqual(p.midi.maxWaiting(), room);
        uint32_t taken = 0;
        while (p.playAt(ports, {0xB0, 1, 1}, 1000)) ++taken;
        expectEqual(taken, room / 2);
        expectEqual(p.midi.refused(), uint64_t{1});
        // The end of a note finds room behind all that.
        uint32_t ends = 0;
        while (p.playAt(ports, {0x80, 60, 0}, 1000)) ++ends;
        expectEqual(ends, room / 2);
        expectEqual(p.until(2048, 512).size(), size_t{room});
      }
    });
    test("takes a hundred controllers for each of 64 outputs", [] {
      Player p(64);
      bool all = true;
      for (uint8_t i = 0; i < 100; ++i) {
        for (uint32_t port = 1; port <= 64; ++port) {
          all = p.playAt(port, {0xB0, 1, i}, 1000 + 100 * i) && all;
        }
      }
      expectEqual(all, true);
      expectEqual(p.midi.refused(), uint64_t{0});
      expectEqual(p.until(12000, 512).size(), size_t{6400});
      expectEqual(p.midi.late(), uint64_t{0});
    });
  });

  group("the order", [] {
    test("is that of the times, then that of the arrival", [] {
      std::mt19937 random(7);
      for (const uint32_t frames : {64u, 1000u}) {
        Player p(4);
        Listed listed;
        Heard heard;
        Heard expected;
        for (int round = 0; round < 200; ++round) {
          for (uint32_t i = random() % 20; i > 0; --i) {
            const int64_t at = p.position + static_cast<int64_t>(random() % 40) * 50;
            const uint8_t key = static_cast<uint8_t>(random() % 128);
            p.play({0x90, key, 100}, at);
            listed.play(at, key);
          }
          for (std::string& text : p.block(frames)) heard.push_back(std::move(text));
          for (std::string& text : listed.until(p.position)) {
            expected.push_back(std::move(text));
          }
        }
        expectEqual(heard.size() > 500, true);
        expectEqual(heard == expected, true);
      }
    });
  });

  group("a host whose list is full", [] {
    test("gets the rest with the next blocks, in its order", [] {
      Player p(2);
      p.room = 2;
      p.play({0x90, 60, 100, 0x80, 60, 0, 0x90, 61, 100});
      p.playAt(1, {0x90, 62, 100}, 10);
      p.playAt(1, {0x90, 63, 100, 0x80, 63, 0}, 20);
      expectEqual(p.block(64), Heard({"0:90 60", "0:80 60"}));
      expectEqual(p.block(64), Heard({"64:90 61", "64:90 62h@1"}));
      expectEqual(p.block(64), Heard({"128:90 63h@1", "128:80 63h@1"}));
      expectEqual(p.block(64), Heard());
      // All places are free again.
      for (uint32_t i = 0; i < p.midi.maxWaiting(); ++i) {
        expectEqual(p.playAt(1, {0x80, 60, 0}, 5000), true);
      }
      expectEqual(p.playAt(1, {0x80, 60, 0}, 5000), false);
    });
    test("gets the end of every note of an editor that goes", [] {
      Player p(3);
      p.playAt(1, {0x90, 60, 100, 0x90, 61, 100, 0xB0, 64, 127});
      p.playAt(3, {0x90, 62, 100});
      p.block(64);
      p.playAt(3, {0x90, 63, 100}, 5000);
      p.midi.release();
      // The next editor plays already.
      p.playAt(2, {0x90, 70, 100});
      p.room = 1;
      expectEqual(p.until(64 * 7, 64),
                  Heard({"64:80 60h@1", "128:80 61h@1", "192:80 62h@3", "256:b0 64h@1",
                         "320:90 70h@2"}));
    });
    test("that takes nothing keeps nobody from playing later", [] {
      Player p(1);
      p.room = 0;
      p.playAt(1, {0x90, 60, 100});
      p.playAt(1, {0x80, 60, 0}, 100);
      expectEqual(p.until(640, 64), Heard());
      p.room = SIZE_MAX;
      expectEqual(p.block(64), Heard({"640:90 60h@1", "640:80 60h@1"}));
    });
  });

  group("late", [] {
    test("counts what came behind its time", [] {
      Player p;
      p.until(1024, 256);
      p.play({0x90, 60, 100, 0x90, 61, 100}, 1023);
      p.play({0x90, 62, 100}, 1024);
      p.play({0x90, 63, 100});
      expectEqual(p.block(256), Heard({"1024:90 63", "1024:90 60", "1024:90 61",
                                       "1024:90 62"}));
      expectEqual(p.midi.late(), uint64_t{2});
      expectEqual(p.midi.refused(), uint64_t{0});
    });
  });

  group("release", [] {
    test("ends the notes at the outputs they sound at", [] {
      Player p(70);
      p.playAt(1, {0x90, 60, 100, 0xB0, 64, 127});
      p.playAt(2, {0x9F, 127, 100, 0x90, 0, 100});
      p.playAt(70, {0x90, 64, 100, 0x90, 63, 100, 0x90, 65, 100, 0x80, 65, 0});
      p.play({0x90, 60, 100});
      p.block(64);
      p.playAt(2, {0x80, 0, 0}, 5000);
      p.midi.release();
      expectEqual(p.block(64),
                  Heard({"64:80 60", "64:80 60h@1", "64:80 0h@2", "64:8f 127h@2",
                         "64:80 63h@70", "64:80 64h@70", "64:b0 64h@1"}));
      p.midi.release();
      expectEqual(p.block(64), Heard());
    });
    test("lets the next editor play at the same output", [] {
      Player p(2);
      p.playAt(2, {0x90, 60, 100});
      p.midi.release();
      p.playAt(2, {0x90, 60, 100});
      p.playAt(2, {0x80, 60, 0}, 100);
      expectEqual(p.block(64), Heard({"0:90 60h@2", "0:80 60h@2", "0:90 60h@2"}));
      expectEqual(p.block(64), Heard({"100:80 60h@2"}));
    });
    test("drops what waits, then ends the notes on their way", [] {
      Player p;
      p.play({0x90, 60, 100});
      p.play({0x93, 62, 100}, std::nullopt, true);
      p.play({0x90, 64, 100, 0x80, 64, 0});
      p.block(64);
      // One note that waits, and the end of one that sounds.
      p.play({0x90, 70, 100}, 5000);
      p.play({0x80, 60, 0}, 5000);
      p.midi.release();
      expectEqual(p.block(64), Heard({"64:80 60", "64:83 62h"}));
      expectEqual(p.until(8000, 512), Heard());
      p.midi.release();
      expectEqual(p.block(64), Heard());
    });
    test("before the block that would have played it", [] {
      Player p;
      p.play({0x90, 60, 100});
      p.play({0x90, 61, 100}, 10);
      p.midi.release();
      expectEqual(p.block(64), Heard({"0:90 60", "0:80 60"}));
    });
    test("leaves the next editor alone", [] {
      Player p;
      p.play({0x90, 60, 100});
      p.midi.release();
      p.play({0x90, 72, 100});
      p.play({0x80, 72, 0}, 100);
      expectEqual(p.block(64), Heard({"0:90 60", "0:80 60", "0:90 72"}));
      expectEqual(p.block(64), Heard({"100:80 72"}));
    });
    test("lifts the pedals behind the notes", [] {
      Player p;
      p.play({0xB0, 64, 127, 0x90, 60, 100, 0xB1, 64, 127, 0xB1, 64, 0,
              0xB3, 64, 127, 0xB3, 121, 0});
      p.play({0xB2, 64, 64}, std::nullopt, true);
      p.block(64);
      p.midi.release();
      expectEqual(p.block(64), Heard({"64:80 60", "64:b0 64", "64:b2 64h"}));
      p.midi.release();
      expectEqual(p.block(64), Heard());
    });
    test("ends nothing after all notes off", [] {
      Player p;
      p.play({0x90, 60, 100, 0x91, 60, 100, 0xB0, 123, 0});
      p.block(64);
      p.midi.release();
      expectEqual(p.block(64), Heard({"64:81 60"}));
    });
    test("gives the places of dropped messages back", [] {
      Player p;
      for (int round = 0; round < 3; ++round) {
        for (uint32_t i = 0; i < EditorMidi::kMaxWaiting; ++i) {
          expectEqual(p.play({0x80, 60, 0}, p.position + 1000), true);
        }
        p.midi.release();
        p.block(64);
      }
    });
  });

  group("threads", [] {
    test("an editor plays while blocks render", [] {
      EditorMidi midi;
      midi.prepare(5);
      std::atomic<int64_t> position{0};
      std::atomic<bool> stop{false};
      int held = 0;
      std::thread audio([&] {
        while (!stop) {
          const int64_t at = position.load();
          midi.take(at, 64, [&](const EditorMidiMessage& m, uint32_t) {
            held += (m.status & 0xF0) == 0x90 ? 1 : -1;
          });
          position.store(at + 64);
        }
        midi.take(position.load(), 64, [&](const EditorMidiMessage& m, uint32_t) {
          held += (m.status & 0xF0) == 0x90 ? 1 : -1;
        });
      });
      for (int i = 0; i < 20000; ++i) {
        const uint8_t key = static_cast<uint8_t>(i % 128);
        const int64_t now = position.load();
        // Every key sounds once at a time.
        const uint32_t port = static_cast<uint32_t>(i % 6);
        if (midi.play({0x90, key, 100}, std::nullopt, false, now, kRate, port)) {
          while (!midi.play({0x80, key, 0}, std::nullopt, false, now, kRate, port)) {
            std::this_thread::yield();
          }
        }
        if (i % 1000 == 999) midi.release();
      }
      midi.release();
      stop = true;
      audio.join();
      expectEqual(held, 0);
    });
  });

  return aud_plugin_test::finish();
}
