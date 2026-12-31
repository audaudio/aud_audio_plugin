<!--
@license
Copyright (c) Audanika. All Rights Reserved.

Use of this source code is governed by terms that can be
found in the LICENSE file in the root of this package.
-->
# A test that a message wakes

## Motivation

- What arrives at the second input must reach the editor at once. A native test
  measures it: the middle of 21 notes has to stay below 8 ms
- On Windows the test failed every time, though the engine was fast. It looked
  every 100 µs whether the note was there, and with the timer Windows gives a
  process by default such a short sleep takes about 16 ms
- A test that always fails there hides the day on which it is right

## Strategy

- The test waits for the message itself, not for a point in time. So the timer
  of the system no longer counts
- The timer stays as it is. A finer one, set by the test, would measure an
  engine that no host runs
- Broken copies of the engine show that the test still notices what it is for

## The test

- The far end of the session in `aud_plugin_graph_test.cpp` tells a condition
  variable about each message; `Editor::await` waits there for a number of
  messages, two seconds at most
- The pause of 3 ms between two notes is gone. It ended with the same tick of
  the timer as the idle wait of the control thread, 10 ms, so on Windows a
  note that woke nobody still seemed to arrive at once
- Now each note follows the last one directly, when the control thread has just
  gone to sleep. One that does not wake it waits for the whole idle wait
- The limit is still 8 ms, and the engine is unchanged

## Result

Measured on Windows 11 with the default timer, the middle of 21 notes:

| Engine | Middle | Test |
| --- | --- | --- |
| as it is | 0.012 ms | passes |
| the second input does not wake the control thread | 15.8 ms | fails |
| the second input waits for the round of the notifications | 47 ms | fails |

- All 170 native tests pass on Windows

## Open Points

- The new test has not run on a Mac yet
- "stays in the project when it does not load" can fail when several runs of the
  tests go at the same time: it always uses the same temporary folder. A single
  run is not affected
