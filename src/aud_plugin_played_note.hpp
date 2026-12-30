// @license
// Copyright (c) Audanika. All Rights Reserved.
//
// Use of this source code is governed by terms that can be
// found in the LICENSE file in the root of this package.

// One note an editor plays on an input of a node: whether it sounds, and the
// note ons and offs that wait for their time. It answers what has to happen when
// the editor goes, so that no note is left on and no note of somebody else on the
// same key is ended without need.
//
// The control thread knows the time only up to a block: `now` is where the block
// begins that plays next, or the one that plays right now. An event at once lands
// in one of the two. Where that leaves open whether a note sounds, it counts as
// sounding: a note off too many is heard less than one too few.

#ifndef AUD_PLUGIN_PLAYED_NOTE_HPP
#define AUD_PLUGIN_PLAYED_NOTE_HPP

#include <algorithm>
#include <cstdint>
#include <vector>

namespace aud_plugin {

// #############################################################################
class PlayedNote {
 public:
  // ...........................................................................
  // A note on or off at once; `block` is the length of the longest block.
  void play(bool isOn, int64_t now, int64_t block) {
    settle(now);
    if (!isOn) {
      end(now);
      return;
    }
    // A note off that waits for one of the two blocks may come before it.
    ahead_.erase(std::remove_if(ahead_.begin(), ahead_.end(),
                                [now, block](const Ahead& event) {
                                  return !event.isOn && event.at < now + block;
                                }),
                 ahead_.end());
    begin(now + block);
  }

  // ...........................................................................
  // One at a sample position, under the cancel id `id`.
  void playAt(bool isOn, int64_t at, uint32_t id, int64_t now, int64_t block) {
    if (at <= now) {
      play(isOn, now, block);
      return;
    }
    settle(now);
    const auto place = std::upper_bound(
        ahead_.begin(), ahead_.end(), at,
        [](int64_t time, const Ahead& event) { return time < event.at; });
    ahead_.insert(place, Ahead{at, id, isOn});
  }

  // ...........................................................................
  // What waits under `id` was taken back, or everything for 0. A note on the
  // block that plays right now may have had already counts as sounding.
  void takeBack(uint32_t id, int64_t now, int64_t block) {
    settle(now);
    const auto isMeant = [id](const Ahead& event) {
      return id == 0 || event.id == id;
    };
    for (const Ahead& event : ahead_) {
      if (isMeant(event) && event.isOn && event.at < now + block) sounds_ = true;
    }
    ahead_.erase(std::remove_if(ahead_.begin(), ahead_.end(), isMeant),
                 ahead_.end());
  }

  // ...........................................................................
  // The graph ended what sounds at the input; what waits stays.
  void close(int64_t now) {
    settle(now);
    sounds_ = false;
    struckUntil_ = 0;
  }

  // ...........................................................................
  // The note offs it takes to end the note once everything that waits is taken
  // back: none for one that does not sound, and two for one that was struck again
  // a moment ago. In one block the graph puts the first note off of a sounding
  // note before a note on, and the second one ends that.
  int endsNeeded(int64_t now, int64_t block) {
    takeBack(0, now, block);
    if (!sounds_) return 0;
    return now < struckUntil_ ? 2 : 1;
  }

  // ...........................................................................
  // Whether nothing sounds and nothing waits.
  bool isOver(int64_t now) {
    settle(now);
    return !sounds_ && ahead_.empty();
  }

 private:
  struct Ahead {
    int64_t at;
    uint32_t id;
    bool isOn;
  };

  // A note on that has its place before `until`. When the note sounds already, a
  // note off up to there does not end it for sure: at one frame the graph takes
  // the first note off of a sounding note before a note on.
  void begin(int64_t until) {
    if (sounds_) struckUntil_ = std::max(struckUntil_, until);
    sounds_ = true;
  }

  void end(int64_t at) {
    if (at >= struckUntil_) sounds_ = false;
  }

  // Applies what has sounded before `now`.
  void settle(int64_t now) {
    auto next = ahead_.begin();
    for (; next != ahead_.end() && next->at < now; ++next) {
      if (next->isOn) {
        begin(next->at + 1);
      } else {
        end(next->at);
      }
    }
    ahead_.erase(ahead_.begin(), next);
  }

  // By their time, those of one time in the order they came.
  std::vector<Ahead> ahead_;
  bool sounds_ = false;
  // Where the last note on that struck the sounding note again has its place at
  // the latest.
  int64_t struckUntil_ = 0;
};

}  // namespace aud_plugin

#endif  // AUD_PLUGIN_PLAYED_NOTE_HPP
