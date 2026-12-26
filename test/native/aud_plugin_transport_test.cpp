// @license
// Copyright (c) Audanika. All Rights Reserved.
//
// Use of this source code is governed by terms that can be
// found in the LICENSE file in the root of this package.

// A host's transport as the graph's (aud_plugin_transport.hpp).

#include "aud_plugin_transport.hpp"

#include <atomic>
#include <thread>

#include "aud_transport.h"
#include "aud_plugin_harness.hpp"

using namespace aud_plugin;
using aud_plugin_test::expectEqual;
using aud_plugin_test::expectNear;
using aud_plugin_test::group;
using aud_plugin_test::test;

namespace {

double beatOf(const AudTransportSegment& segment) {
  return aud_beats_from_ticks(segment.beat);
}

bool has(const AudTransportSegment& segment, uint32_t flag) {
  return (segment.flags & flag) != 0;
}

}  // namespace

int main() {
  group("TransportSnapshot", [] {
    test("reads what was written last, and nothing before", [] {
      TransportSnapshot snapshot;
      TransportState state;
      expectEqual(snapshot.read(&state), false);
      state.tempo = 90;
      state.beat = 4.5;
      state.plays = true;
      state.samplePosition = 1000;
      state.sampleRate = 44100;
      state.timeNs = 7;
      snapshot.write(state);
      TransportState read;
      expectEqual(snapshot.read(&read), true);
      expectNear(read.tempo, 90, 0);
      expectNear(read.beat, 4.5, 0);
      expectEqual(read.plays, true);
      expectEqual(read.moving, false);
      expectEqual(read.samplePosition, int64_t{1000});
      expectNear(read.sampleRate, 44100, 0);
      expectEqual(read.timeNs, int64_t{7});
    });
    test("is never read torn while it is written", [] {
      TransportSnapshot snapshot;
      std::atomic<bool> stop{false};
      std::thread writer([&] {
        for (int64_t i = 1; !stop; ++i) {
          TransportState state;
          state.tempo = static_cast<double>(i);
          state.beat = static_cast<double>(i);
          state.samplePosition = i;
          state.timeNs = i;
          snapshot.write(state);
        }
      });
      int torn = 0;
      int64_t last = 0;
      for (int i = 0; i < 200000; ++i) {
        TransportState state;
        if (!snapshot.read(&state)) continue;
        const double n = static_cast<double>(state.samplePosition);
        if (state.tempo != n || state.beat != n ||
            state.timeNs != state.samplePosition || state.samplePosition < last) {
          torn += 1;
        }
        last = state.samplePosition;
      }
      stop = true;
      writer.join();
      expectEqual(torn, 0);
    });
  });

  group("TransportFilter", [] {
    test("passes ten states a second, and every change", [] {
      TransportFilter filter;
      TransportState state;
      state.moving = true;
      int passed = 0;
      const auto step = [&](int64_t frames) {
        state.samplePosition += frames;
        state.beat += static_cast<double>(frames) / 48000 * state.tempo / 60;
        return filter.passes(state);
      };
      expectEqual(filter.passes(state), true);
      expectEqual(filter.passes(state), false);
      for (int i = 0; i < 100; ++i) passed += step(480) ? 1 : 0;
      expectEqual(passed, 10);
      state.tempo = 140;
      expectEqual(step(480), true);
      expectEqual(step(480), false);
      state.plays = true;
      expectEqual(step(480), true);
      state.beat = 100;
      expectEqual(step(480), true);
      expectEqual(step(480), false);
      // A beat that stands still is no jump.
      state.moving = false;
      step(4800);
      state.samplePosition += 480;
      expectEqual(filter.passes(state), false);
      // The graph was prepared again and counts from the start.
      state.samplePosition = 0;
      expectEqual(filter.passes(state), true);
    });
  });

  group("a stopped host", [] {
    test("the free clock plays at the host's tempo from beat 0", [] {
      TransportClock clock(true);
      clock.reset(48000);
      HostTransport host;
      host.tempoValid = true;
      host.tempo = 60;
      AudTransportSegment segment{};
      clock.advance(host, 24000, &segment);
      expectEqual(has(segment, AUD_SEGMENT_PLAYING), true);
      expectEqual(has(segment, AUD_SEGMENT_DISCONTINUITY), true);
      expectNear(beatOf(segment), 0, 1e-9);
      expectNear(segment.tempo, 60, 1e-9);
      clock.advance(host, 24000, &segment);
      expectEqual(has(segment, AUD_SEGMENT_DISCONTINUITY), false);
      expectNear(beatOf(segment), 0.5, 1e-6);
    });
    test("without the free clock the beat stands", [] {
      TransportClock clock(false);
      clock.reset(48000);
      HostTransport host;
      AudTransportSegment segment{};
      clock.advance(host, 48000, &segment);
      clock.advance(host, 48000, &segment);
      expectEqual(has(segment, AUD_SEGMENT_PLAYING), false);
      expectNear(beatOf(segment), 0, 1e-9);
      expectNear(segment.tempo, 120, 1e-9);
    });
  });

  group("a playing host", [] {
    test("is followed, a jump is a discontinuity", [] {
      TransportClock clock(true);
      clock.reset(48000);
      HostTransport host;
      host.tempoValid = true;
      host.tempo = 120;
      host.playing = true;
      host.positionValid = true;
      host.position = 8;
      AudTransportSegment segment{};
      clock.advance(host, 24000, &segment);
      expectEqual(has(segment, AUD_SEGMENT_DISCONTINUITY), true);
      expectNear(beatOf(segment), 8, 1e-6);
      host.position = 9;  // 24000 frames at 120 BPM: one beat on
      clock.advance(host, 24000, &segment);
      expectEqual(has(segment, AUD_SEGMENT_DISCONTINUITY), false);
      host.position = 32;
      clock.advance(host, 24000, &segment);
      expectEqual(has(segment, AUD_SEGMENT_DISCONTINUITY), true);
      expectNear(beatOf(segment), 32, 1e-6);
    });
    test("a stop keeps the beat moving on from where the host stood", [] {
      TransportClock clock(true);
      clock.reset(48000);
      HostTransport host;
      host.tempoValid = true;
      host.tempo = 120;
      host.playing = true;
      host.positionValid = true;
      host.position = 4;
      AudTransportSegment segment{};
      clock.advance(host, 24000, &segment);
      host.playing = false;
      clock.advance(host, 24000, &segment);
      expectEqual(has(segment, AUD_SEGMENT_PLAYING), true);
      expectNear(beatOf(segment), 5, 1e-6);
    });
    test("time signature, bar and loop", [] {
      TransportClock clock(true);
      clock.reset(44100);
      HostTransport host;
      host.playing = true;
      host.positionValid = true;
      host.position = 7.5;
      host.barValid = true;
      host.barStart = 6;
      host.signatureValid = true;
      host.numerator = 3;
      host.denominator = 4;
      host.looping = true;
      host.loopStart = 4;
      host.loopEnd = 16;
      AudTransportSegment segment{};
      clock.advance(host, 512, &segment);
      expectEqual(segment.time_signature_numerator, 3u);
      expectEqual(segment.time_signature_denominator, 4u);
      expectNear(aud_beats_from_ticks(segment.bar_start), 6, 1e-9);
      expectEqual(has(segment, AUD_SEGMENT_LOOPING), true);
      expectNear(aud_beats_from_ticks(segment.loop_end), 16, 1e-9);
      expectEqual(segment.frames, 512u);
    });
  });
  return aud_plugin_test::finish();
}
