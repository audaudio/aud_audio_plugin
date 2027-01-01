<!--
@license
Copyright (c) Audanika. All Rights Reserved.

Use of this source code is governed by terms that can be
found in the LICENSE file in the root of this package.
-->

# A tone leaves a MIDI output once

## Motivation

- An editor plays the MIDI outputs of its plugin from several places, e.g. an
  arpeggiator and a keyboard at one output
- When both played the same key, the track behind the output got two notes, and
  the first note off ended both

## Strategy

- Let a message name who plays it, and nothing else change: one that names
  nobody leaves as before
- Use the rules `aud_audio_graph` has for the inputs of a node, one set per
  output. They know no graph
- Count a message when it sounds and not when it arrives, because an editor
  sends ahead of time

## Sources at an output

- `AudShellMidi.source` is a number from 0 to 63 and counts with a `port`
- Of a tone the first note on leaves and the last note off, each at its time. A
  note off of a source that does not hold the tone is dropped while another one
  does
- All notes off and its relatives end their channel for every source; everything
  else leaves as it comes
- `AudShellPortRetrigger` says per channel whether a note on in between strikes
  the tone again. It travels with the MIDI, so it counts from its place on
- `AudShellWelcome.mergesSources` tells an editor that the shell hands the
  source on

## In the core

- `EditorMidi` keeps a table of 256 holds per output, 2 KB, made with the room
  of the outputs. Nothing allocates in a block
- The rules stand between the messages that are due and the notes the core
  follows per output. So when the editor goes, what left an output ends there,
  once
- The next editor finds nothing held and every channel striking again
- A host may refuse a message when its list is full, and gets it again with the
  next block. The rules count a message only once all that leaves for it was
  taken. Of a tone struck again the note off may leave with one block and the note
  on with the next; neither is sent twice

## Dependency updates

- `aud_audio_graph` has the rules in a header of their own,
  `aud_graph_note_merge_rules.hpp`

## Result

- Seven new tests play outputs from several sources, at once and with times, in
  blocks of 64 and 1,000 frames, also under the thread sanitizer
- Four more refuse messages: a host without room gets the same notes in the same
  order as one with room, over 20,000 random messages of four sources

## Open Points

- An output counts only what names its source. An editor that sends both ways at
  one output can still double a tone
- An output keeps 256 holds. A note on beyond them is refused and counted in
  `AudShellMidiStatus.refused`
- "MIDI Out" has no sources
