<!--
@license
Copyright (c) Audanika. All Rights Reserved.

Use of this source code is governed by terms that can be
found in the LICENSE file in the root of this package.
-->

# An editor that stays without a view

## Motivation

- An editor lives as long as its view. A plugin that makes its notes in its editor
  falls silent when the host closes the window

## Strategy

- `plugin.json` says how long an editor lives: `"editorLifetime"` is `"view"`, as
  before and by default, or `"instance"`
- The protocol says what an editor without a view needs to know, and the shells do
  the rest

## What is new

- `Settings::keepsEditor`, from `"editorLifetime"`
- Version 6 of the protocol: `AudShellWelcome.editorStays`, and `AudShellHidden`,
  with which an editor answers `AudShellHide` once it has left the window of a view
- An editor that stays gets one welcome, and another one when the host restores a
  state: its own settings are those of before then. Views come with `AudShellPlace`
  and `AudShellShow`, and go with `AudShellHide`
- A host has to process an instance with such an editor also while it is silent
  (`Settings::playsSilently`)

## Open Points

- An editor whose hello names a version below 6 does not answer. A shell whose host
  shares a window with the editor ends such a one with its view
- `AudShellMessage` has one more kind for an editor that switches over all
