# Changelog

## Unreleased

### Changed

- Upgrade the SDK, the dependencies and the DNA
- Let an editor change the graph of its instance
- Tell editors the transport and play their MIDI at a time

AudShellTransport names tempo, beat and sample position of the graph
AudShellMidi takes a sample position and can go to the host only
Editors keep settings of up to 4 MB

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
