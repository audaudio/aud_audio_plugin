// @license
// Copyright (c) Audanika. All Rights Reserved.
//
// Use of this source code is governed by terms that can be
// found in the LICENSE file in the root of this package.

// What an app hands a shell (doc/plugin-config.md): the configuration
// plugin.json, the graph document and the presets, read from the plugin's
// aud_plugin folder, and the state a host's project keeps.

#ifndef AUD_PLUGIN_SETTINGS_HPP
#define AUD_PLUGIN_SETTINGS_HPP

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace aud_plugin {

// #############################################################################
// A graph parameter the host sees.
struct ShellParam {
  std::string node;
  std::string param;
  std::string name;
  // The stable id: aud_host_param_id(node, param).
  uint32_t id = 0;
};

// #############################################################################
// A parameter that sends a MIDI control change to the graph's event input.
struct ShellControl {
  std::string id;
  std::string name;
  uint32_t channel = 0;
  uint32_t cc = 0;
  // The value from 0 to 1 a new instance starts with.
  double defaultValue = 0;
  // The parameter id: aud_host_param_id("control", id).
  uint32_t paramId = 0;
};

// #############################################################################
// A preset: the node presets it applies, as JSON text by node id.
struct ShellPreset {
  std::string id;
  std::string name;
  std::vector<std::pair<std::string, std::string>> nodes;
};

// #############################################################################
// The most MIDI outputs behind the first one: an output is the bus of a VST3
// and the cable of an Audio Unit, which is a byte.
constexpr uint32_t kMaxMidiPorts = 255;

// #############################################################################
// The most audio inputs: as many input buses as aud_host_inspect reads of a
// document.
constexpr uint32_t kMaxAudioInputs = 16;

// #############################################################################
// The configuration, the document and the presets.
struct Settings {
  std::string name;
  std::string vendor;
  // Where the content may be, in the order the shell tries them.
  std::vector<std::string> content;
  // The voice budget of the samplers; 0 lifts it.
  int32_t voiceBudget = 0;
  // The memory in MB an edit of the graph leaves free where a process may
  // take only so much, as an extension of iOS.
  int32_t memoryReserveMB = 64;
  // Whether the transport runs on while the host is stopped.
  bool freeRunningTransport = true;
  std::vector<ShellParam> params;
  std::vector<ShellControl> controls;
  // The editor app the shell starts, as the shell finds it; empty for the
  // host's generic view.
  std::string editor;
  // The app group of the app the plugin ships in, which a sandboxed editor
  // shares with the plugin, and whose container is the place `shared:` on
  // Apple's platforms; empty without either.
  std::string appGroup;
  // The size of the editor's view in points, and the smallest it may get.
  double editorWidth = 1024;
  double editorHeight = 640;
  double editorMinWidth = 768;
  double editorMinHeight = 480;
  // Whether an instance keeps its editor while it lives, without a view, or ends
  // it with the view.
  bool keepsEditor = false;
  // The audio inputs of the plugin, 0 to kMaxAudioInputs, each of two channels:
  // the input buses of its graph. With inputs the document names the first one at
  // least; those it does not name nothing in it listens to.
  uint32_t inputs = 0;
  // The MIDI outputs behind the first one, 0 to kMaxMidiPorts; they exist from
  // the start of an instance, and an editor names them.
  uint32_t midiPorts = 0;
  // The name of a second MIDI input, whose messages reach the editor and not
  // the graph; empty for none.
  std::string remoteInput;
  // The graph document as JSON text.
  std::string document;
  std::vector<ShellPreset> presets;
  // The index of the preset a new instance plays.
  uint32_t defaultPreset = 0;

  // ...........................................................................
  // The index of the preset `id`, or -1.
  int32_t presetIndex(const std::string& id) const;

  // ...........................................................................
  // Whether an instance has something to do while nothing sounds: a host has to
  // process it all the time then. An editor that stays may play at any time.
  bool playsSilently() const {
    return midiPorts > 0 || !remoteInput.empty() || keepsEditor;
  }
};

// #############################################################################
// Reads plugin.json and the files it names from `directory`; false with
// `error` for a missing or invalid file.
bool readSettings(const std::string& directory, Settings* out,
                  std::string* error);

// #############################################################################
// Parses the configuration text and the texts of document and presets;
// false with `error`. readSettings reads the files and calls it.
bool parseSettings(const std::string& config, const std::string& document,
                   const std::string& presets, Settings* out,
                   std::string* error);

// #############################################################################
// The state of an instance as a host's project keeps it: the preset by id, the
// plain values of the graph parameters by stable id, the values of the
// controls by id and the settings of the editor as the editor wrote them
// - never a path of the machine. Once an editor changed the graph, the state
// holds its document as well, with the preset named but no longer needed.
struct ShellState {
  std::string preset;
  std::vector<std::pair<uint32_t, float>> params;
  std::vector<std::pair<std::string, double>> controls;
  std::string editor;
  // The graph document as JSON text (aud_host_save); empty for that of the
  // bundle.
  std::string document;
  // The names of the MIDI outputs behind the first one, as an editor gave
  // them; empty while none differs from its default.
  std::vector<std::string> ports;
};

// #############################################################################
// The longest settings of an editor a state keeps, in bytes
// (AudShellSettings.maxLength).
constexpr size_t kMaxEditorSettings = 4 << 20;

// #############################################################################
// The state as JSON text: of schema 1, which every version of the shells reads,
// or of schema 2 with a document.
std::string encodeState(const ShellState& state);

// #############################################################################
// Reads a state from JSON text; false with `error`.
bool decodeState(const std::string& text, ShellState* out, std::string* error);

}  // namespace aud_plugin

#endif  // AUD_PLUGIN_SETTINGS_HPP
