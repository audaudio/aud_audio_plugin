<!--
@license
Copyright (c) Audanika. All Rights Reserved.

Use of this source code is governed by terms that can be
found in the LICENSE file in the root of this package.
-->
# Default port names that stay in order

## Motivation

- A plugin with further MIDI outputs offers them under default names until an
  editor names them. These were "Port 1", "Port 2" to "Port 64"
- A DAW may sort its list of inputs by name. "Port 10" then stands between
  "Port 1" and "Port 2", and the output somebody looks for is hard to find
- The defaults also got stuck in projects. Once an editor had named a single
  output, the state held the names of all of them, the defaults too, and no
  later default could reach such a project

## Strategy

- Put zeros in front of the number, so that the order by name is the order of
  the outputs
- Let the number of outputs decide how many digits there are, as the
  configuration allows up to 255 of them
- Keep defaults out of the state: what nobody named, nobody has to keep
- Leave the format of the state and the protocol of the editor as they are

## The names

- `Ports::defaultName` gives the number as many digits as the number of outputs
  has, at least two

| Outputs | First | Last |
| --- | --- | --- |
| 9 | Port 01 | Port 09 |
| 64 | Port 01 | Port 64 |
| 99 | Port 01 | Port 99 |
| 100 | Port 001 | Port 100 |
| 255 | Port 001 | Port 255 |

- It is no longer static, as it has to know the number of outputs
- An editor that sends an empty name still gets the default of that output

## The state

- `Ports::saved` writes an output with its default name as an empty text:
  `["Bass", "Drums", ""]` in place of `["Bass", "Drums", "Port 3"]`
- `Ports::restore` already turned an empty text into the default, so a plugin
  built before this change reads the new states too and shows its own defaults
- An instance in which no output has a name of its own still writes no list
- A project whose plugin later gets more outputs shows one kind of default, not
  a mix of two and three digits

## Result

- New native tests cover the digits at 9, 64, 99, 100 and 255 outputs, the order
  after sorting, a state with unnamed outputs and one with old defaults
- All 185 native tests pass on Windows

## Open Points

- A state that already holds "Port 3" for an output keeps that name. It could be
  one somebody chose, so it is not rewritten
- The tests have not run on a Mac yet
