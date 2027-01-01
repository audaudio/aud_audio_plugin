// @license
// Copyright (c) Audanika. All Rights Reserved.
//
// Use of this source code is governed by terms that can be
// found in the LICENSE file in the root of this package.

// The settings an app hands the shell and the state of an instance
// (aud_plugin_settings.hpp).

#include "aud_plugin_settings.hpp"

#include "aud_audio_graph.h"
#include "aud_plugin_harness.hpp"

using namespace aud_plugin;
using aud_plugin_test::expectEqual;
using aud_plugin_test::expectNear;
using aud_plugin_test::group;
using aud_plugin_test::test;

namespace {

const char* const kConfig = R"({
  "schema": 1, "name": "Test",
  "content": ["containing-app:Contents/Resources/x", "app:com.a:Contents"],
  "voiceBudget": 96, "freeRunningTransport": false, "memoryReserveMB": 32,
  "parameters": [{ "node": "delay", "param": "mix", "name": "Delay Mix" },
                 { "node": "out", "param": "master" }],
  "controls": [{ "id": "slider", "name": "Slider", "channel": 0, "cc": 74,
                 "default": 0.25 }],
  "editor": "Editor.app", "appGroup": "TEAM.com.a",
  "editorSize": { "width": 900, "minHeight": 400 }
})";

const char* const kDocument = R"({"schema": 1, "nodes": []})";

const char* const kPresets = R"({
  "schema": 1, "default": "b",
  "presets": [
    { "id": "a", "name": "A", "nodes": { "x": { "schema": 1, "type": "t.a" } } },
    { "id": "b", "nodes": { "x": { "schema": 1, "type": "t.a",
                                   "params": { "p": 0.5 } } } }
  ]
})";

}  // namespace

