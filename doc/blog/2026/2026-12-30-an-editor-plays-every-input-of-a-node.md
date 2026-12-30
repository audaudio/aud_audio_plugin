<!--
@license
Copyright (c) Audanika. All Rights Reserved.

Use of this source code is governed by terms that can be
found in the LICENSE file in the root of this package.
-->

# An editor plays every input of a node

## Motivation

- An editor plays a node of its graph alone, e.g. to try a sound. It could reach
  the first event input only, and only the next block
- A node that merges several sources tells them apart by their input. And what a
  sequencer plays has to leave ahead of time, because the way from one process
  to the other takes as long as it takes

## Strategy

- Add fields to the message there is, and no second way to play
- Tell the editor what the instance can, so that it asks before it relies on it
- When the editor goes, end what it played and nothing else

## The message `midi`

- `port` names the event input, `at` a sample position of the instance, `event`
  an id. Without them it plays the first input in the next block, as before
- `cancel` takes back what waits: under an id, of a node, or both
- `closeNotes` ends what sounds at an input, whoever plays it
- Every document the instance sends says `playsInputs: true`. An editor that
  does not find it there plays as before

## When the editor goes

- The session follows every note by node, input, channel and key: whether it
  sounds, and what waits for its time (`PlayedNote`)
- Each session has a range of cancel ids for the MIDI of its editor. One call
  takes back all it sent ahead, and nothing of others
- A note that sounds then gets its note off, at its input. One that never
  sounded gets none, because somebody else may hold the same key
- The control thread knows the time up to a block only. Where that leaves open
  whether a note sounds, it counts as sounding
- It does not close the inputs: the host or another editor may play them too

## Dependency updates

- `aud_audio_graph` closes the notes of one input (`aud_graph_close_notes`),
  takes back a range of ids at once (`aud_graph_cancel_ids`) and also an event
  that arrived together with its cancellation

## Result

- Ten new tests play a node with eight inputs through the text of the protocol,
  also under the thread sanitizer: every note ends once, and nothing sounds
  after the editor

## Open Points

- What an editor sends to the MIDI output of the host does not name a source yet
