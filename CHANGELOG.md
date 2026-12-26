# Changelog

## Unreleased

### Changed

- Upgrade the SDK, the dependencies and the DNA
- Let an editor change the graph of its instance
- Tell editors the transport and play their MIDI at a time
- Share a folder between an app and its plugins
- Describe the graph session and version 4 of the protocol
- Keep a graph that does not load in the project

A project with a missing file plays the graph of the plugin and is saved as it was
A value the host hands back does not end the ramp or the time of an edit
Parameters an editor sets while the host renders nothing count
Projects with many nodes open again and again, a preset asked for before a save is in it
The notes and the sustain pedal of an editor end also when its queue is full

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
