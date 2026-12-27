<!--
@license
Copyright (c) Audanika. All Rights Reserved.

Use of this source code is governed by terms that can be
found in the LICENSE file in the root of this package.
-->

# Nodes that go with their editor

## Motivation

- An editor adds nodes for itself: a recorder while the user records, a sampler
  while a sample is tried. They were in the graph of the instance like any other
- A project that was saved in that moment had them. One saved in the middle of a
  take named the file of the take, and did not load on another machine, where
  its folder is missing
- When the window closed in the middle of it, they stayed: the code of an editor
  does not always learn that it ends. A recorder then wrote on for minutes

## Strategy

- The editor says which nodes are temporary (`aud_audio_graph` 1.5), and the
  plugin does the rest: nothing depends on the last words of an editor
- For the project, the presets and the host such a node is not there

## The session

- `GraphSession` remembers the temporary nodes its editor has created and
  removes them in its destructor, in one transaction, right after it ended the
  held notes
- It knows them by their handles: a node that took the id of one meanwhile, e.g.
  with another project, is left alone
- Every `document` names the temporary nodes, so an editor knows those of
  another one

## The engine

- Edits of temporary nodes do not make a graph an edited one. A project that was
  played with presets only stays without a graph of its own
- A project whose graph did not load keeps it, also when an editor adds a node
  to the graph that plays instead. Before, the first node of an editor replaced
  it
- A preset neither reaches a temporary node nor counts it: `takesPreset` and
  `hasOwnNodes` pass over them

## The shells

- `EditObserver.edited` is called for changes of the project only. For temporary
  nodes there is `temporarilyEdited`: the latency may be another one while they
  are there

## Result

- Native tests record with the real recorder. A project saved during the take
  has neither the recorder nor its file and loads without the folder; when the
  session ends, the node is gone and the file complete

## Open Points

- While the host renders no block, the recorder closes its file with the next
  one
- Another state of the project replaces the whole graph, a running take with it
