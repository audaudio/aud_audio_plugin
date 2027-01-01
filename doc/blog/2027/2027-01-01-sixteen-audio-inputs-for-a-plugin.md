<!--
@license
Copyright (c) Audanika. All Rights Reserved.

Use of this source code is governed by terms that can be
found in the LICENSE file in the root of this package.
-->

# Sixteen audio inputs for a plugin

## Motivation

- A plugin with an audio input can record what a host sends. With one stereo
  input it records one thing at a time
- Several microphones of one instrument, or several instruments that play
  together, belong into one take that begins at the same frame for all of them
- A host lets a user switch the inputs of a plugin on and off. The editor of the
  plugin did not know which of them are on, and could not say why one is silent

## Strategy

- `inputs` of `plugin.json` counts up to sixteen. The number is fixed, as a host
  counts the inputs before it loads a state
- Input n of the plugin is input bus n - 1 of its graph. There is nothing in
  between that could mix them up
- The core fills in silence where a host brings nothing, so that the graph still
  gets all its inputs or none
- A project saved with fewer inputs has to open
- The editor hears what the host has switched on, and nothing more. Whether audio
  arrives shows in the level of an input, not in a guess of the plugin

## The render call

```cpp
EngineBlock block;
block.inputs = channels;  // input b has channels[2 * b] and channels[2 * b + 1]
block.numInputs = 16;
```

- A null channel is silence, and so is every input from `numInputs` on
- `numInputs` is 1 by default, so a shell with one input goes on as it is
- One buffer of zeros serves all silent inputs. It is sized with the graph;
  `render` allocates nothing

## Projects with fewer inputs

- The document of a plugin may name fewer inputs than the plugin has, the first
  ones. So may the document in a state
- A host often restores the state that plays already, e.g. when the user undoes
  something else. The engine compares the two documents and then leaves the graph
  alone. One with a single input and the same one with sixteen differ in their
  text, so the inputs are filled in before the comparison. Without that every
  undo would have cut what sounds

## What the editor hears

- The protocol is at version 7. The welcome says how many inputs there are and
  which are on: `AudShellWelcome.audioInputs` and `audioInputsOn`
- `AudShellAudioInputs` follows once behind the welcome, so that no change in
  between gets lost, and then when something changed, ten times a second at most.
  Sixteen switches in a row are one or two messages
- The shell hands the session one atomic number with a bit per input
  (`GraphSession::watchInputs`), and only for an editor of version 7. An older one
  ends its connection at a message it does not know

## Dependency updates

- `aud_audio_graph` loads a document with fewer inputs than the graph has
- Since its version 1.7.1 a late event plays before one without a time. A test
  here expected the other order and was changed

## Result

- New native tests: each of the sixteen inputs at its bus, silence for what is
  missing, a project with one input restored twice, the message and its rhythm, a
  recorder on the inputs 3, 5 and 16
- All native tests pass, also under ThreadSanitizer

## Open Points

- A project saved with sixteen inputs does not open in an older version of the
  plugin with one: that one plays its own graph and keeps the saved one
- The names of the inputs belong to the shell; an editor cannot change them
- Nothing of this has run on Windows yet
