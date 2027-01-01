# aud_audio_plugin

English | [Deutsch](README.de.md)

[![CI](https://github.com/audaudio/aud_audio_plugin/actions/workflows/quick_check.yaml/badge.svg)](https://github.com/audaudio/aud_audio_plugin/actions/workflows/quick_check.yaml)

Format-agnostic core of the plugin shells of the Audanika Audio Engine:
engine over the headless host, plugin configuration, presets, state, MIDI
and transport. Runs on macOS, iOS and Windows.

## Motivation

A plugin shell wraps the engine in a plugin format. Everything that does
not depend on the format — the engine over the headless host, the plugin
configuration, presets and state, a host's MIDI and transport, the content
locations and the build of the node packages — would otherwise be written
once per shell. This package holds it once, so that every shell plays an
app's graph the same way and a shell only adds the format.

## Installation

The package is not published on pub.dev; add it from its git tags:

```yaml
dependencies:
  aud_audio_plugin:
    git:
      url: git@github.com:audaudio/aud_audio_plugin.git
      tag_pattern: "{{version}}"
    version: ^0.1.0
```

## Usage

The Dart part is the shell protocol between a plugin and its editor: the
messages (`AudShellMessage`) and their framing (`AudShellCodec`).

```dart
import 'dart:typed_data';

import 'package:aud_audio_plugin/aud_audio_plugin.dart';

Future<void> main() async {
  // The editor introduces itself; the message travels as one frame.
  const hello = AudShellHello(token: 'abc', instance: 0, pid: 4711);
  final frame = AudShellCodec.encode(hello);
  print(frame.length);

  // The plugin's end decodes the bytes, in whatever chunks they arrive.
  final chunks = [frame.sublist(0, 7), frame.sublist(7)];
  final messages = await Stream<Uint8List>.fromIterable(
    chunks,
  ).transform(AudShellCodec.decoder()).toList();
  print(messages);
}
```

It prints:

```text
70
[AudShellHello({type: hello, instance: 0, token: abc, pid: 4711, version: 7})]
```

An editor changes the graph of its plugin instance with the calls an app uses on
its own graph, once the welcome names version 4 of the protocol:

```dart
final graph = await AudRemoteGraph.open(AudShellGraph.link(messages, send));
```

- `AudShellTransport` tells the editor tempo, beat and sample position of the
  graph while its view is open, and all the time to an editor that stays without one
- `AudShellMidi` plays at such a sample position with `at`, and only at the
  host's MIDI output with `hostOnly`
- `graph.sendMidi` plays one node alone, which neither the host nor another node
  hears: any of its event inputs, at a sample position, under an id with which
  `graph.cancel` takes it back; `graph.closeNotes` ends what sounds at an input.
  What is held ends with the connection of the editor, each note at its input, and
  what was sent ahead does not sound any more
- A node an editor needs only for itself, e.g. a recorder or a preview, is created
  with `graph.createNode(..., isTemporary: true)`: no project has it, the graph does
  not count as changed for it, and it goes with the connection of the editor, also
  when the window closes without a word to it
- `AudShellSettings` takes 4 MB; plugins before version 4 keep 256 KB
- From version 5 an instance may have further MIDI outputs (`midiPorts` of
  `plugin.json`), which `AudShellPortNames` names and `AudShellMidi.port`
  plays at, and a second MIDI input (`remoteInput`), whose messages reach the
  editor as `AudShellRemoteMidi` and never the graph; `AudShellMidiStatus`
  tells what was refused, late or lost
- Several sources of an editor may play one such output, e.g. an arpeggiator and a
  keyboard: with `AudShellMidi.source`, 0 to 63, a tone more than one of them plays
  leaves once, with the first note on and the last note off, each at its time.
  `AudShellPortRetrigger` says per channel whether a note on in between strikes it
  again, as it does without the message. Send everything for an output with a source,
  or nothing, and only when `mergesSources` of the welcome is true
- With `"editorLifetime": "instance"` in `plugin.json` the editor stays without a view
  (`editorStays` of the welcome, version 6); it answers `AudShellHide` with
  `AudShellHidden`
- A plugin may have up to sixteen stereo audio inputs (`inputs` of `plugin.json`),
  which are the input buses of the graph: a recorder the editor adds takes eight of
  them in one take, all from the same frame. From version 7 the welcome says how many
  there are and which of them the host has switched on (`audioInputs`,
  `audioInputsOn`), and `AudShellAudioInputs` tells when that changes. An input that
  is off is silence; one that is on need not carry audio
- `AudSharedFolder.path` gives an app the folder its plugins find at
  `shared:<path>`

## Limitations

- No plugin format of its own: a shell such as a VST3 or AUv3 wrapper
  adds the format on top of this core
- The C++ core builds on macOS, iOS and Windows only
- The Dart package holds the shell protocol only, not the engine; the
  engine is reached through a shell's build of the C++ core

- The nodes behind the parameters a host shows can be connected otherwise by an
  edit but not removed
- A graph an editor has changed takes a preset as a whole or not at all. It takes
  none when nodes of the preset are gone and others are there. Temporary nodes do not
  count, and no preset reaches them
- The number of audio inputs is fixed by `plugin.json`, as a host counts them before it
  loads a state, and their names are those the shell gives them. A project saved while
  the plugin had fewer inputs loads, and its inputs are the first ones; an older
  version of the plugin with fewer inputs refuses the graph of a newer project, keeps
  it and plays its own
- The number of MIDI outputs is fixed by `plugin.json`; an editor asks the welcome
  for it, as a plugin before version 5 of the protocol would play a message for an
  output in its graph
- 1,024 messages of an editor wait for their time, or 256 for each further output if
  these are more; half of the places are for what ends a note
- What the list of a host has no room for in a block comes with the next one, in its
  order
- Another state of the project replaces the whole graph, and the temporary nodes with
  it; the state that plays already leaves them
- Edits may make a graph document 12 MB long; an edit that creates a node or
  sets a text is refused below `memoryReserveMB` of free memory on iOS
- A project whose graph does not load, e.g. for a missing file, plays the graph
  of the plugin with the preset and keeps its own; an edit or another preset
  replaces it

## Documentation

- [Plugin configuration](doc/plugin-config.md): `plugin.json`, the graph
  document, presets and the state of an instance
- [Guides](doc/guides/): development, code, test and documentation guides
- [Blog](doc/blog/): the posts about the changes of the package

## How it works

- **C++ core (`src/`, namespace `aud_plugin`).** The engine over the headless
  host of `aud_audio_graph` with its control thread, the lock-free parameter
  ring, presets, the waits of offline rendering and the graph's
  diagnostics with the sample cache's use in the log (`aud_plugin_engine`);
  `plugin.json`, the graph document, the presets and the state of an instance
  (`aud_plugin_settings`, see [doc/plugin-config.md](doc/plugin-config.md));
  the graph in the hands of an editor, its adoption, node messages and the
  transport (`aud_plugin_graph`); the editor's MIDI with its times, its outputs and
  the rules for several sources at one of them (`aud_plugin_editor_midi`); the names
  of the MIDI outputs (`aud_plugin_ports`) and what arrives at the second MIDI input
  (`aud_plugin_remote`);
  a host's MIDI as UMP events (`aud_plugin_midi`) and its transport as the
  graph's (`aud_plugin_transport`); the content locations around a plugin's
  bundle and the system's log (`aud_plugin_bundle`); the node packages of a
  build (`aud_plugin_packages`). macOS, iOS and Windows.
- **Build (`scripts/plugin-build.js`).** A Node module a shell's build tool
  requires through the package config: the core's sources, the recipes that
  compile the node packages `aud_dsp_sampler`, `aud_dsp_effects`,
  `aud_audio_script` and `aud_audio_file`, the recorder of a plugin with an
  input, from their sources (build-001), the generated
  registration of the packages, flags, and a compile cache keyed by sources,
  flags and headers. A native test links the packages of all recipes, so
  that a source a recipe misses is found here.
- **Dart (`lib/`).** The messages of the shell protocol between a plugin and
  its editor (`AudShellMessage`) and their framing (`AudShellCodec`).

A shell's build defines `AUD_PLUGIN_LOG_SUBSYSTEM` (its bundle id),
`AUD_PLUGIN_LOG_ENV` (the variable that names a test's log file) and, for
RealtimeSanitizer, `AUD_PLUGIN_RTSAN` (`src/aud_plugin_config.hpp`).

## Status

Before 1.0 — the API and the shell protocol may change between minor
versions.

## Contributing

See [doc/guides/develop-guide.md](doc/guides/develop-guide.md). Build and
test the package with:

```bash
dart pub get
node scripts/test-native.js
node --test "test/scripts/**/*.spec.js"
dart test
```

`test-native.js` builds and runs the native unit tests of `test/native` on
macOS and Windows, one of which links the node packages of all recipes, and with
`--tsan` under ThreadSanitizer on macOS;
`node --test` runs those of `scripts/plugin-build.js`, `dart test` those of
the shell protocol and the native ones. A package with a new recipe also
becomes a dev dependency, so that the native test finds it.

## License

MIT — see [LICENSE](LICENSE).
