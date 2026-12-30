<!--
@license
Copyright (c) Audanika. All Rights Reserved.

Use of this source code is governed by terms that can be
found in the LICENSE file in the root of this package.
-->

# MIDI ports and a second input

## Motivation

- An editor plays more than one stream of MIDI: a part per track, a part per
  instrument. With one MIDI output a host records them all on one track
- An editor also answers MIDI that does not belong to the graph: a controller
  surface, a sequencer of the host. That needs a way in that ends at the
  editor, not at the nodes
- Both have to hold their time to the frame, also when an output is full, and
  an editor has to learn when something was lost

## Strategy

- `plugin.json` gets two keys: `midiPorts`, the further outputs (0 to 255),
  and `remoteInput`, the name of a second input. A plugin without them stays
  what it was
- The core keeps the names of the outputs and puts them into the state; a
  shell only shows them
- Shell protocol version 5: `AudShellPortNames`, `AudShellMidi.port`,
  `AudShellRemoteMidi`, `AudShellMidiStatus`, and `midiPorts` and
  `hasRemoteInput` in the welcome
- What waits for its time is a heap with room by the number of outputs

## Configuration and names

- `Settings` reads `midiPorts` and `remoteInput`; `ShellState` keeps `ports`,
  only while a name differs from its default, so an untouched instance writes
  the bytes it wrote before
- `Ports` holds the names: "Port 1" until an editor names them, a list of
  another length refused, a name cut to 127 code units of UTF-16 at a
  character, an empty one back to the default

## The MIDI of an editor

- `EditorMidiMessage.port` sends a message to one output only, for the host
- `EditorMidi::prepare(outputs)` makes room before the first block: 1,024
  places without outputs, 256 per output with them, 16,384 for 64; half of
  them stay kept for what ends a note
- The waiting messages are a heap by time and arrival: one of 16,384 places
  costs no more per block than a short list
- Held notes and pedals are kept per way - the graph, the first output, each
  further output - in words of 64 bits; an editor that goes ends them where
  they sound
- `refused()` and `late()` count what found no room or came behind its time

## The second input

- `RemoteMidi` is a ring of 4,096 messages from the realtime thread, with a
  count of what found no room
- `Engine::pushRemote` puts a message in and wakes the control thread, which
  hands it on to every `EngineListener::remoteMidi` at once
- `GraphSession` sends an editor of version 5 `remoteMidi` with the sample
  position of each message, and `midiStatus` when a count changed, ten times
  a second at most; the log gets a line a second at most

```mermaid
flowchart LR
  rt[realtime thread] -- pushRemote --> ring[RemoteMidi]
  ring -- wake --> ctl[control thread]
  ctl -- remoteMidi --> s[GraphSession]
  s -- remoteMidi / midiStatus --> e[editor]
  e -- AudShellMidi.port --> em[EditorMidi heap]
  em -- block --> out[output n]
```

## Tests

- Native: the names, the keys and their limits, the state with and without
  `ports`, the heap against a sorted list for blocks of 64 and 1,000 frames,
  the room at 0, 1 and 64 outputs, held notes at three outputs, the counts,
  the ring between two threads, `midiStatus` and `remoteMidi` of the session
- Dart: every new message as JSON there and back; a welcome of version 4
  names no ports

## Open Points

- A shell makes the outputs and the second input of its format; one that does
  not names no outputs in its welcome
- ThreadSanitizer runs on a Mac only; the tests ran on Windows
