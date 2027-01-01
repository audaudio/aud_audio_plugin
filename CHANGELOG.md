# Changelog

## 1.9.0 - 2027-01-01

### Added

- Give a plugin up to sixteen stereo audio inputs
- Tell an editor which audio inputs the host has switched on, with version 7 of the
shell protocol

### Changed

- Load projects that were saved with fewer inputs; an older version with fewer
inputs plays its own graph for a project saved with more and keeps the saved one
- The audio inputs were not run on Windows yet

## 1.8.0 - 2027-01-01

### Changed

- Give the default port names at least two digits

## 1.7.0 - 2027-01-01

### Changed

- Merge what several sources play at a MIDI output

## 1.6.1 - 2026-12-31

### Changed

- Let the test of the second input pass on Windows
- Describe the test that a message wakes

## 1.6.0 - 2026-12-30

### Changed

- Let an editor stay without a view
- Reach an editor that stays and lose no end of a note
- Play what is late before what plays at once

## 1.5.0 - 2026-12-30

### Changed

- Let an editor play every input of a node ahead of time

## 1.4.1 - 2026-12-30

### Changed

- Use placeholder names in the docs and tests

## 1.4.0 - 2026-12-30

### Changed

- Give an instance MIDI ports in its configuration
- Send editor MIDI to one output and count what is lost
- Hand the second MIDI input to the editor
- Describe MIDI ports and the second input

### Removed

- Pass the tests and their coverage on Windows

## 1.3.0 - 2026-12-27

### Removed

- Remove the temporary nodes of an editor with its session

## 1.2.0 - 2026-12-26

### Changed

- Record the input of a plugin
- Let an editor play one node

## 1.1.1 - 2026-12-26

### Changed

- Compile every vendored source of the effects

## 1.1.0 - 2026-12-26

### Changed

- Upgrade the SDK, the dependencies and the DNA
- Let an editor change the graph of its instance
- Tell editors the transport and play their MIDI at a time
- Share a folder between an app and its plugins
- Describe the graph session and version 4 of the protocol
- Keep a graph that does not load in the project

## 1.0.0 - 2026-11-14

### Changed

- Require Flutter 3.50 and Dart 3.14, build the DNA

## 0.1.2 - 2026-10-29

## 0.1.1 - 2026-10-28

### Changed

- Upgrade the dependencies and the DNA layers

- Upgrade dna_audanika to ^0.1.0

- Upgrade helix to ^1.14.0

- Set the identity the DNA layers ask for in dna/_vars.json

- Add the blog post of this change, in English and German

- Bring the README to the README template, in English and German

## 0.1.0 - 2026-10-26

### Added

- Add the initial version
- Add the format-agnostic core of the plugin shells

### Changed

- Name aud_audio_auv3 among the users of the core
- Log the graph's diagnostics and the sample cache's use
- Describe the engine's diagnostics in the README
- Test the semaphore, the build module and the diagnostics
