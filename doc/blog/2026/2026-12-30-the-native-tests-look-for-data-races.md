<!--
@license
Copyright (c) Audanika. All Rights Reserved.

Use of this source code is governed by terms that can be
found in the LICENSE file in the root of this package.
-->

# The native tests look for data races

## Motivation

- The editor of an instance, its control thread and the realtime thread of the
  host hand MIDI, counts and names to each other without locks on the realtime
  side. A race there shows once in a thousand blocks or never
- The tests that run several threads passed, which says nothing about a race

## Strategy

- The ThreadSanitizer of clang over the tests that exist, no new kind of test
- One option of the script that builds them, so that it is run the same way each
  time

## The option

- `node scripts/test-native.js --tsan` compiles the tests, the core and the graph
  engine with `-fsanitize=thread` and runs them; a name behind it chooses tests as
  before
- It runs on macOS only; on Windows the script says so and stops
- Objects are cached by their flags, so both kinds of builds lie side by side

## What it found

- Nothing in the tests of the outputs, the editor MIDI, the second input, the
  engine, the graph, the editor, the clock and the transport

## Open Points

- The nightly checks do not run it
