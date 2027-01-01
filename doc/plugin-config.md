# The plugin configuration

What an app hands a plugin shell to make a plugin of its own: one
configuration, one graph document and its presets, in the plugin's folder
`aud_plugin`. The shell is generic; everything that makes the plugin an
instrument of the app lives in these three files. `readSettings()` of
`src/aud_plugin_settings.hpp` reads them; a shell adds the keys of its
format, e.g. its identity, to `plugin.json` and reads them itself.

## plugin.json

```jsonc
{
  "schema": 1,
  // The name of the plugin.
  "name": "Example Synth",
  // The node packages compiled into the plugin and registered with its
  // graph, in this order (scripts/plugin-build.js has a recipe for each);
  // the graph's own nodes are always there.
  "packages": ["aud_dsp_sampler", "aud_dsp_effects", "aud_audio_script",
               "aud_audio_file"],
  // The graph document and the presets, next to this file.
  "document": "document.json",
  "presets": "presets.json",
  // Where the assets of the document are: the first location that exists
  // is the host's base directory (locate() of aud_plugin_bundle.hpp).
  //   containing-app:<path>    inside the .app that holds the plugin's
  //                            resolved bundle, e.g. through a link
  //   containing-folder:<path> inside the folder that holds the resolved
  //                            bundle
  //   app:<bundle id>:<path>   inside the installed app with that id
  //                            (macOS)
  //   bundle:<path>            inside the plugin's own bundle
  //   shared:<path>            inside the folder the app shares with its
  //                            plugins: the container of `appGroup` on
  //                            Apple's platforms,
  //                            %LOCALAPPDATA%\<vendor>\<name> on Windows.
  //                            Assets of the document may name it as well
  "content": [
    "containing-app:Contents/Resources/sounds",
    "app:com.example.synth:Contents/Resources/sounds"
  ],
  // The stereo audio inputs, 0 to 16, 0 by default. They exist from the start of
  // an instance, whatever its state: input n is the input bus n - 1 of the graph.
  // With inputs the document names them from the first one on, each with two
  // channels: "inputChannels": [2] at least. Those it leaves out are there, and
  // nothing in it listens to them. So a project saved while the plugin had fewer
  // inputs, or none, still loads, and its inputs are the first ones. An input the
  // host has switched off, or brings nothing for, is silence; the editor hears
  // which are on (AudShellWelcome.audioInputsOn, AudShellAudioInputs). With the
  // package aud_audio_file an editor can record them, eight in one take.
  "inputs": 0,
  // The MIDI outputs behind the first one, "MIDI Out": 0 to 255, 0 by
  // default. They exist from the start of an instance, whatever its state,
  // as a host counts them once; the editor names them (AudShellPortNames),
  // until then they are "Port 01" to "Port 64", with more than 99 outputs
  // "Port 001" and so on. A message of the editor names one by
  // AudShellMidi.port.
  "midiPorts": 64,
  // The name of a second MIDI input, whose notes and controllers reach the
  // editor (AudShellRemoteMidi) and never the graph; none by default.
  // A host processes a plugin with it or with further outputs also while nothing
  // sounds.
  "remoteInput": "Example Remote",
  // The memory in MB an edit of the graph leaves free on iOS; 64 by default.
  "memoryReserveMB": 64,
  // The voice budget of aud_dsp_sampler for the process; 0 lifts it.
  "voiceBudget": 0,
  // Whether the transport runs on at the host's tempo while the host is
  // stopped; true by default.
  "freeRunningTransport": true,
  // The graph parameters the host sees, under their stable ids
  // (aud_host_param_id of node and parameter); the others stay inside.
  "parameters": [
    { "node": "delay", "param": "mix", "name": "Delay Mix" },
    { "node": "limiter", "param": "gain", "name": "Volume" }
  ],
  // Parameters that send a MIDI control change to the graph's event input,
  // e.g. the slider of scripts that read CC 74 of channel 1 (0 here). Their
  // stable id is aud_host_param_id("control", id).
  "controls": [
    { "id": "slider", "name": "Slider", "channel": 0, "cc": 74,
      "default": 0 }
  ],
  // The editor the shell starts, as the shell finds it; null for the
  // host's generic view.
  "editor": "Example Editor.app",
  // How long the editor of an instance lives: "view", the default, ends it with
  // the view; "instance" keeps it from the first view on, or from the moment an
  // instance with a graph an editor made becomes active, until the instance ends.
  // A host then processes the instance also while nothing sounds.
  "editorLifetime": "view",
  // The app group of the app the plugin ships in, which a sandboxed editor
  // shares with the plugin, and whose container is `shared:`.
  "appGroup": "TEAMID.com.example.synth",
  // The editor's size in points when a host opens it, and the smallest the
  // host may make it.
  "editorSize": { "width": 1024, "height": 640,
                  "minWidth": 768, "minHeight": 480 }
}
```

## presets.json

```jsonc
{
  "schema": 1,
  // The preset a new instance plays.
  "default": "warm_piano",
  "presets": [
    {
      "id": "warm_piano",
      "name": "Warm Piano",
      // A node preset (aud_node_preset.schema.json of aud_audio_core) per
      // node the preset sets, applied with aud_host_apply_preset; every
      // preset names the same nodes, so that a change replaces all of a
      // preset. Strings may name an asset of the document as asset:<id>.
      "nodes": {
        "channel-0": { "schema": 1, "type": "aud.sampler.sfz",
                       "strings": { "sfz_file": "asset:f12" } },
        "delay": { "schema": 1, "type": "aud.effects.stereo_delay",
                   "params": { "mix": 0.06 } }
      }
    }
  ]
}
```

## document.json

A graph document of `aud_audio_graph` (`aud_graph_document.schema.json`):
its nodes carry the default preset, its `assets` table names every file a
preset names, relative to the content. The host's MIDI arrives at the
graph's event input (`graph`, port 0) at its sample offsets
(aud_plugin_midi.hpp); a document that plays different nodes per MIDI
channel connects the graph to an `aud.graph.channel_split`, whose event
output n carries channel n + 1.

## The state

`encodeState()` writes the state of an instance as a host's project keeps
it: JSON with the preset id, the plain values of the parameters by stable
id, the values of the controls that moved and the settings the editor sent
last (`AudShellSettings`), so that a project never holds a path of the
machine it was saved on.

```json
{ "schema": 1, "preset": "warm_piano",
  "params": { "123456": 0.2 }, "controls": { "slider": 0.5 },
  "editor": "{...}", "ports": ["Bass", "Drums", ""] }
```

`ports` holds the names of the MIDI outputs behind the first one, once an
editor gave one that is not its default; an instance nobody named writes no
`ports`, as before. An output with its default name is an empty text there and
gets the default of the plugin that loads the state. A list of another length
than the outputs is taken as far as it goes.
