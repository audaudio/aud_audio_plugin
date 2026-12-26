<!--
@license
Copyright (c) Audanika. All Rights Reserved.

Use of this source code is governed by terms that can be
found in the LICENSE file in the root of this package.
-->

# Let an editor change the graph of its instance

## Motivation

- An editor could set the parameters a host shows and choose a preset. The graph
  itself was fixed when the instance opened
- Editors that hold the pages of an app need more on their first day: the tempo,
  notes at an exact time, longer settings
- App and plugins had no common place for the content of the user

## Strategy

- One new message, `graph`, with kinds inside, instead of a message per edit
- Everything grows in one version of the protocol, 4; older editors and plugins
  keep working
- An instance nobody edited writes the state it always wrote

## The graph

- `GraphSession` takes the messages of one editor and answers: the document, the
  result of an edit, its adoption, messages of nodes. It runs on the control thread
- `AudShellGraph.link` gives an `AudRemoteGraph` its way over the connection
- Other editors, and one whose host chose a preset, get the document again
- A node behind a parameter of the host cannot be removed. An edit of such a
  parameter reaches the host as well, which would restore the old value otherwise
- On iOS an edit that takes memory is refused below a reserve, 64 MB by default

## The state

- A graph that was edited is in the state with its document, as schema 2. Every
  other state keeps schema 1
- A preset chosen afterwards goes to the nodes that are still there

## Time, notes, settings

- `AudShellTransport`: tempo, beat and sample position of the graph, ten times a
  second and at every change
- `AudShellMidi` with `at` waits for its sample; at most 1,024 messages for at most
  ten seconds. With `hostOnly` it leaves the graph out
- When an editor goes, what waits is dropped first, then its notes end
- Settings may have 4 MB

## The input and the shared folder

- `inputs` in `plugin.json` gives the graph an input bus
- `shared:<path>` leads to the container of the app group, or to a folder below
  %LOCALAPPDATA%. `AudSharedFolder` gives an app the same path

## Proof

- The graph changes through text alone while a thread renders, under the thread and
  the address sanitizer
- A note timed to a sample arrives there for blocks of 64, 512, 1,000 and 1,001
  frames
- A test with an editor and an audio thread found that the hand-over between two
  editors ended a note twice; that is repaired

## Open Points

- The Windows parts are not compiled yet
- The reserve of memory is not measured on an iPad
