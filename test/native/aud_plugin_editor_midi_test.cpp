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
// with an h for the host only.
struct Player {
  bool play(const Bytes& bytes, std::optional<int64_t> at = std::nullopt,
            bool hostOnly = false, uint32_t port = 0) {
    return midi.play(bytes, at, hostOnly, position, kRate, port);
  }

  // Plays the key 60 at an output for a source.
  bool merge(uint32_t port, uint32_t source, bool isOn, uint8_t velocity,
             std::optional<int64_t> at = std::nullopt) {
    const uint8_t status = isOn ? 0x90 : 0x80;
    return midi.play({status, 60, velocity}, at, false, position, kRate, port,
                     source);
  }

  std::vector<std::string> block(uint32_t frames) {
    std::vector<std::string> heard;
    midi.take(position, frames, [&](const EditorMidiMessage& m, uint32_t offset) {
      if (heard.size() >= room) return false;
      char text[32];
      char port[8] = "";
      if (m.port > 0) std::snprintf(port, sizeof(port), " p%u", m.port);
      std::snprintf(text, sizeof(text), "%lld:%02x %d%s%s",
                    static_cast<long long>(position + offset), m.status, m.data1,
                    m.hostOnly ? "h" : "", port);
      heard.push_back(text);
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
    test("sounds behind what is late when it has no time", [] {
      Player p;
      p.block(1000);
      p.play({0x90, 60, 100}, 500);
      p.play({0x80, 60, 0});
      p.play({0x90, 61, 100}, 1010);
      expectEqual(p.block(64), Heard({"1000:90 60", "1000:80 60", "1010:90 61"}));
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

  group("release", [] {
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

  group("ports", [] {
    test("send a message to one output only", [] {
      Player p;
      p.midi.prepare(3);
      expectEqual(p.play({0x90, 60, 100}, 10, false, 2), true);
      expectEqual(p.play({0x91, 61, 100}, std::nullopt, false, 3), true);
      expectEqual(p.block(64), Heard({"0:91 61h p3", "10:90 60h p2"}));
    });
    test("refuse an output the instance does not have", [] {
      Player p;
      p.midi.prepare(3);
      expectEqual(p.play({0x90, 60, 100, 0x90, 61, 100}, std::nullopt, false, 4), false);
      expectEqual(p.midi.refused(), uint64_t{2});
      expectEqual(p.block(64), Heard());
      Player none;
      expectEqual(none.play({0x90, 60, 100}, std::nullopt, false, 1), false);
    });
    test("make room by the number of outputs", [] {
      EditorMidi midi;
      expectEqual(midi.capacity(), uint32_t{1024});
      midi.prepare(1);
      expectEqual(midi.capacity(), uint32_t{1024});
      midi.prepare(64);
      expectEqual(midi.capacity(), uint32_t{16384});
      expectEqual(midi.outputs(), uint32_t{64});
      midi.prepare(0);
      expectEqual(midi.capacity(), uint32_t{1024});
    });
    test("with 64 outputs take 8,192 notes and the end of each", [] {
      Player p;
      p.midi.prepare(64);
      for (uint32_t i = 0; i < 8192; ++i) {
        expectEqual(p.play({0x90, 60, 100}, 1000 + i, false, 1 + i % 64), true);
      }
      expectEqual(p.play({0x90, 60, 100}, 900, false, 1), false);
      for (uint32_t i = 0; i < 8192; ++i) {
        expectEqual(p.play({0x80, 60, 0}, 20000 + i, false, 1 + i % 64), true);
      }
      expectEqual(p.play({0x80, 60, 0}, 30000, false, 1), false);
      expectEqual(p.midi.refused(), uint64_t{2});
      expectEqual(p.until(40000, 1000).size(), size_t{16384});
    });
    test("end the held notes where they sound when the editor goes", [] {
      Player p;
      p.midi.prepare(64);
      p.play({0x90, 60, 100});
      p.play({0x90, 61, 100}, std::nullopt, true);
      p.play({0x93, 62, 100}, std::nullopt, false, 1);
      p.play({0x9F, 127, 100, 0xB0, 64, 127}, std::nullopt, false, 64);
      p.play({0x90, 0, 100, 0x80, 0, 0}, std::nullopt, false, 17);
      p.block(64);
      p.midi.release();
      expectEqual(p.block(64), Heard({"64:80 60", "64:80 61h", "64:83 62h p1",
                                      "64:8f 127h p64", "64:b0 64h p64"}));
      expectEqual(p.block(64), Heard());
    });
    test("leave the held notes of another output alone on all notes off", [] {
      Player p;
      p.midi.prepare(2);
      p.play({0x90, 60, 100}, std::nullopt, false, 1);
      p.play({0x90, 60, 100, 0xB0, 123, 0}, std::nullopt, false, 2);
      p.block(64);
      p.midi.release();
      expectEqual(p.block(64), Heard({"64:80 60h p1"}));
    });
    test("are taken over by the next editor", [] {
      Player p;
      p.midi.prepare(2);
      p.play({0x90, 60, 100}, std::nullopt, false, 2);
      p.block(64);
      p.midi.release();
      p.play({0x90, 62, 100}, std::nullopt, false, 2);
      expectEqual(p.block(64), Heard({"64:80 60h p2", "64:90 62h p2"}));
      p.midi.release();
      expectEqual(p.block(64), Heard({"128:80 62h p2"}));
    });
  });

  group("the sources of an output", [] {
    test("play one tone once, with times", [] {
      for (const uint32_t frames : {64u, 1000u}) {
        Player p;
        p.midi.prepare(3);
        expectEqual(p.midi.setRetrigger(2, 0), true);
        for (const uint32_t port : {2u, 3u}) {
          // Sent in the reverse order of their times.
          p.merge(port, 63, false, 1, 1700);
          p.merge(port, 0, false, 2, 1500);
          p.merge(port, 63, true, 90, 1200);
          p.merge(port, 0, true, 100, 1000);
        }
        expectEqual(p.until(3000, frames),
                    Heard({"1000:90 60h p2", "1000:90 60h p3", "1200:80 60h p3",
                           "1200:90 60h p3", "1700:80 60h p2", "1700:80 60h p3"}));
      }
    });
    test("play one tone once, at once", [] {
      Player p;
      p.midi.prepare(2);
      p.midi.setRetrigger(1, 0xFFFE);
      p.merge(1, 0, true, 100);
      p.merge(1, 1, true, 90);
      // A note off of who holds nothing.
      p.merge(1, 2, false, 1);
      p.merge(1, 0, false, 2);
      expectEqual(p.block(64), Heard({"0:90 60h p1"}));
      // The same tone at the other output is counted apart.
      p.merge(2, 0, true, 100);
      p.merge(2, 0, false, 3);
      p.merge(1, 1, false, 4);
      expectEqual(p.block(64), Heard({"64:90 60h p2", "64:80 60h p2", "64:80 60h p1"}));
    });
    test("leave a message without a source as it is", [] {
      Player p;
      p.midi.prepare(1);
      p.midi.setRetrigger(1, 0);
      p.merge(1, 0, true, 100);
      p.play({0x90, 60, 80, 0x80, 60, 0}, std::nullopt, false, 1);
      p.merge(1, 1, true, 90);
      p.merge(1, 0, false, 0);
      p.merge(1, 1, false, 0);
      expectEqual(p.block(64), Heard({"0:90 60h p1", "0:90 60h p1", "0:80 60h p1",
                                      "0:80 60h p1"}));
      // Without an output a source does not count.
      p.merge(0, 0, true, 100);
      p.merge(0, 1, true, 100);
      expectEqual(p.block(64), Heard({"64:90 60", "64:90 60"}));
    });
    test("end their channel together, and let the rest pass", [] {
      Player p;
      p.midi.prepare(1);
      p.merge(1, 0, true, 100);
      p.merge(1, 1, true, 100);
      p.midi.play({0xB0, 64, 127, 0xB0, 123, 0, 0xE0, 1, 2}, std::nullopt, false, 0,
                  kRate, 1, 5);
      expectEqual(p.block(64),
                  Heard({"0:90 60h p1", "0:80 60h p1", "0:90 60h p1", "0:b0 64h p1",
                         "0:80 60h p1", "0:b0 123h p1", "0:e0 1h p1"}));
    });
    test("are refused beyond those there are", [] {
      Player p;
      p.midi.prepare(1);
      expectEqual(p.merge(1, EditorMidi::kSources, true, 100), false);
      expectEqual(p.midi.setRetrigger(0, 0), false);
      expectEqual(p.midi.setRetrigger(2, 0), false);
      expectEqual(p.midi.refused(), uint64_t{1});
      // More tones than an output keeps: the note on is not played.
      for (uint32_t source = 0; source < 3; ++source) {
        for (int key = 0; key < 128; ++key) {
          p.midi.play({0x90, static_cast<uint8_t>(key), 100}, std::nullopt, false, 0,
                      kRate, 1, source);
        }
      }
      p.midi.setRetrigger(1, 0);
      expectEqual(p.block(64).size(), size_t{128 + 2 * 128});
      expectEqual(p.midi.refused(), uint64_t{1 + 128});
    });
    test("leave nothing on when the editor goes, and nothing behind", [] {
      Player p;
      p.midi.prepare(2);
      p.midi.setRetrigger(1, 0);
      for (const uint32_t port : {1u, 2u}) {
        p.merge(port, 0, true, 100);
        p.merge(port, 1, true, 100);
        p.merge(port, 2, true, 100, 90);
      }
      expectEqual(p.block(64).size(), size_t{4});
      p.midi.release();
      expectEqual(p.block(64), Heard({"64:80 60h p1", "64:80 60h p2"}));
      // The next editor begins anew: nothing is held, and every channel strikes
      // again.
      p.merge(1, 7, true, 100);
      p.merge(1, 8, true, 100);
      p.merge(1, 7, false, 0);
      p.merge(1, 8, false, 0);
      expectEqual(p.block(64), Heard({"128:90 60h p1", "128:80 60h p1",
                                      "128:90 60h p1", "128:80 60h p1"}));
    });
    test("follow the switch from where it was sent on", [] {
      Player p;
      p.midi.prepare(1);
      p.merge(1, 0, true, 1);
      p.merge(1, 1, true, 2);
      p.midi.setRetrigger(1, 0);
      p.merge(1, 2, true, 3);
      p.midi.setRetrigger(1, 1);
      p.merge(1, 3, true, 4);
      expectEqual(p.block(64),
                  Heard({"0:90 60h p1", "0:80 60h p1", "0:90 60h p1", "0:80 60h p1",
                         "0:90 60h p1"}));
    });
  });

  group("a host whose list is full", [] {
    test("gets the rest with the next blocks, in its order", [] {
      Player p;
      p.midi.prepare(2);
      p.room = 2;
      p.play({0x90, 60, 100, 0x80, 60, 0, 0x90, 61, 100});
      p.play({0x90, 62, 100}, 10, false, 1);
      p.play({0x90, 63, 100, 0x80, 63, 0}, 20, false, 1);
      expectEqual(p.block(64), Heard({"0:90 60", "0:80 60"}));
      expectEqual(p.block(64), Heard({"64:90 61", "64:90 62h p1"}));
      expectEqual(p.block(64), Heard({"128:90 63h p1", "128:80 63h p1"}));
      expectEqual(p.block(64), Heard());
      // All places are free again.
      for (uint32_t i = 0; i < p.midi.capacity(); ++i) {
        expectEqual(p.play({0x80, 60, 0}, 5000, false, 1), true);
      }
      expectEqual(p.play({0x80, 60, 0}, 5000, false, 1), false);
    });
    test("gets the end of every note of an editor that goes", [] {
      Player p;
      p.midi.prepare(3);
      p.play({0x90, 60, 100, 0x90, 61, 100, 0xB0, 64, 127}, std::nullopt, false, 1);
      p.play({0x90, 62, 100}, std::nullopt, false, 3);
      p.block(64);
      p.play({0x90, 63, 100}, 5000, false, 3);
      p.midi.release();
      // The next editor plays already.
      p.play({0x90, 70, 100}, std::nullopt, false, 2);
      p.room = 1;
      expectEqual(p.until(64 * 7, 64),
                  Heard({"64:80 60h p1", "128:80 61h p1", "192:80 62h p3",
                         "256:b0 64h p1", "320:90 70h p2"}));
    });
    test("gets a timed note before an end that is sent at once", [] {
      Player p;
      p.midi.prepare(1);
      p.room = 1;
      // The list is full when the second note is due.
      p.play({0x90, 60, 100}, 10, false, 1);
      p.play({0x90, 61, 100}, 20, false, 1);
      expectEqual(p.block(64), Heard({"10:90 60h p1"}));
      // The editor stops, without a time.
      p.play({0x80, 60, 0, 0x80, 61, 0}, std::nullopt, false, 1);
      expectEqual(p.until(64 * 5, 64),
                  Heard({"64:90 61h p1", "128:80 60h p1", "192:80 61h p1"}));
    });
    test("gets a value at once before a later one that was due with it", [] {
      Player p;
      p.midi.prepare(1);
      p.play({0xB0, 1, 6}, 74, false, 1);
      p.block(64);
      p.room = 0;
      p.play({0xB0, 2, 5}, std::nullopt, false, 1);
      expectEqual(p.block(64), Heard());
      p.room = SIZE_MAX;
      expectEqual(p.block(64), Heard({"128:b0 2h p1", "128:b0 1h p1"}));
    });
    test("gets what it refused before what was due behind it", [] {
      Player p;
      p.midi.prepare(1);
      p.room = 1;
      p.play({0x90, 60, 100, 0x90, 61, 100}, std::nullopt, false, 1);
      p.play({0x90, 62, 100}, 10, false, 1);
      expectEqual(p.block(64), Heard({"0:90 60h p1"}));
      p.play({0x80, 62, 0}, std::nullopt, false, 1);
      expectEqual(p.until(64 * 5, 64),
                  Heard({"64:90 61h p1", "128:90 62h p1", "192:80 62h p1"}));
    });
    test("gets each part of a note struck again once", [] {
      for (const bool isTimed : {false, true}) {
        Player p;
        p.midi.prepare(1);
        p.room = 1;
        const auto at = [&](int64_t time) {
          return isTimed ? std::optional(time) : std::nullopt;
        };
        p.merge(1, 0, true, 100, at(10));
        p.merge(1, 1, true, 90, at(20));
        p.merge(1, 0, false, 0, at(30));
        p.merge(1, 1, false, 0, at(40));
        // The note off of the second note on leaves with one block, the note on
        // with the next.
        expectEqual(p.until(64 * 6, 64),
                    Heard({isTimed ? "10:90 60h p1" : "0:90 60h p1", "64:80 60h p1",
                           "128:90 60h p1", "192:80 60h p1"}));
      }
    });
    test("gets a tone it refused, where none is struck again", [] {
      Player p;
      p.midi.prepare(1);
      p.midi.setRetrigger(1, 0);
      p.merge(1, 0, true, 100);
      p.room = 0;
      expectEqual(p.until(64 * 3, 64), Heard());
      p.room = SIZE_MAX;
      p.merge(1, 1, true, 90);
      p.merge(1, 0, false, 0);
      expectEqual(p.block(64), Heard({"192:90 60h p1"}));
      p.merge(1, 1, false, 0);
      expectEqual(p.block(64), Heard({"256:80 60h p1"}));
    });
    test("gets nothing more of a note struck again by an editor that goes", [] {
      Player p;
      p.midi.prepare(1);
      p.room = 1;
      p.merge(1, 0, true, 100);
      p.merge(1, 1, true, 90, 10);
      expectEqual(p.block(64), Heard({"0:90 60h p1"}));
      expectEqual(p.block(64), Heard({"64:80 60h p1"}));
      p.midi.release();
      expectEqual(p.until(64 * 5, 64), Heard());
      p.merge(1, 1, false, 0);
      p.merge(1, 1, true, 100);
      expectEqual(p.until(64 * 8, 64), Heard({"320:80 60h p1", "384:90 60h p1"}));
    });
    test("gets what one with room gets, whatever the sources play", [] {
      std::mt19937 random(25);
      const auto below = [&](uint32_t end) { return random() % end; };
      Player wide;
      Player narrow;
      std::vector<std::string> expected;
      std::vector<std::string> heard;
      // Without the time, which differs.
      const auto hear = [](Player& p, std::vector<std::string>& all) {
        for (const std::string& text : p.block(64)) {
          all.push_back(text.substr(text.find(':')));
        }
      };
      for (Player* p : {&wide, &narrow}) p->midi.prepare(2);
      for (int i = 0; i < 20000; ++i) {
        const uint32_t port = 1 + below(2);
        const uint32_t kind = below(100);
        const uint32_t source = below(4);
        const uint8_t channel = static_cast<uint8_t>(below(2));
        const uint8_t key = static_cast<uint8_t>(60 + below(4));
        const uint16_t channels = static_cast<uint16_t>(below(4));
        for (Player* p : {&wide, &narrow}) {
          if (kind == 0) {
            p->midi.release();
          } else if (kind < 5) {
            p->midi.setRetrigger(port, channels);
          } else {
            Bytes bytes = {static_cast<uint8_t>(0x90 | channel), key, 100};
            if (kind < 10) {
              bytes = {static_cast<uint8_t>(0xB0 | channel), 123, 0};
            } else if (kind < 55) {
              bytes[0] = static_cast<uint8_t>(0x80 | channel);
            }
            p->midi.play(bytes, std::nullopt, false, p->position, kRate, port, source);
          }
        }
        narrow.room = below(3);
        hear(wide, expected);
        hear(narrow, heard);
        // The queue has to hold what the host left.
        if (i % 500 == 499) {
          narrow.room = SIZE_MAX;
          hear(narrow, heard);
          expectEqual(heard, expected);
          heard.clear();
          expected.clear();
        }
      }
      expectEqual(narrow.midi.refused(), uint64_t{0});
    });
    test("that takes nothing keeps nobody from playing later", [] {
      Player p;
      p.midi.prepare(1);
      p.room = 0;
      p.play({0x90, 60, 100}, std::nullopt, false, 1);
      p.play({0x80, 60, 0}, 100, false, 1);
      expectEqual(p.until(640, 64), Heard());
      p.room = SIZE_MAX;
      expectEqual(p.block(64), Heard({"640:90 60h p1", "640:80 60h p1"}));
    });
  });

  group("the heap", [] {
    test("hands a random row on in the order of a sorted list", [] {
      std::mt19937 random(38);
      for (const uint32_t frames : {64u, 1000u}) {
        Player p;
        p.midi.prepare(64);
        struct Played { int64_t at; uint32_t index; };
        std::vector<Played> row;
        for (uint32_t i = 0; i < 4000; ++i) {
          const int64_t at = 100 + static_cast<int64_t>(random() % 2000);
          const uint8_t key = static_cast<uint8_t>(i % 128);
          const uint8_t channel = static_cast<uint8_t>(i / 128 % 16);
          expectEqual(p.play({static_cast<uint8_t>(0xA0 | channel), key, 1}, at, false,
                             1 + i % 4),
                      true);
          row.push_back({at, i});
        }
        std::stable_sort(row.begin(), row.end(),
                         [](const Played& a, const Played& b) { return a.at < b.at; });
        Heard expected;
        for (const Played& played : row) {
          char text[32];
          std::snprintf(text, sizeof(text), "%lld:%02x %u%s p%u",
                        static_cast<long long>(played.at), 0xA0 | (played.index / 128 % 16),
                        played.index % 128, "h", 1 + played.index % 4);
          expected.push_back(text);
        }
        expectEqual(p.until(3000, frames), expected);
      }
    });
  });

  group("counts", [] {
    test("tell what came behind its time", [] {
      Player p;
      p.block(1000);
      p.play({0x90, 60, 100}, 500);
      p.play({0x90, 61, 100}, 1500);
      p.play({0x90, 62, 100});
      p.block(1000);
      expectEqual(p.midi.late(), uint64_t{1});
      expectEqual(p.midi.refused(), uint64_t{0});
    });
    test("tell what was refused for its time", [] {
      Player p;
      expectEqual(p.play({0x90, 60, 100, 0x80, 60, 0}, 20 * 48000), false);
      expectEqual(p.midi.refused(), uint64_t{2});
    });
  });

  group("threads", [] {
    test("an editor plays while blocks render", [] {
      EditorMidi midi;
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
        if (midi.play({0x90, key, 100}, std::nullopt, false, now, kRate)) {
          while (!midi.play({0x80, key, 0}, std::nullopt, false, now, kRate)) {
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
