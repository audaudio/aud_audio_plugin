<!--
@license
Copyright (c) Audanika. All Rights Reserved.

Use of this source code is governed by terms that can be
found in the LICENSE file in the root of this package.
-->

# Name MIDI outputs and hear a second input

## Motivation

- A plugin had one MIDI output. An editor that plays many voices could not hand
  them to a host one by one, so that each is recorded on a track of its own
- What a host sent into the plugin reached the graph and never the editor: a
  track could not play the editor
- 1,024 messages of an editor could wait for their time, half of them kept for
  the ends of notes. What was beyond got lost, and the editor did not hear of it

## Strategy

- An output is a number: 0 is "MIDI Out", 1 to 255 are the further ones. A host
  counts them once, so their number is in `plugin.json`; only their names move
- What names an output is for the host only and leaves the graph alone
- The second input is on the clock of the graph, as the times of an editor are.
  An answer that adds a fixed number to the time of its cause keeps the rhythm

## The outputs

- `"midiPorts"` in `plugin.json`, from 0 to 255
- `Ports` keeps their names: cut to 127 units of UTF-16 between two characters,
  "Port 12" for one without. It tells whether a name changed, so a shell tells
  its host only then
- The state has the key `"ports"` once a name is no default. Without it a state is
  byte for byte what it was, and a plugin of before passes over it
- `AudShellPortNames` names all of them, `AudShellMidi.port` plays one

## The room

- 1,024 places without further outputs, 256 for each with them, 16,384 for 64.
  Half stays for what ends a note or lifts the pedal
- The list that was kept in order became a heap: a message out of order no longer
  moves all behind it, and no block moves what is left
- The notes an editor holds are known per output. An editor that goes ends them
  where they sound
- A host whose list of events is full gets the rest with the next blocks, in its
  order: a note does not lose its end
- `AudShellMidiStatus` counts what was refused, what came late and what of the
  second input was lost, ten times a second at most

## The second input

- `"remoteInput"` names it. `Engine::pushRemote` takes its events on the realtime
  thread, the control thread hands them on as soon as it wakes, not in its round of
  33 ms
- `AudShellRemoteMidi` carries each message with the sample position it arrived at,
  whole blocks at a time and by time: a host hands over controllers before notes

## Proof

- A random row of messages leaves the heap in the order the list gave, in blocks of
  64 and of 1,000 frames
- 64 outputs take a hundred timed controllers each and refuse none
- The tests with threads pass under ThreadSanitizer, which
  `node scripts/test-native.js --tsan` runs now

## Open Points

- `AudShellMessage` is sealed: an editor that switches over every kind gets three
  more
- An editor asks the welcome before it uses an output. An instance of an older
  version would play the message in its graph
