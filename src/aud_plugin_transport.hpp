// @license
// Copyright (c) Audanika. All Rights Reserved.
//
// Use of this source code is governed by terms that can be
// found in the LICENSE file in the root of this package.

// A host's transport as the transport of the graph: one segment per block
// with the host's tempo and time signature, at the host's position while it
// plays. While it is stopped the clock runs on at the host's tempo from
// where it stood, so that tempo-synced modulation keeps moving while the
// musician plays live; a configuration may stop it instead. The realtime
// thread owns the clock.

#ifndef AUD_PLUGIN_TRANSPORT_HPP
#define AUD_PLUGIN_TRANSPORT_HPP

#include <atomic>
#include <cstdint>

#include "aud_abi.h"

#include "aud_plugin_config.hpp"

namespace aud_plugin {

// #############################################################################
// What a host tells about its transport for one block; a field whose flag is
// false is unknown.
struct HostTransport {
  bool tempoValid = false;
  double tempo = 120;
  bool playing = false;
  // The position in quarter notes.
  bool positionValid = false;
  double position = 0;
  // The start of the current bar in quarter notes.
  bool barValid = false;
  double barStart = 0;
  bool signatureValid = false;
  uint32_t numerator = 4;
  uint32_t denominator = 4;
  // The loop in quarter notes.
  bool looping = false;
  double loopStart = 0;
  double loopEnd = 0;
};

// #############################################################################
// The clock of the graph's transport; see above.
class TransportClock {
 public:
  // ...........................................................................
  // Creates a clock at beat 0 and 120 BPM; `freeRunning` keeps it moving
  // while the host is stopped.
  explicit TransportClock(bool freeRunning = true);

  // ...........................................................................
  // [realtime] Restarts at beat 0 for a new sample rate.
  void reset(double sampleRate);

  // ...........................................................................
  // [realtime] Describes a block of `frames` frames in `segment` and moves
  // on to the next block.
  void advance(const HostTransport& host, uint32_t frames,
               AudTransportSegment* segment);

  // ...........................................................................
  // The beat the next block starts at, in quarter notes.
  double beat() const { return beat_; }

 private:
  bool freeRunning_;
  double sampleRate_ = 48000;
  double beat_ = 0;
  double tempo_ = 120;
  bool started_ = false;
  bool wasPlaying_ = false;
};

// #############################################################################
// Where the transport of the graph stood when a block started, for an editor
// (AudShellTransport).
struct TransportState {
  // In quarter notes per minute.
  double tempo = 120;
  // In quarter notes, as the graph counts them.
  double beat = 0;
  // Whether the host plays, and whether the beat moves.
  bool plays = false;
  bool moving = false;
  // The first frame of the block in the samples of the graph.
  int64_t samplePosition = 0;
  double sampleRate = 48000;
  // When the block was rendered, in the time of aud_clock_now_ns().
  int64_t timeNs = 0;
};

// #############################################################################
// The state of the last block for the other threads: the realtime thread
// writes behind a sequence lock and never waits, a reader tries again when a
// block came in between.
class TransportSnapshot {
 public:
  // ...........................................................................
  // [realtime] Writes the state of a block.
  void write(const TransportState& state) AUD_PLUGIN_NONBLOCKING;

  // ...........................................................................
  // [any other thread] Reads the last state; false before the first block.
  bool read(TransportState* state) const;

 private:
  // Odd while a state is written, 0 before the first.
  std::atomic<uint32_t> generation_{0};
  std::atomic<double> tempo_{120};
  std::atomic<double> beat_{0};
  std::atomic<uint32_t> flags_{0};
  std::atomic<int64_t> samplePosition_{0};
  std::atomic<double> sampleRate_{48000};
  std::atomic<int64_t> timeNs_{0};
};

// #############################################################################
// Picks the states an editor hears: at once when the tempo or the host's
// "plays" changes or the beat jumps, else ten times a second; none twice.
class TransportFilter {
 public:
  // ...........................................................................
  // Whether `state` goes to the editor.
  bool passes(const TransportState& state);

 private:
  bool any_ = false;
  TransportState last_;
};

}  // namespace aud_plugin

#endif  // AUD_PLUGIN_TRANSPORT_HPP