int main() {
  group("settings", [] {
    test("read configuration, document and presets", [] {
      Settings settings;
      std::string error;
      expectEqual(parseSettings(kConfig, kDocument, kPresets, &settings, &error), true);
      expectEqual(error, std::string());
      expectEqual(settings.name, std::string("Test"));
      expectEqual(settings.content.size(), size_t{2});
      expectEqual(settings.voiceBudget, 96);
      expectEqual(settings.memoryReserveMB, 32);
      expectEqual(settings.inputs, 0u);
      expectEqual(settings.freeRunningTransport, false);
      expectEqual(settings.params.size(), size_t{2});
      expectEqual(settings.params[0].id, aud_host_param_id("delay", "mix"));
      expectEqual(settings.params[1].name, std::string("out master"));
      expectEqual(settings.controls.size(), size_t{1});
      expectEqual(settings.controls[0].cc, 74u);
      expectNear(settings.controls[0].defaultValue, 0.25, 0);
      expectEqual(settings.controls[0].paramId, aud_host_param_id("control", "slider"));
      expectEqual(settings.presets.size(), size_t{2});
      expectEqual(settings.presets[1].name, std::string("b"));
      expectEqual(settings.defaultPreset, 1u);
      expectEqual(settings.presets[0].nodes.size(), size_t{1});
      expectEqual(settings.presets[0].nodes[0].first, std::string("x"));
      expectEqual(settings.presetIndex("a"), 0);
      expectEqual(settings.presetIndex("c"), -1);
      expectEqual(settings.editor, std::string("Editor.app"));
      expectEqual(settings.appGroup, std::string("TEAM.com.a"));
      expectNear(settings.editorWidth, 900, 0);
      expectNear(settings.editorHeight, 640, 0);
      expectNear(settings.editorMinHeight, 400, 0);
    });
    test("refuse what is wrong, with a reason", [] {
      const auto refuses = [](const char* config, const char* presets) {
        Settings settings;
        std::string error;
        const bool ok = parseSettings(config, kDocument, presets, &settings, &error);
        return !ok && !error.empty();
      };
      expectEqual(refuses(R"({"name": "x"})", kPresets), true);
      expectEqual(refuses(R"({"schema": 1})", kPresets), true);
      expectEqual(refuses(R"({"schema": 1, "name": "x", "controls": [{"id": "c", "channel": 16, "cc": 1}]})", kPresets), true);
      expectEqual(refuses(kConfig, R"({"schema": 1, "presets": []})"), true);
      expectEqual(refuses(kConfig, R"({"schema": 1, "default": "z", "presets": [{"id": "a", "nodes": {}}]})"), true);
      expectEqual(refuses(kConfig, R"({"schema": 1, "presets": [{"id": "a", "nodes": {}}, {"id": "a", "nodes": {}}]})"), true);
    });
  });

  group("inputs", [] {
    const auto reads = [](const char* inputs, const char* channels) {
      const std::string config =
          std::string(R"({"schema": 1, "name": "x", "inputs": )") + inputs + "}";
      const std::string document =
          std::string(R"({"schema": 1, "inputChannels": )") + channels + "}";
      Settings settings;
      std::string error;
      const bool ok = parseSettings(config, document, kPresets, &settings, &error);
      expectEqual(error.empty(), ok);
      return ok ? int(settings.inputs) : -1;
    };
    test("need a bus of the document", [&] {
      expectEqual(reads("0", "[]"), 0);
      expectEqual(reads("1", "[2]"), 1);
      expectEqual(reads("0", "[2]"), -1);
      expectEqual(reads("1", "[]"), -1);
      expectEqual(reads("1", "[1]"), -1);
      expectEqual(reads("true", "[2]"), -1);
      expectEqual(reads("-1", "[2]"), -1);
      expectEqual(reads("1.5", "[2]"), -1);
    });
    test("are sixteen at most, of which the document names the first", [&] {
      expectEqual(reads("2", "[2, 2]"), 2);
      expectEqual(reads("16", "[2]"), 16);
      expectEqual(reads("16", "[2, 2, 2]"), 16);
      expectEqual(reads("16", "[2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2]"), 16);
      expectEqual(reads("17", "[2]"), -1);
      // None, more than there are, and one that is no stereo input.
      expectEqual(reads("16", "[]"), -1);
      expectEqual(reads("2", "[2, 2, 2]"), -1);
      expectEqual(reads("3", "[2, 1]"), -1);
      expectEqual(reads("3", "[2, \"2\"]"), -1);
    });
  });

  group("the lifetime of the editor", [] {
    test("is that of the view, or of the instance", [] {
      const auto keeps = [](const std::string& keys) {
        Settings settings;
        std::string error;
        const bool ok = parseSettings(R"({"schema": 1, "name": "x")" + keys + "}",
                                      kDocument, kPresets, &settings, &error);
        expectEqual(error.empty(), ok);
        // A host has to process it while it is silent.
        expectEqual(settings.playsSilently(), settings.keepsEditor);
        return ok ? int(settings.keepsEditor) : -1;
      };
      expectEqual(keeps(""), 0);
      expectEqual(keeps(R"(, "editorLifetime": "view")"), 0);
      expectEqual(keeps(R"(, "editorLifetime": "instance")"), 1);
      expectEqual(keeps(R"(, "editorLifetime": "forever")"), -1);
      expectEqual(keeps(R"(, "editorLifetime": 1)"), -1);
    });
  });

  group("state", [] {
    test("carries the document of an edited graph in schema 2", [] {
      ShellState state;
      state.preset = "a";
      expectEqual(encodeState(state).find("\"schema\":1") != std::string::npos, true);
      state.document = R"({"schema": 1, "nodes": [{"id": "a"}]})";
      const std::string text = encodeState(state);
      expectEqual(text.find("\"schema\":2") != std::string::npos, true);
      ShellState back;
      std::string error;
      expectEqual(decodeState(text, &back, &error), true);
      expectEqual(back.document,
                  std::string(R"({"schema":1,"nodes":[{"id":"a"}]})"));
      expectEqual(decodeState(R"({"schema": 2, "document": 1})", &back, &error), false);
      expectEqual(decodeState(R"({"schema": 3})", &back, &error), false);
    });
    test("reads back what it wrote", [] {
      ShellState state;
      state.preset = "b";
      state.params = {{7, 0.25f}, {aud_host_param_id("delay", "mix"), 1.0f}};
      state.controls = {{"slider", 0.5}};
      ShellState back;
      std::string error;
      expectEqual(decodeState(encodeState(state), &back, &error), true);
      expectEqual(back.preset, std::string("b"));
      expectEqual(back.params.size(), size_t{2});
      expectEqual(back.params[1].first, aud_host_param_id("delay", "mix"));
      expectNear(back.params[0].second, 0.25, 0);
      expectEqual(back.controls.size(), size_t{1});
      expectNear(back.controls[0].second, 0.5, 0);
    });
    test("refuses a state of another schema or with bad values", [] {
      ShellState back;
      std::string error;
      expectEqual(decodeState(R"({"schema": 2})", &back, &error), false);
      expectEqual(decodeState(R"({"schema": 1, "params": {"x": 1}})", &back, &error), false);
      expectEqual(decodeState("no json", &back, &error), false);
    });
    test("keeps the editor's settings as the editor wrote them", [] {
      ShellState state;
      state.preset = "a";
      state.editor = R"({"hold":true,"preferences":{"key":["s","dMajor"]}})";
      ShellState back;
      std::string error;
      expectEqual(decodeState(encodeState(state), &back, &error), true);
      expectEqual(back.editor, state.editor);
    });
    test("reads a state without the editor's settings, refuses too long ones", [] {
      ShellState back;
      std::string error;
      expectEqual(decodeState(R"({"schema": 1, "preset": "a"})", &back, &error), true);
      expectEqual(back.editor, std::string());
      ShellState state;
      state.editor = std::string(kMaxEditorSettings, '"');
      expectEqual(decodeState(encodeState(state), &back, &error), true);
      expectEqual(back.editor == state.editor, true);
      state.editor = std::string(kMaxEditorSettings + 1, 'x');
      expectEqual(decodeState(encodeState(state), &back, &error), false);
      expectEqual(decodeState(R"({"schema": 1, "editor": 3})", &back, &error), false);
    });
  });

  group("MIDI ports", [] {
    const auto config = [](const std::string& keys) {
      return R"({"schema": 1, "name": "Test")" + keys + "}";
    };
    test("are none without the keys", [&] {
      Settings settings;
      std::string error;
      expectEqual(parseSettings(config(""), kDocument, kPresets, &settings, &error), true);
      expectEqual(settings.midiPorts, 0u);
      expectEqual(settings.remoteInput, std::string());
      expectEqual(settings.playsSilently(), false);
    });
    test("are counted and the remote input named by the configuration", [&] {
      Settings settings;
      std::string error;
      expectEqual(parseSettings(config(R"(, "midiPorts": 64, "remoteInput": "Remote")"),
                                kDocument, kPresets, &settings, &error),
                  true);
      expectEqual(settings.midiPorts, 64u);
      expectEqual(settings.remoteInput, std::string("Remote"));
      expectEqual(settings.playsSilently(), true);
      Settings remote;
      expectEqual(parseSettings(config(R"(, "remoteInput": "Remote")"), kDocument,
                                kPresets, &remote, &error),
                  true);
      expectEqual(remote.playsSilently(), true);
      Settings most;
      expectEqual(parseSettings(config(R"(, "midiPorts": 255)"), kDocument, kPresets,
                                &most, &error),
                  true);
      expectEqual(most.midiPorts, kMaxMidiPorts);
    });
    test("refuse a count beyond a byte or of another kind", [&] {
      Settings settings;
      std::string error;
      for (const char* keys : {R"(, "midiPorts": 256)", R"(, "midiPorts": -1)",
                               R"(, "midiPorts": 1.5)", R"(, "midiPorts": "64")",
                               R"(, "remoteInput": 3)"}) {
        expectEqual(parseSettings(config(keys), kDocument, kPresets, &settings, &error),
                    false);
      }
      expectEqual(error, std::string("plugin.json.remoteInput is no text"));
    });
    test("keep their names in the state", [&] {
      ShellState state;
      state.preset = "a";
      state.ports = {"Bass", "Drums"};
      ShellState back;
      std::string error;
      expectEqual(decodeState(encodeState(state), &back, &error), true);
      expectEqual(back.ports, state.ports);
    });
    test("leave a state without names as it was", [&] {
      ShellState state;
      state.preset = "a";
      expectEqual(encodeState(state).find("ports"), std::string::npos);
      ShellState back;
      std::string error;
      expectEqual(decodeState(R"({"schema": 1, "preset": "a"})", &back, &error), true);
      expectEqual(back.ports.empty(), true);
    });
    test("refuse names that are no list of texts", [&] {
      ShellState back;
      std::string error;
      expectEqual(decodeState(R"({"schema": 1, "ports": "Bass"})", &back, &error), false);
      expectEqual(decodeState(R"({"schema": 1, "ports": [1]})", &back, &error), false);
    });
  });
  return aud_plugin_test::finish();
}
