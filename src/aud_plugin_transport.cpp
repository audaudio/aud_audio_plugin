// @license
// Copyright (c) Audanika. All Rights Reserved.
//
// Use of this source code is governed by terms that can be
// found in the LICENSE file in the root of this package.

#include "aud_plugin_transport.hpp"

#include <cmath>

namespace aud_plugin {

namespace {

// A jump of the host's position by more than this, in quarter notes, is a
// discontinuity; a playing host's position drifts by rounding only.
constexpr double kJump = 1e-3;

int64_t ticksOf(double quarterNotes) {
  return static_cast<int64_t>(
      std::llround(quarterNotes * static_cast<double>(AUD_BEAT_FACTOR)));
}

}  // namespace

// #############################################################################
TransportClock::TransportClock(bool freeRunning) : freeRunning_(freeRunning) {}

// .............................................................................
void TransportClock::reset(double sampleRate) {
  sampleRate_ = sampleRate > 0 ? sampleRate : 48000;
  beat_ = 0;
  started_ = false;
  wasPlaying_ = false;
}

// .............................................................................
void TransportClock::advance(const HostTransport& host, uint32_t frames,
                             AudTransportSegment* segment) {
  if (host.tempoValid && std::isfinite(host.tempo) && host.tempo > 0) {
    tempo_ = host.tempo;
  }
  uint32_t flags = 0;
  const bool following = host.playing && host.positionValid &&
                         std::isfinite(host.position);
  if (following) {
    if (!started_ || !wasPlaying_ || std::fabs(host.position - beat_) > kJump) {
      flags |= AUD_SEGMENT_DISCONTINUITY;
    }
    beat_ = host.position;
  } else if (!started_) {
    flags |= AUD_SEGMENT_DISCONTINUITY;
  }
  const bool moving = following || freeRunning_;
  if (moving) flags |= AUD_SEGMENT_PLAYING;
  if (host.looping && host.loopEnd > host.loopStart) {
    flags |= AUD_SEGMENT_LOOPING;
  }

  const uint32_t numerator = host.signatureValid && host.numerator > 0
                                 ? host.numerator
                                 : 4;
  const uint32_t denominator = host.signatureValid && host.denominator > 0
                                   ? host.denominator
                                   : 4;
  // The bar's start: the host's while it follows the host, else counted from
  // beat 0 in bars of the time signature.
  double barStart = 0;
  if (following && host.barValid && std::isfinite(host.barStart)) {
    barStart = host.barStart;
  } else {
    const double barLength = numerator * 4.0 / denominator;
    barStart = std::floor(beat_ / barLength) * barLength;
  }

  *segment = AudTransportSegment{};
  segment->struct_size = sizeof(AudTransportSegment);
  segment->sample_offset = 0;
  segment->frames = frames;
  segment->flags = flags;
  segment->beat = ticksOf(beat_);
  segment->tempo = tempo_;
  segment->tempo_increment = 0;
  segment->bar_start = ticksOf(barStart);
  segment->time_signature_numerator = numerator;
  segment->time_signature_denominator = denominator;
  segment->loop_start = ticksOf(host.loopStart);
  segment->loop_end = ticksOf(host.loopEnd);

  if (moving) beat_ += frames / sampleRate_ * tempo_ / 60.0;
  started_ = true;
  wasPlaying_ = following;
}

// #############################################################################
namespace {

constexpr uint32_t kPlays = 1;
constexpr uint32_t kMoving = 2;

// How often an editor hears of a transport that goes on as it did, and by how
// many quarter notes the beat may differ from what it expects.
constexpr double kReportSeconds = 0.1;
constexpr double kReportJump = 0.01;

}  // namespace

// .............................................................................
void TransportSnapshot::write(const TransportState& state) AUD_PLUGIN_NONBLOCKING {
  const uint32_t generation = generation_.load(std::memory_order_relaxed);
  generation_.store(generation + 1, std::memory_order_relaxed);
  std::atomic_thread_fence(std::memory_order_release);
  tempo_.store(state.tempo, std::memory_order_relaxed);
  beat_.store(state.beat, std::memory_order_relaxed);
  flags_.store((state.plays ? kPlays : 0) | (state.moving ? kMoving : 0),
               std::memory_order_relaxed);
  samplePosition_.store(state.samplePosition, std::memory_order_relaxed);
  sampleRate_.store(state.sampleRate, std::memory_order_relaxed);
  timeNs_.store(state.timeNs, std::memory_order_relaxed);
  // Never 0 again: that says that no block rendered.
  const uint32_t next = generation + 2;
  generation_.store(next == 0 ? 2 : next, std::memory_order_release);
}

// .............................................................................
bool TransportSnapshot::read(TransportState* state) const {
  for (;;) {
    const uint32_t before = generation_.load(std::memory_order_acquire);
    if (before == 0) return false;
    if (before % 2 != 0) continue;
    state->tempo = tempo_.load(std::memory_order_relaxed);
    state->beat = beat_.load(std::memory_order_relaxed);
    const uint32_t flags = flags_.load(std::memory_order_relaxed);
    state->plays = (flags & kPlays) != 0;
    state->moving = (flags & kMoving) != 0;
    state->samplePosition = samplePosition_.load(std::memory_order_relaxed);
    state->sampleRate = sampleRate_.load(std::memory_order_relaxed);
    state->timeNs = timeNs_.load(std::memory_order_relaxed);
    std::atomic_thread_fence(std::memory_order_acquire);
    if (generation_.load(std::memory_order_relaxed) == before) return true;
  }
}

// #############################################################################
bool TransportFilter::passes(const TransportState& state) {
  if (any_) {
    const int64_t frames = state.samplePosition - last_.samplePosition;
    if (frames == 0) return false;
    const double seconds = static_cast<double>(frames) / state.sampleRate;
    const double expected =
        last_.beat + (last_.moving ? seconds * last_.tempo / 60.0 : 0);
    const bool changed = state.tempo != last_.tempo ||
                         state.plays != last_.plays ||
                         state.sampleRate != last_.sampleRate || frames < 0 ||
                         std::fabs(state.beat - expected) > kReportJump;
    if (!changed && seconds < kReportSeconds) return false;
  }
  any_ = true;
  last_ = state;
  return true;
}

}  // namespace aud_plugin
