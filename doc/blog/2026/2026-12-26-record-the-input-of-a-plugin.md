<!--
@license
Copyright (c) Audanika. All Rights Reserved.

Use of this source code is governed by terms that can be
found in the LICENSE file in the root of this package.
-->

# Record the input of a plugin

## Motivation

- A plugin could have an audio input, but no node that records it: the build had no
  recipe for the recorder of `aud_audio_file`
- A project that was saved before a plugin had an input lost its graph
- A program the DAW chose while no editor was open mixed two sounds: the graph of an
  editor kept its instruments and got the effects of the program

## Strategy

- Prove the whole way natively: an editor adds the recorder, the host sends audio, and a
  file is there
- A graph an editor has made belongs to the editor

## The recorder

- The recipe takes the C++ sources of the package and libFLAC by its manifest, with the
  defines of the build hook. The native test links it beside the sampler, which brings
  the same decoders. That needs `aud_audio_file` 1.2.2, which hides its own
- `aud_plugin_editor_test` records 4,800 frames from a sample on into a FLAC file, by
  the messages an editor sends

## Older projects

- `restoreGraph` takes a document without an input, as `aud_audio_graph` 1.3.1 does

## Programs

- A graph an editor has changed takes a preset as a whole or not at all: it refuses one
  when a node refuses its part, or when nodes are gone and others are there. The program
  counts as chosen, and the next editor sees it
- If a node is only missing, e.g. because the project is older, the others take the
  preset as before

## Try one node

- An editor plays one node alone with `graph.sendMidi`, e.g. a sampler beside the sound.
  These are events like those of the host, so the graph ends them with the node
- The session of the editor keeps what it holds, and ends it when the editor goes. A test
  lets the editor vanish in the middle of a note

## Open Points

- The recipe did not run on Windows yet
- Without an editor the DAW shows a new program, and the sound of before plays on
