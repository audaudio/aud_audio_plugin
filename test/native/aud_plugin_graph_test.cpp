// @license
// Copyright (c) Audanika. All Rights Reserved.
//
// Use of this source code is governed by terms that can be
// found in the LICENSE file in the root of this package.

// The graph in the hands of an editor (aud_plugin_graph.hpp): everything goes
// through the text of the protocol, as an editor in another process sends and
// reads it.

#include "aud_plugin_graph.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <cmath>
#include <condition_variable>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "aud_ump.h"

#include "aud_plugin_harness.hpp"

using namespace aud_plugin;
using aud::Json;
using aud_plugin_test::expectEqual;
using aud_plugin_test::expectNear;
using aud_plugin_test::group;
using aud_plugin_test::test;

namespace {

// A square wave, whose level is its amplitude, into a mixer.
const char* const kDocument = R"({
  "schema": 1,
  "outputChannels": [2],
  "nodes": [
    { "id": "osc", "type": "aud.graph.oscillator",
      "preset": { "schema": 1, "type": "aud.graph.oscillator",
                  "params": { "amplitude": 0.25, "waveform": 2 } } },
    { "id": "out", "type": "aud.graph.mixer",
      "inputChannels": [2, 2, 2, 2, 2, 2, 2, 2], "outputChannels": [2] }
  ],
  "connections": [
    { "from": "osc", "to": "out" },
    { "from": "out", "to": "graph" }
  ]
})";

constexpr uint32_t kFrames = 256;

// An oscillator `id` of `amplitude` at input `bus` of the mixer.
std::string added(const std::string& id, double amplitude, int bus) {
  return R"({"op": "create", "node": {"id": ")" + id +
         R"(", "type": "aud.graph.oscillator", "preset": {"schema": 1,
         "type": "aud.graph.oscillator", "params": {"waveform": 2,
         "amplitude": )" +
         std::to_string(amplitude) + R"(}}}}, {"op": "connect", "from": ")" +
         id + R"(", "to": "out", "toBus": )" + std::to_string(bus) + "}";
}

// The same for the time of the editor only.
std::string tried(const std::string& id, double amplitude, int bus) {
  std::string edits = added(id, amplitude, bus);
  return edits.insert(edits.find(R"(}, {"op": "connect")"),
                      R"(, "temporary": true)");
}

std::string param(const std::string& node, const std::string& id, double value) {
  return R"({"op": "param", "node": ")" + node + R"(", "param": ")" + id +
         R"(", "value": )" + std::to_string(value) + "}";
}

// An edit `param` with a ramp, or at a time.
std::string later(const std::string& node, const std::string& id, double value,
                  const std::string& more) {
  std::string edit = param(node, id, value);
  edit.pop_back();
  return edit + ", " + more + "}";
}

ShellParam hostParam(const std::string& node, const std::string& id) {
  ShellParam param;
  param.node = node;
  param.param = id;
  param.id = aud_host_param_id(node.c_str(), id.c_str());
  return param;
}

ShellPreset amplitude(const std::string& id, double value) {
  ShellPreset preset;
  preset.id = id;
  preset.nodes = {{"osc", R"({"schema": 1, "type": "aud.graph.oscillator",
                   "params": {"amplitude": )" + std::to_string(value) + "}}"}};
  return preset;
}

// The far end of a session: sends text, and keeps what it hears.
struct Editor {
  explicit Editor(Engine& engine)
      : session(engine, [this](Json message) {
          // Over the wire and back.
          std::string text;
          aud::writeJson(message, 0, &text);
          Json read;
          aud::parseJson(text.data(), text.size(), &read, nullptr);
          std::lock_guard<std::mutex> lock(mutex);
          heard.push_back(std::move(read));
          arrived.notify_all();
        }) {}

  void send(const std::string& text) {
    Json message;
    std::string error;
    if (!aud::parseJson(text.data(), text.size(), &message, &error)) {
      aud_plugin_test::fail(error + ": " + text, __FILE__, __LINE__);
    }
    session.receive(std::move(message));
  }

  void edit(int id, const std::string& edits) {
    send(R"({"kind": "edit", "id": )" + std::to_string(id) +
         R"(, "edits": [)" + edits + "]}");
  }

  // Waits for the next message of `kind` and takes it with all before it;
  // null after two seconds. `meanwhile` runs between two looks.
  Json next(const std::string& kind,
            const std::function<void()>& meanwhile = nullptr) {
    for (int i = 0; i < 1000; ++i) {
      if (meanwhile) meanwhile();
      {
        std::lock_guard<std::mutex> lock(mutex);
        for (size_t k = 0; k < heard.size(); ++k) {
          if (heard[k].find("kind")->string != kind) continue;
          Json found = heard[k];
          heard.erase(heard.begin(), heard.begin() + static_cast<long>(k) + 1);
          return found;
        }
      }
      std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    aud_plugin_test::fail("no " + kind + " arrived", __FILE__, __LINE__);
    return Json::ofObject();
  }

  size_t count() {
    std::lock_guard<std::mutex> lock(mutex);
    return heard.size();
  }

  // Whether a document waits that nobody asked for: the graph is another one.
  bool heardDocument() {
    std::lock_guard<std::mutex> lock(mutex);
    return std::any_of(heard.begin(), heard.end(), [](const Json& message) {
      const Json* kind = message.find("kind");
      return kind != nullptr && kind->string == "document";
    });
  }

  // Waits until `messages` have arrived, two seconds at most. The message
  // itself wakes it: a sleep between two looks takes up to 16 ms on Windows.
  void await(size_t messages) {
    std::unique_lock<std::mutex> lock(mutex);
    arrived.wait_for(lock, std::chrono::seconds(2),
                     [&] { return heard.size() >= messages; });
  }

  std::mutex mutex;
  std::condition_variable arrived;
  std::vector<Json> heard;
  GraphSession session;
};

// What a node got: when, at which input, and the MIDI word.
struct Heard {
  int64_t frame;
  uint32_t port;
  uint32_t word;

  bool operator==(const Heard& other) const {
    return frame == other.frame && port == other.port && word == other.word;
  }
};

// aud.test.inputs: a node with eight event inputs that writes down what it
// gets. The tests render on their own thread, so they may read it between two
// blocks.
std::vector<Heard> heardAtInputs;

constexpr uint32_t kInputs = 8;

void* createInputs(const AudNodeDescriptor*, const AudHostApi*) {
  return new int(0);
}
void destroyInputs(void* instance) { delete static_cast<int*>(instance); }
int32_t prepareInputs(void*, const AudPrepareInfo*) { return AUD_OK; }
void processInputs(void*, const AudProcessContext* context) {
  for (uint32_t i = 0; i < context->num_events; ++i) {
    const AudEvent& event = context->events[i];
    heardAtInputs.push_back({context->sample_position + event.sample_offset,
                             event.port, event.words[0]});
  }
}

const AudEventPortDescriptor kInput = {sizeof(AudEventPortDescriptor), "in",
                                       "In", AUD_EVENT_PORT_MIDI, 0};
const AudEventPortDescriptor kInputPorts[kInputs] = {
    kInput, kInput, kInput, kInput, kInput, kInput, kInput, kInput};

const AudNodeVTable kInputsVTable = {
    sizeof(AudNodeVTable), createInputs, destroyInputs, prepareInputs,
    nullptr,               nullptr,      processInputs, nullptr,
    nullptr,               nullptr,      nullptr,       nullptr,
};

const AudNodeDescriptor kInputsNode = {
    sizeof(AudNodeDescriptor),
    AUD_ABI_VERSION_MAJOR,
    AUD_ABI_VERSION_MINOR,
    1,
    "aud.test.inputs",
    "Inputs",
    "Test",
    AUD_NODE_CAP_VARIABLE_BLOCK | AUD_NODE_CAP_EVENTS,
    0,
    0,
    0,
    nullptr,
    nullptr,
    kInputs,
    0,
    kInputPorts,
    nullptr,
    0,
    0,
    nullptr,
    nullptr,
    &kInputsVTable,
};

struct Opened {
  Opened() {
    std::string error;
    if (!engine.open(kDocument, "", 48000, kFrames, &error) ||
        !engine.setActive(true)) {
      aud_plugin_test::fail("open: " + error, __FILE__, __LINE__);
    }
    render(8);
  }

  // Renders blocks and returns the level of the last one.
  float render(int blocks) {
    std::vector<float> left(kFrames), right(kFrames);
    float* outputs[] = {left.data(), right.data()};
    for (int i = 0; i < blocks; ++i) {
      EngineBlock block;
      block.outputs = outputs;
      block.channels = 2;
      block.frames = kFrames;
      engine.render(block);
    }
    float peak = 0;
    for (const float sample : left) peak = std::max(peak, std::fabs(sample));
    return peak;
  }

  Engine engine;
};

double numberOf(const Json& json, const char* key) {
  const Json* value = json.find(key);
  return value != nullptr && value->isNumber() ? value->number : -9999;
}

std::string textOf(const Json& json, const char* key) {
  const Json* value = json.find(key);
  return value != nullptr && value->isString() ? value->string : "";
}

size_t nodesOf(const Json& document) {
  const Json* content = document.find("document");
  return content == nullptr ? 0 : content->find("nodes")->array.size();
}

// The ids of the nodes a document names as temporary.
std::vector<std::string> temporaryOf(const Json& document) {
  std::vector<std::string> ids;
  const Json* list = document.find("temporary");
  if (list == nullptr) return {"none is named"};
  for (const Json& id : list->array) ids.push_back(id.string);
  return ids;
}

}  // namespace

int main() {
  group("open", [] {
    test("answers with the document and the node types", [] {
      Opened opened;
      Editor editor(opened.engine);
      editor.send(R"({"kind": "open"})");
      const Json document = editor.next("document");
      expectEqual(textOf(document, "type"), std::string("graph"));
      expectEqual(nodesOf(document), 2u);
      expectEqual(numberOf(document, "revision") >= 1, true);
      const Json* types = document.find("types");
      expectEqual(types != nullptr && types->array.size() >= 7, true);
    });
    test("an editor that opened nothing hears nothing", [] {
      Opened opened;
      Editor silent(opened.engine);
      Editor editor(opened.engine);
      editor.send(R"({"kind": "open"})");
      editor.edit(1, added("two", 0.5, 1));
      editor.next("adopted", [&] { opened.render(1); });
      expectEqual(silent.count(), 0u);
    });
    test("an unknown kind is passed over", [] {
      Opened opened;
      Editor editor(opened.engine);
      editor.send(R"({"kind": "dance"})");
      editor.send("{}");
      editor.send(R"({"kind": "open"})");
      editor.next("document");
      expectEqual(editor.count(), 0u);
    });
  });

  group("edit", [] {
    test("changes the graph and reports the adoption", [] {
      Opened opened;
      expectNear(opened.render(1), 0.25, 1e-6);
      Editor editor(opened.engine);
      editor.send(R"({"kind": "open"})");
      const double before = numberOf(editor.next("document"), "revision");
      editor.edit(7, added("two", 0.5, 1));
      const Json result = editor.next("result");
      expectEqual(numberOf(result, "id"), 7.0);
      expectEqual(numberOf(result, "revision") > before, true);
      expectEqual(result.find("code") == nullptr, true);
      // Nothing is adopted before a block renders.
      std::this_thread::sleep_for(std::chrono::milliseconds(50));
      expectEqual(editor.count(), 0u);
      const Json adopted = editor.next("adopted", [&] { opened.render(1); });
      expectEqual(numberOf(adopted, "revision"), numberOf(result, "revision"));
      expectNear(opened.render(8), 0.75, 1e-6);
      editor.edit(8, R"({"op": "remove", "node": "osc"})");
      editor.next("result");
      expectNear(opened.render(8), 0.5, 1e-6);
      // What the host still sends for the parameter of a removed node is
      // forgotten.
      const uint32_t gone = aud_host_param_id("osc", "amplitude");
      opened.engine.setParam(gone, 0.125f);
      expectEqual(opened.engine.value(gone), 0.0f);
    });
    test("refuses what does not fit and leaves the graph", [] {
      Opened opened;
      Editor editor(opened.engine);
      editor.edit(1, added("two", 0.5, 1) + R"(, {"op": "remove", "node": "x"})");
      const Json result = editor.next("result");
      expectEqual(numberOf(result, "code"), double(AUD_ERROR_NOT_FOUND));
      expectEqual(textOf(result, "message"),
                  std::string("edit 2: unknown node x"));
      expectEqual(result.find("revision") == nullptr, true);
      editor.send(R"({"kind": "edit", "id": 2})");
      expectEqual(numberOf(editor.next("result"), "code"),
                  double(AUD_ERROR_INVALID_ARGUMENT));
      editor.send(R"({"kind": "edit", "id": 3, "edits": {}})");
      expectEqual(numberOf(editor.next("result"), "code"),
                  double(AUD_ERROR_INVALID_ARGUMENT));
      expectNear(opened.render(8), 0.25, 1e-6);
    });
    test("names the values a full queue refuses", [] {
      Opened opened;
      Editor editor(opened.engine);
      std::string edits = added("two", 0.5, 1);
      for (int i = 0; i < 4100; ++i) {
        edits += ", " + later("out", "master", 0.5, R"("at": 9000)");
      }
      editor.edit(1, edits);
      const Json result = editor.next("result");
      expectEqual(numberOf(result, "code"), double(AUD_ERROR_CAPACITY));
      expectEqual(numberOf(result, "revision") > 0, true);
      const Json* refused = result.find("refused");
      expectEqual(refused != nullptr && !refused->array.empty(), true);
      if (refused == nullptr || refused->array.empty()) return;
      expectEqual(refused->array.back().number, 4101.0);
      // The node is in all the same.
      expectEqual(opened.render(8) > 0.3f, true);
    });
    test("keeps the last value while the host renders nothing", [] {
      Opened opened;
      Editor editor(opened.engine);
      for (int i = 1; i <= 1200; ++i) {
        editor.edit(i, param("osc", "amplitude", i / 2400.0));
      }
      for (int i = 1; i <= 1200; ++i) {
        const Json result = editor.next("result");
        if (result.find("code") != nullptr) {
          aud_plugin_test::fail("edit " + std::to_string(i) + " was refused",
                                __FILE__, __LINE__);
          break;
        }
      }
      // A project saved now has it too.
      Opened other;
      std::string error;
      expectEqual(other.engine.restoreGraph(opened.engine.editedGraph(), &error),
                  true);
      expectNear(other.render(8), 0.5, 1e-6);
      opened.render(4);
      opened.engine.value(0);
      expectNear(opened.render(8), 0.5, 1e-6);
    });
    test("a preset and a new node are newer than what waits", [] {
      Opened opened;
      const uint32_t level = aud_host_param_id("osc", "amplitude");
      Editor editor(opened.engine);
      const auto fill = [&](const std::string& node) {
        std::string edits = param(node, "amplitude", 0.0625);
        for (int i = 0; i < 1100; ++i) edits += ", " + param(node, "amplitude", 0.9);
        editor.edit(1, edits);
        expectEqual(editor.next("result").find("code") == nullptr, true);
      };
      fill("osc");
      // An editor that opens now sees the value that is to come.
      editor.send(R"({"kind": "open"})");
      const Json document = editor.next("document");
      const Json& node = document.find("document")->find("nodes")->array[0];
      expectNear(numberOf(*node.find("preset")->find("params"), "amplitude"),
                 0.9, 1e-6);
      std::string error;
      expectEqual(opened.engine.applyPreset(amplitude("loud", 0.5), &error), true);
      expectNear(opened.engine.value(level), 0.5, 1e-6);
      opened.render(4);
      opened.engine.value(level);
      expectNear(opened.render(16), 0.5, 1e-5);
      fill("osc");
      editor.edit(2, R"({"op": "remove", "node": "osc"}, )" + added("osc", 0.125, 1));
      editor.next("result");
      opened.render(4);
      opened.engine.value(level);
      expectNear(opened.render(16), 0.125, 1e-5);
      // In the order the host asked for.
      const std::vector<ShellPreset> presets = {amplitude("loud", 1)};
      opened.engine.setPresets(&presets, nullptr);
      opened.engine.requestPreset(0);
      opened.engine.setParam(level, 0.25f);
      expectNear(opened.engine.value(level), 0.25, 1e-6);
      opened.engine.pushParam(level, 0.75f);
      opened.engine.applyPreset(presets[0], &error);
      expectNear(opened.engine.value(level), 1, 1e-6);
    });
    test("a host without echoes sets any value", [] {
      Opened opened;
      const ShellParam level = hostParam("osc", "amplitude");
      opened.engine.setEditObserver({level}, {});
      Editor editor(opened.engine);
      editor.edit(1, param("osc", "amplitude", 1));
      editor.edit(2, param("osc", "amplitude", 0));
      editor.next("result");
      editor.next("result");
      opened.engine.pushParam(level.id, 1);
      expectNear(opened.engine.value(level.id), 1, 1e-6);
    });
    test("ramps on when the host hands the value back", [] {
      Opened opened;
      const ShellParam level = hostParam("osc", "amplitude");
      std::vector<float> told;
      opened.engine.setEditObserver(
          {level},
          {{}, [&](uint32_t, float value) { told.push_back(value); }, true});
      Editor editor(opened.engine);
      const auto echo = [&](float value) {
        opened.engine.pushParam(level.id, value);
        opened.engine.value(level.id);
      };
      editor.edit(1, later("osc", "amplitude", 0.75, R"("rampFrames": 48000)"));
      editor.next("result");
      expectEqual(told.size(), size_t(1));
      // Through a normalized float the value is not quite the same.
      echo(std::nextafter(0.75f, 1.0f));
      const float after = opened.render(20);
      expectEqual(after > 0.25f && after < 0.4f, true);
      // The echo of a value that is not the newest any more.
      editor.edit(2, param("osc", "amplitude", 0.5));
      editor.edit(3, param("osc", "amplitude", 0.6));
      editor.next("result");
      editor.next("result");
      echo(0.5f);
      expectNear(opened.render(16), 0.6, 1e-5);
      echo(0.6f);
      // What the host sets itself counts, also to a value it had.
      echo(0.5f);
      expectNear(opened.render(16), 0.5, 1e-5);
      echo(0.6f);
      expectNear(opened.render(16), 0.6, 1e-5);
    });
    test("tells the other editors, and the shell", [] {
      Opened opened;
      int edited = 0;
      std::vector<std::pair<uint32_t, float>> set;
      ShellParam master;
      master.node = "out";
      master.param = "master";
      master.id = aud_host_param_id("out", "master");
      opened.engine.setEditObserver(
          {master}, {[&] { edited += 1; },
                     [&](uint32_t id, float value) { set.push_back({id, value}); }});
      Editor editor(opened.engine);
      Editor other(opened.engine);
      editor.send(R"({"kind": "open"})");
      other.send(R"({"kind": "open"})");
      other.next("document");
      editor.edit(1, added("two", 0.5, 1) + ", " + param("out", "master", 0.5) +
                         ", " + param("osc", "amplitude", 0.5));
      const Json document = other.next("document");
      expectEqual(nodesOf(document), 3u);
      expectEqual(document.find("types") == nullptr, true);
      editor.next("result");
      opened.engine.run([] {});
      expectEqual(edited, 1);
      expectEqual(set.size(), size_t(1));
      expectEqual(set[0].first, master.id);
      expectNear(set[0].second, 0.5, 1e-6);
      // Its node stays; it can be connected otherwise.
      editor.edit(2, R"({"op": "remove", "node": "out"})");
      const Json result = editor.next("result");
      expectEqual(numberOf(result, "code"), double(AUD_ERROR_UNSUPPORTED));
      editor.edit(3, R"({"op": "disconnect", "from": "osc", "to": "out"})");
      expectEqual(editor.next("result").find("code") == nullptr, true);
      expectEqual(edited, 2);
    });
    test("keeps the reserve of memory free", [] {
      Opened opened;
      int64_t left = 100 << 20;
      opened.engine.setMemoryGuard([&] { return left; }, 64 << 20);
      Editor editor(opened.engine);
      editor.edit(1, added("two", 0.5, 1));
      expectEqual(editor.next("result").find("code") == nullptr, true);
      opened.engine.run([&] { left = 60 << 20; });
      editor.edit(2, added("three", 0.5, 2));
      const Json result = editor.next("result");
      expectEqual(numberOf(result, "code"), double(AUD_ERROR_OUT_OF_MEMORY));
      expectEqual(textOf(result, "message").find("60 MB") != std::string::npos,
                  true);
      // What frees memory or takes none passes.
      editor.edit(3, param("two", "amplitude", 0.25) +
                         R"(, {"op": "remove", "node": "osc"})");
      expectEqual(editor.next("result").find("code") == nullptr, true);
      expectNear(opened.render(8), 0.25, 1e-6);
      // No limit at all, as on a Mac.
      opened.engine.setMemoryGuard([] { return int64_t{-1}; }, 64 << 20);
      editor.edit(4, added("four", 0.5, 3));
      expectEqual(editor.next("result").find("code") == nullptr, true);
    });
    test("while a thread renders", [] {
      Opened opened;
      Editor editor(opened.engine);
      editor.send(R"({"kind": "open"})");
      std::atomic<bool> stop{false};
      std::thread audio([&] {
        while (!stop) {
          opened.render(1);
          std::this_thread::sleep_for(std::chrono::microseconds(200));
        }
      });
      double last = 0;
      for (int i = 0; i < 100; ++i) {
        const std::string id = "n" + std::to_string(i % 5);
        editor.edit(i, i % 10 < 5 ? added(id, 0.0625, 1 + i % 5)
                                  : R"({"op": "remove", "node": ")" + id + R"("})");
        const Json result = editor.next("result");
        expectEqual(result.find("code") == nullptr, true);
        last = numberOf(result, "revision");
      }
      double adopted = 0;
      while (adopted < last) {
        const double revision = numberOf(editor.next("adopted"), "revision");
        if (revision <= adopted) break;
        adopted = revision;
      }
      // Freeing a node that faded out is a revision of its own.
      expectEqual(adopted >= last, true);
      stop = true;
      audio.join();
    });
  });

  group("a temporary node", [] {
    const std::vector<std::string> none;

    test("leaves the project what it is and goes with its editor", [=] {
      Opened opened;
      int edited = 0;
      int tries = 0;
      EditObserver observer;
      observer.edited = [&] { edited += 1; };
      observer.temporarilyEdited = [&] { tries += 1; };
      opened.engine.setEditObserver({}, observer);
      Editor other(opened.engine);
      other.send(R"({"kind": "open"})");
      expectEqual(temporaryOf(other.next("document")), none);
      auto editor = std::make_unique<Editor>(opened.engine);
      editor->edit(1, tried("try", 0.5, 1) + ", " + param("try", "amplitude", 0.25));
      expectEqual(editor->next("result").find("code") == nullptr, true);
      expectNear(opened.render(16), 0.5, 1e-5);
      const Json document = other.next("document");
      expectEqual(nodesOf(document), 3u);
      expectEqual(temporaryOf(document), std::vector<std::string>{"try"});
      expectEqual(opened.engine.editedGraph(), std::string());
      expectEqual(edited, 0);
      expectEqual(tries, 1);
      // The nodes of others stay, and so does one that took the id of its own.
      other.edit(1, tried("mine", 0.125, 2));
      expectEqual(other.next("result").find("code") == nullptr, true);
      editor->edit(2, tried("gone", 0.5, 3));
      editor->edit(3, R"({"op": "remove", "node": "gone"})");
      editor->next("result");
      editor->next("result");
      other.edit(2, tried("gone", 0.0625, 3));
      other.next("result");
      const size_t heard = editor->count();
      editor->session.setHearsTransport(false);
      editor.reset();
      expectEqual(heard, 0u);
      const Json left = other.next("document");
      expectEqual(nodesOf(left), 4u);
      expectEqual(temporaryOf(left), (std::vector<std::string>{"mine", "gone"}));
      expectNear(opened.render(16), 0.4375, 1e-5);
      expectEqual(opened.engine.editedGraph(), std::string());
      expectEqual(edited, 0);
    });

    test("is not in the state of an edited graph", [] {
      Opened opened;
      auto editor = std::make_unique<Editor>(opened.engine);
      editor->edit(1, added("two", 0.5, 1));
      editor->next("result");
      const std::string saved = opened.engine.editedGraph();
      editor->edit(2, tried("try", 1, 2));
      editor->next("result");
      expectEqual(opened.engine.editedGraph(), saved);
      expectNear(opened.render(16), 1.75, 1e-5);
      // A host that restores what plays does not end what the editor does.
      std::string error;
      expectEqual(opened.engine.restoreGraph(saved, &error), true);
      expectNear(opened.render(16), 1.75, 1e-5);
      editor.reset();
      expectNear(opened.render(16), 0.75, 1e-5);
      expectEqual(opened.engine.editedGraph(), saved);
    });

    test("ends with the graph another state replaces", [] {
      Opened opened;
      Editor other(opened.engine);
      other.send(R"({"kind": "open"})");
      other.next("document");
      std::string error;
      {
        Editor editor(opened.engine);
        editor.edit(1, tried("two", 0.5, 1));
        editor.next("result");
        // The state brings a node of that name, which is no editor's.
        Opened saved;
        Editor maker(saved.engine);
        maker.edit(1, added("two", 0.125, 1));
        maker.next("result");
        expectEqual(
            opened.engine.restoreGraph(saved.engine.editedGraph(), &error), true);
        expectNear(opened.render(16), 0.375, 1e-5);
      }
      expectNear(opened.render(16), 0.375, 1e-5);
    });

    test("is not there for a preset", [] {
      Opened opened;
      Editor editor(opened.engine);
      std::string error;
      // The graph of the bundle takes all it can, also a node it does not know.
      editor.edit(1, tried("chorus", 0.5, 1));
      editor.next("result");
      ShellPreset preset = amplitude("loud", 1);
      preset.nodes.push_back(
          {"chorus", R"({"schema": 1, "type": "aud.graph.oscillator",
                         "params": {"amplitude": 0}})"});
      expectEqual(opened.engine.applyPreset(preset, &error), false);
      expectEqual(error, std::string("preset loud, node chorus: unknown node"));
      expectNear(opened.render(16), 1.5, 1e-5);
      expectEqual(opened.engine.editedGraph(), std::string());
      // An edited graph that lacks a node takes the rest: the temporary one
      // does not make another sound of it.
      editor.edit(2, param("osc", "amplitude", 0.25));
      editor.next("result");
      expectEqual(opened.engine.applyPreset(preset, &error), false);
      expectNear(opened.render(16), 1.5, 1e-5);
      // One that took the place of a node of the preset is no such node.
      editor.edit(3, R"({"op": "remove", "node": "osc"}, )" +
                         added("two", 0.125, 2) + ", " + tried("osc", 0.25, 0));
      editor.next("result");
      expectEqual(opened.engine.applyPreset(amplitude("loud", 1), &error), false);
      expectEqual(error.find("osc is gone") != std::string::npos, true);
      expectNear(opened.render(16), 0.875, 1e-5);
    });

    test("keeps a value that waits when a preset applies", [] {
      Opened opened;
      Editor editor(opened.engine);
      editor.edit(1, tried("chorus", 0.5, 1));
      editor.next("result");
      opened.render(8);
      // While the host renders nothing, a full queue holds the values back.
      std::string edits;
      for (int i = 0; i < 1100; ++i) {
        edits += param("chorus", "amplitude", 0.0625) + ", ";
      }
      editor.edit(2, edits + param("chorus", "amplitude", 0.75));
      expectEqual(editor.next("result").find("code") == nullptr, true);
      ShellPreset preset;
      preset.id = "wide";
      preset.nodes = {
          {"chorus", R"({"schema": 1, "type": "aud.graph.oscillator",
                         "params": {"amplitude": 0}})"}};
      std::string error;
      expectEqual(opened.engine.applyPreset(preset, &error), false);
      opened.render(4);
      opened.engine.value(0);
      expectNear(opened.render(16), 1, 1e-5);
    });

    test("leaves a project alone that did not load", [] {
      Opened opened;
      std::string error;
      const std::string broken = R"({"schema": 1, "nodes": [{"id": "x",
          "type": "aud.not.there"}]})";
      expectEqual(opened.engine.restoreGraph(broken, &error), false);
      {
        Editor editor(opened.engine);
        editor.edit(1, tried("try", 0.5, 1));
        editor.next("result");
        expectEqual(opened.engine.editedGraph(), broken);
      }
      expectEqual(opened.engine.editedGraph(), broken);
    });
  });

  group("presets", [] {
    test("tell the editor", [] {
      Opened opened;
      Editor editor(opened.engine);
      editor.send(R"({"kind": "open"})");
      editor.next("document");
      editor.edit(1, added("two", 0.5, 1));
      editor.next("result");
      std::string error;
      expectEqual(opened.engine.applyPreset(amplitude("loud", 1), &error), true);
      expectEqual(nodesOf(editor.next("document")), 3u);
      expectNear(opened.render(16), 1.5, 1e-6);
    });

    test("leave a graph alone that has lost one of their nodes", [] {
      Opened opened;
      Editor editor(opened.engine);
      editor.send(R"({"kind": "open"})");
      editor.next("document");
      editor.edit(1, added("two", 0.5, 1) + R"(, {"op": "remove", "node": "osc"})");
      editor.next("result");
      ShellPreset preset;
      preset.id = "quiet";
      preset.nodes = {
          {"osc", R"({"schema": 1, "type": "aud.graph.oscillator",
                      "params": {"amplitude": 1}})"},
          {"out", R"({"schema": 1, "type": "aud.graph.mixer",
                      "params": {"master": 0.5}})"}};
      std::string error;
      expectEqual(opened.engine.applyPreset(preset, &error), false);
      expectEqual(error.find("osc") != std::string::npos, true);
      expectNear(opened.render(16), 0.5, 1e-6);
      // Without edits the nodes of the bundle are there again.
      expectEqual(opened.engine.restoreGraph("", &error, &preset), true);
      expectNear(opened.render(16), 0.5, 1e-6);
    });

    test("reach the other nodes of an edited graph that lacks one", [] {
      Opened opened;
      Editor editor(opened.engine);
      editor.edit(1, param("osc", "amplitude", 0.5));
      editor.next("result");
      // As in a project of a version that had no chorus yet
      ShellPreset preset = amplitude("loud", 1);
      preset.nodes.push_back(
          {"chorus", R"({"schema": 1, "type": "aud.graph.mixer"})"});
      std::string error;
      expectEqual(opened.engine.applyPreset(preset, &error), false);
      expectEqual(error.find("chorus") != std::string::npos, true);
      expectNear(opened.render(16), 1, 1e-6);
    });

    test("leave an edited graph alone if a node refuses its part", [] {
      Opened opened;
      Editor editor(opened.engine);
      editor.edit(1, param("osc", "amplitude", 0.5));
      editor.next("result");
      ShellPreset preset = amplitude("loud", 1);
      preset.nodes.push_back(
          {"out", R"({"schema": 1, "type": "aud.graph.oscillator"})"});
      std::string error;
      expectEqual(opened.engine.applyPreset(preset, &error), false);
      expectEqual(error.find("out") != std::string::npos, true);
      expectNear(opened.render(16), 0.5, 1e-6);
    });
  });

  group("a preset the host asked for", [] {
    test("is older than what follows it", [] {
      const std::vector<ShellPreset> presets = {amplitude("loud", 1),
                                                amplitude("quiet", 0.125)};
      const uint32_t level = aud_host_param_id("osc", "amplitude");
      for (int round = 0; round < 20; ++round) {
        Opened opened;
        int applied = 0;
        // The shells read the values back in the call.
        opened.engine.setPresets(&presets, [&](uint32_t) {
          applied += 1;
          opened.engine.value(level);
        });
        std::string error;
        opened.engine.requestPreset(1);
        expectNear(opened.engine.value(level), 0.125, 1e-6);
        Editor editor(opened.engine);
        editor.edit(1, added("two", 0.5, 1));
        editor.next("result");
        opened.engine.requestPreset(0);
        const std::string loud = opened.engine.editedGraph();
        expectEqual(applied, 2);
        // A restored state and a chosen preset replace one that waits.
        opened.engine.requestPreset(1);
        expectEqual(opened.engine.restoreGraph(loud, &error), true);
        expectNear(opened.engine.value(level), 1, 1e-6);
        opened.engine.requestPreset(0);
        opened.engine.applyPreset(presets[1], &error);
        expectNear(opened.engine.value(level), 0.125, 1e-6);
      }
    });
  });

  group("the state of an instance", [] {
    test("is restored again and again while nothing renders", [] {
      Opened opened;
      Editor editor(opened.engine);
      std::string edits;
      for (int i = 0; i < 60; ++i) {
        edits += (i == 0 ? "" : ", ") + added("n" + std::to_string(i), 0, 1);
      }
      editor.edit(1, edits);
      editor.next("result");
      const std::string one = opened.engine.editedGraph();
      editor.edit(2, param("osc", "amplitude", 0.5));
      editor.next("result");
      const std::string two = opened.engine.editedGraph();
      std::string error;
      for (int i = 0; i < 20; ++i) {
        expectEqual(opened.engine.restoreGraph(i % 2 == 0 ? one : two, &error),
                    true);
      }
      expectEqual(error, std::string());
      expectNear(opened.render(16), 0.5, 1e-6);
    });
    test("that plays already is not loaded again", [] {
      Opened opened;
      Editor editor(opened.engine);
      editor.send(R"({"kind": "open"})");
      editor.edit(1, added("two", 0.5, 1));
      const double revision = numberOf(editor.next("result"), "revision");
      // As the shells keep it.
      ShellState state;
      state.document = opened.engine.editedGraph();
      ShellState read;
      std::string error;
      expectEqual(decodeState(encodeState(state), &read, &error), true);
      expectEqual(opened.engine.restoreGraph(read.document, &error), true);
      editor.edit(2, param("osc", "amplitude", 0.25));
      expectEqual(numberOf(editor.next("result"), "revision"), revision);
    });
    test("stays in the project when it does not load", [] {
      const std::filesystem::path folder =
          std::filesystem::temp_directory_path() / "aud_plugin_graph_missing";
      std::filesystem::create_directories(folder);
      std::ofstream(folder / "a.sfz") << "<region>";
      Opened opened;
      opened.engine.setSharedFolder(folder.string());
      Editor editor(opened.engine);
      editor.edit(1, added("two", 0.5, 1) +
                         R"(, {"op": "asset", "id": "a", "path": "shared:a.sfz"})");
      editor.next("result");
      const std::string document = opened.engine.editedGraph();
      std::filesystem::remove_all(folder);
      const std::vector<ShellPreset> presets = {amplitude("loud", 1)};
      std::string error;
      const auto missing = [&](Opened& other) {
        other.engine.setPresets(&presets, nullptr);
        error.clear();
        expectEqual(other.engine.restoreGraph(document, &error, &presets[0]),
                    false);
        expectEqual(error.find("a.sfz") != std::string::npos, true);
        // The graph of the bundle plays, with the preset of the state.
        expectNear(other.render(16), 1, 1e-6);
        expectEqual(other.engine.editedGraph(), document);
      };
      // Also in an instance whose graph is another edited one. What plays
      // already needs no file.
      expectEqual(opened.engine.restoreGraph(document, &error), true);
      editor.edit(2, param("two", "amplitude", 0.25));
      editor.next("result");
      missing(opened);
      expectEqual(opened.engine.restoreGraph("", &error), true);
      expectEqual(opened.engine.editedGraph(), std::string());
      // What the user makes of the other graph takes its place.
      Opened edited;
      missing(edited);
      Editor next(edited.engine);
      next.edit(1, "");
      next.next("result");
      expectEqual(edited.engine.editedGraph(), document);
      next.edit(2, param("osc", "amplitude", 0.5));
      next.next("result");
      expectEqual(edited.engine.editedGraph() == document, false);
      Opened chosen;
      missing(chosen);
      chosen.engine.requestPreset(0);
      expectEqual(chosen.engine.editedGraph(), std::string());
      missing(chosen);
      chosen.engine.applyPreset(presets[0], &error);
      expectEqual(chosen.engine.editedGraph(), std::string());
      // An edited graph holds what its preset set.
      Opened held;
      Editor last(held.engine);
      last.edit(1, param("osc", "amplitude", 0.5));
      last.next("result");
      const std::string half = held.engine.editedGraph();
      expectEqual(held.engine.restoreGraph("", &error, &presets[0]), true);
      expectNear(held.render(16), 1, 1e-6);
      expectEqual(held.engine.restoreGraph("", &error), true);
      expectEqual(held.engine.restoreGraph(half, &error, &presets[0]), true);
      expectNear(held.render(16), 0.5, 1e-6);
      // Once the file is back, the project is whole.
      std::filesystem::create_directories(folder);
      std::ofstream(folder / "a.sfz") << "<region>";
      Opened whole;
      whole.engine.setSharedFolder(folder.string());
      expectEqual(whole.engine.restoreGraph(document, &error), true);
      expectNear(whole.render(8), 0.75, 1e-6);
      std::filesystem::remove_all(folder);
    });
    test("tells the editor of its parameters", [] {
      Opened opened;
      Editor editor(opened.engine);
      editor.send(R"({"kind": "open"})");
      editor.next("document");
      const uint32_t level = aud_host_param_id("osc", "amplitude");
      opened.engine.setParams({{level, 0.5f}});
      const Json document = editor.next("document");
      const Json& node = document.find("document")->find("nodes")->array[0];
      expectEqual(numberOf(*node.find("preset")->find("params"), "amplitude"),
                  0.5);
    });
    test("is the document of an edited graph, and only of one", [] {
      Opened opened;
      expectEqual(opened.engine.editedGraph(), std::string());
      Editor editor(opened.engine);
      editor.edit(1, "");
      editor.next("result");
      expectEqual(opened.engine.editedGraph(), std::string());
      editor.edit(2, added("two", 0.5, 1));
      editor.next("result");
      const std::string document = opened.engine.editedGraph();
      expectEqual(document.empty(), false);
      // Another instance plays it without an editor.
      Opened other;
      std::string error;
      expectEqual(other.engine.restoreGraph(document, &error), true);
      expectNear(other.render(8), 0.75, 1e-6);
      expectEqual(other.engine.editedGraph(), document);
      // A state without a document brings the one of the bundle back.
      expectEqual(other.engine.restoreGraph("", &error), true);
      expectNear(other.render(8), 0.25, 1e-6);
      expectEqual(other.engine.editedGraph(), std::string());
    });
    test("tells the editor", [] {
      Opened opened;
      Editor editor(opened.engine);
      editor.edit(1, added("two", 0.5, 1));
      editor.next("result");
      editor.send(R"({"kind": "open"})");
      expectEqual(nodesOf(editor.next("document")), 3u);
      std::string error;
      expectEqual(opened.engine.restoreGraph("", &error), true);
      expectEqual(nodesOf(editor.next("document")), 2u);
    });
    test("is refused when it does not load or lacks what the host sees", [] {
      Opened opened;
      ShellParam master;
      master.node = "out";
      master.param = "master";
      master.id = aud_host_param_id("out", "master");
      // The settings may name one the document does not have.
      opened.engine.setEditObserver({master, hostParam("gone", "level")}, {});
      std::string error;
      expectEqual(opened.engine.restoreGraph(kDocument, &error), true);
      expectEqual(opened.engine.restoreGraph("{}", &error), false);
      expectEqual(error.empty(), false);
      const std::string none =
          R"({"schema": 1, "outputChannels": [2], "nodes": []})";
      error.clear();
      expectEqual(opened.engine.restoreGraph(none, &error), false);
      expectEqual(error.find("node out") != std::string::npos, true);
      expectNear(opened.render(8), 0.25, 1e-6);
      expectEqual(opened.engine.editedGraph(), none);
    });
  });

  group("shared:", [] {
    test("leads to the shared folder, and the state keeps the name", [] {
      const std::filesystem::path folder =
          std::filesystem::temp_directory_path() / "aud_plugin_graph_shared";
      std::filesystem::create_directories(folder);
      std::ofstream(folder / "a.sfz") << "<region>";
      Engine engine;
      engine.setSharedFolder(folder.string());
      std::string error;
      expectEqual(engine.open(kDocument, "/nowhere", 48000, kFrames, &error), true);
      Editor editor(engine);
      editor.edit(1, R"({"op": "asset", "id": "a", "path": "shared:a.sfz"})");
      expectEqual(editor.next("result").find("code") == nullptr, true);
      editor.edit(2, R"({"op": "asset", "id": "b", "path": "shared:b.sfz"})");
      expectEqual(numberOf(editor.next("result"), "code"),
                  double(AUD_ERROR_NOT_FOUND));
      const std::string document = engine.editedGraph();
      expectEqual(document.find("\"shared:a.sfz\"") != std::string::npos, true);
      expectEqual(document.find(folder.string()), std::string::npos);
      std::filesystem::remove_all(folder);
    });
  });

  group("input", [] {
    test("reaches the graph, and is silence without a buffer", [] {
      Engine engine;
      std::string error;
      const char* const document = R"({"schema": 1, "inputChannels": [2],
          "outputChannels": [2], "nodes": [],
          "connections": [{"from": "graph", "to": "graph"}]})";
      expectEqual(engine.open(document, "", 48000, kFrames, &error, 1), true);
      engine.setActive(true);
      std::vector<float> left(kFrames), right(kFrames);
      std::vector<float> quarter(kFrames, 0.25f), half(kFrames, 0.5f);
      const float* inputs[] = {quarter.data(), half.data()};
      float* outputs[] = {left.data(), right.data()};
      EngineBlock block;
      block.outputs = outputs;
      block.inputs = inputs;
      block.channels = 2;
      block.frames = kFrames;
      for (int i = 0; i < 8; ++i) engine.render(block);
      expectNear(left[kFrames - 1], 0.25, 1e-6);
      expectNear(right[kFrames - 1], 0.5, 1e-6);
      block.inputs = nullptr;
      engine.render(block);
      expectNear(left[kFrames - 1], 0, 1e-6);
    });
  });

  group("sixteen inputs", [] {
    // An instance whose graph lets the input buses `listened` through. The level of
    // input b, from 0, is a power of two of its own, so that a sum tells which of them
    // arrived: 2^-b at the left and the negative of it at the right.
    struct Inputs {
      explicit Inputs(const std::vector<int>& listened,
                      const std::string& channels = R"([2, 2, 2, 2, 2, 2, 2, 2,
                                                       2, 2, 2, 2, 2, 2, 2, 2])") {
        std::string connections;
        for (const int bus : listened) {
          connections += (connections.empty() ? "" : ", ") +
                         (R"({"from": "graph", "fromBus": )" + std::to_string(bus) +
                          R"(, "to": "graph"})");
        }
        std::string error;
        if (!engine.open(R"({"schema": 1, "inputChannels": )" + channels +
                             R"(, "outputChannels": [2], "nodes": [],
                                 "connections": [)" + connections + "]}",
                         "", 48000, kFrames, &error, kMaxAudioInputs) ||
            !engine.setActive(true)) {
          aud_plugin_test::fail("open: " + error, __FILE__, __LINE__);
        }
        for (uint32_t c = 0; c < 2 * kMaxAudioInputs; ++c) {
          const float level = std::ldexp(1.0f, -static_cast<int>(c / 2));
          samples.emplace_back(kFrames, c % 2 == 0 ? level : -level);
        }
        for (const auto& channel : samples) inputs.push_back(channel.data());
      }

      // The level at the left, or at the right, behind the fade of the start.
      float render(uint32_t numInputs, size_t channel = 0) {
        std::vector<float> out[2] = {std::vector<float>(kFrames),
                                     std::vector<float>(kFrames)};
        float* outputs[] = {out[0].data(), out[1].data()};
        for (int i = 0; i < 8; ++i) {
          EngineBlock block;
          block.inputs = inputs.data();
          block.numInputs = numInputs;
          block.outputs = outputs;
          block.channels = 2;
          block.frames = kFrames;
          engine.render(block);
        }
        return out[channel][kFrames - 1];
      }

      Engine engine;
      std::vector<std::vector<float>> samples;
      std::vector<const float*> inputs;
    };
    const std::vector<int> all = {0, 1, 2,  3,  4,  5,  6,  7,
                                  8, 9, 10, 11, 12, 13, 14, 15};
    // The sum of the levels of the inputs `first` to `last`, from 0.
    const auto sum = [](int first, int last) {
      double level = 0;
      for (int b = first; b <= last; ++b) level += std::ldexp(1.0, -b);
      return level;
    };

    test("are the input buses of the graph, each with its number", [=] {
      for (const int bus : all) {
        Inputs opened({bus});
        const double level = std::ldexp(1.0, -bus);
        expectNear(opened.render(kMaxAudioInputs, 0), level, 1e-7);
        expectNear(opened.render(kMaxAudioInputs, 1), -level, 1e-7);
      }
      expectNear(Inputs(all).render(kMaxAudioInputs), sum(0, 15), 1e-6);
    });

    test("are silence where the host brings nothing", [=] {
      Inputs opened(all);
      // Fewer inputs than the plugin has.
      expectNear(opened.render(3), sum(0, 2), 1e-6);
      expectNear(opened.render(0), 0, 1e-7);
      // An input without buffers, and one with a single channel.
      opened.inputs[2 * 4] = opened.inputs[2 * 4 + 1] = nullptr;
      opened.inputs[2 * 6] = nullptr;
      expectNear(opened.render(kMaxAudioInputs, 0),
                 sum(0, 15) - std::ldexp(1.0, -4) - std::ldexp(1.0, -6), 1e-6);
      expectNear(opened.render(kMaxAudioInputs, 1), std::ldexp(1.0, -4) - sum(0, 15),
                 1e-6);
      // Also after the host chose another length of its blocks and came back.
      expectEqual(opened.engine.prepare(96000, kFrames / 2), true);
      expectEqual(opened.engine.prepare(48000, kFrames), true);
      expectNear(opened.render(2), sum(0, 1), 1e-6);
    });

    test("are there behind a document with the first ones only", [=] {
      Inputs opened({0}, "[2]");
      expectNear(opened.render(kMaxAudioInputs), 1, 1e-7);
      Editor editor(opened.engine);
      editor.send(R"({"kind": "open"})");
      const Json document = editor.next("document");
      expectEqual(document.find("document")->find("inputChannels")->array.size(),
                  size_t(16));
      editor.edit(1, R"({"op": "connect", "from": "graph", "fromBus": 15,
                         "to": "graph"})");
      expectEqual(editor.next("result").find("code") == nullptr, true);
      expectNear(opened.render(kMaxAudioInputs), 1 + std::ldexp(1.0, -15), 1e-7);
    });

    test("are no more than sixteen", [] {
      Engine engine;
      std::string error;
      expectEqual(engine.open(kDocument, "", 48000, kFrames, &error,
                              kMaxAudioInputs + 1),
                  false);
      expectEqual(error, std::string("too many inputs"));
    });

    test("load a project with fewer inputs, once", [=] {
      // A plugin with one input, whose editor halves it with a mixer.
      std::string saved;
      {
        Engine engine;
        std::string error;
        expectEqual(engine.open(R"({"schema": 1, "inputChannels": [2],
                                    "outputChannels": [2]})",
                                "", 48000, kFrames, &error, 1),
                    true);
        Editor editor(engine);
        editor.edit(1, R"({"op": "create", "node": {"id": "half",
            "type": "aud.graph.mixer", "inputChannels": [2, 2, 2, 2, 2, 2, 2, 2],
            "outputChannels": [2], "preset": {"schema": 1, "type":
            "aud.graph.mixer", "params": {"master": 0.5}}}},
            {"op": "connect", "from": "graph", "to": "half"},
            {"op": "connect", "from": "half", "to": "graph"})");
        expectEqual(editor.next("result").find("code") == nullptr, true);
        ShellState state;
        state.document = engine.editedGraph();
        ShellState read;
        expectEqual(decodeState(encodeState(state), &read, &error), true);
        saved = read.document;
      }
      Json document;
      aud::parseJson(saved.data(), saved.size(), &document, nullptr);
      expectEqual(document.find("inputChannels")->array.size(), size_t(1));

      Inputs opened({});
      expectNear(opened.render(kMaxAudioInputs), 0, 1e-7);
      Editor editor(opened.engine);
      editor.send(R"({"kind": "open"})");
      editor.next("document");
      std::string error;
      expectEqual(opened.engine.restoreGraph(saved, &error), true);
      expectEqual(error, std::string());
      editor.next("document");
      // The values of a parameter make no other revision.
      editor.edit(2, param("half", "master", 0.5));
      const double revision = numberOf(editor.next("result"), "revision");
      // The audio of input 1 is where it was, and of no other.
      expectNear(opened.render(kMaxAudioInputs), 0.5, 1e-6);
      // Restored again while it plays, it changes nothing: nobody hears of another
      // graph, and the revision is that of before.
      expectEqual(opened.engine.restoreGraph(saved, &error), true);
      expectEqual(editor.heardDocument(), false);
      editor.edit(2, param("half", "master", 0.5));
      expectEqual(numberOf(editor.next("result"), "revision"), revision);
      // What is saved now names all inputs, and is no other document either.
      const std::string again = opened.engine.editedGraph();
      aud::parseJson(again.data(), again.size(), &document, nullptr);
      expectEqual(document.find("inputChannels")->array.size(), size_t(16));
      for (const std::string& same : {again, saved}) {
        expectEqual(opened.engine.restoreGraph(same, &error), true);
        expectEqual(editor.heardDocument(), false);
        editor.edit(3, param("half", "master", 0.5));
        expectEqual(numberOf(editor.next("result"), "revision"), revision);
      }
      expectNear(opened.render(kMaxAudioInputs), 0.5, 1e-6);
    });

    test("are heard of by an editor that watches them", [] {
      Opened opened;
      Editor editor(opened.engine);
      Editor deaf(opened.engine);
      std::atomic<uint32_t> on{0};
      // The lists the editor heard for `ms` milliseconds, each as a text.
      const auto heard = [&](int ms) {
        std::this_thread::sleep_for(std::chrono::milliseconds(ms));
        std::vector<std::string> lists;
        std::lock_guard<std::mutex> lock(editor.mutex);
        for (const Json& message : editor.heard) {
          if (textOf(message, "type") != "audioInputs") continue;
          std::string text;
          for (const Json& input : message.find("on")->array) {
            text += std::to_string(static_cast<int>(input.number)) + " ";
          }
          lists.push_back(text);
        }
        editor.heard.clear();
        return lists;
      };
      using Lists = std::vector<std::string>;
      expectEqual(heard(100) == Lists(), true);
      // The state once, also when nothing is on; nothing renders meanwhile, and no
      // count of the MIDI changes.
      editor.session.watchInputs(&on);
      expectEqual(heard(300) == Lists({""}), true);
      on = 1u << 1 | 1u << 4;
      expectEqual(heard(300) == Lists({"2 5 "}), true);
      // Sixteen switches in a row.
      for (uint32_t b = 0; b < 16; ++b) on |= 1u << b;
      const Lists lists = heard(400);
      expectEqual(lists.size() == 1 || lists.size() == 2, true);
      expectEqual(lists.empty() ? std::string() : lists.back(),
                  std::string("1 2 3 4 5 6 7 8 9 10 11 12 13 14 15 16 "));
      // Beside the counts of the MIDI, which have a time of their own.
      EditorMidi midi;
      editor.session.watchMidi(&midi);
      midi.play({0x90, 60, 100}, 48000 * 60, false, 0, 48000);
      on = 1;
      expectEqual(heard(300) == Lists({"1 "}), true);
      editor.session.watchInputs(nullptr);
      opened.engine.run([] {});
      on = 3;
      expectEqual(heard(200) == Lists(), true);
      expectEqual(deaf.count(), size_t(0));
    });
  });

  group("transport", [] {
    test("reaches an editor that hears it", [] {
      Opened opened;
      Editor editor(opened.engine);
      Editor deaf(opened.engine);
      editor.session.setHearsTransport(true);
      TransportClock clock(true);
      clock.reset(48000);
      HostTransport host;
      host.tempoValid = true;
      host.tempo = 90;
      const auto block = [&] {
        AudTransportSegment segment;
        clock.advance(host, kFrames, &segment);
        opened.engine.publishTransport(segment, host.playing);
        opened.render(1);
      };
      const auto next = [&] {
        for (int i = 0; i < 1000; ++i) {
          block();
          {
            std::lock_guard<std::mutex> lock(editor.mutex);
            if (!editor.heard.empty()) {
              const Json found = editor.heard.front();
              editor.heard.erase(editor.heard.begin());
              return found;
            }
          }
          std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
        aud_plugin_test::fail("no transport", __FILE__, __LINE__);
        return Json::ofObject();
      };
      const Json first = next();
      expectEqual(textOf(first, "type"), std::string("transport"));
      expectEqual(numberOf(first, "tempo"), 90.0);
      expectEqual(numberOf(first, "sampleRate"), 48000.0);
      expectEqual(first.find("plays")->boolean, false);
      expectEqual(numberOf(first, "timeNs") > 0, true);
      // The beat and the sample position are of the same block.
      const Json second = next();
      const double frames =
          numberOf(second, "samplePosition") - numberOf(first, "samplePosition");
      expectEqual(frames > 0, true);
      expectNear(numberOf(second, "beat") - numberOf(first, "beat"),
                 frames / 48000 * 1.5, 1e-6);
      host.playing = true;
      host.positionValid = true;
      host.position = 64;
      Json third = next();
      while (!third.find("plays")->boolean) third = next();
      expectNear(numberOf(third, "beat"), 64, 1e-6);
      editor.session.setHearsTransport(false);
      opened.engine.run([] {});
      const size_t before = editor.count();
      for (int i = 0; i < 50; ++i) {
        block();
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
      }
      expectEqual(editor.count(), before);
      expectEqual(deaf.count(), size_t(0));
    });
  });

  group("midiStatus", [] {
    test("tells an editor that watches the counts when one changed", [] {
      Opened opened;
      Editor editor(opened.engine);
      Editor deaf(opened.engine);
      EditorMidi midi;
      editor.session.watchMidi(&midi);
      const auto status = [&]() -> Json {
        for (int i = 0; i < 200; ++i) {
          opened.render(1);
          {
            std::lock_guard<std::mutex> lock(editor.mutex);
            for (auto it = editor.heard.begin(); it != editor.heard.end(); ++it) {
              if (textOf(*it, "type") != "midiStatus") continue;
              const Json found = *it;
              editor.heard.erase(it);
              return found;
            }
          }
          std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        return Json::ofObject();
      };
      // Nothing changed, nothing is said.
      expectEqual(status().find("type") == nullptr, true);
      expectEqual(midi.play({0x90, 60, 100}, 48000 * 60, false, 0, 48000), false);
      const Json first = status();
      expectEqual(numberOf(first, "refused"), 1.0);
      expectEqual(numberOf(first, "late"), 0.0);
      expectEqual(numberOf(first, "remoteLost"), 0.0);
      midi.play({0x90, 60, 100}, 48000 * 60, false, 0, 48000);
      midi.play({0x90, 60, 100}, 48000 * 60, false, 0, 48000);
      expectEqual(numberOf(status(), "refused"), 3.0);
      editor.session.watchMidi(nullptr);
      midi.play({0x90, 60, 100}, 48000 * 60, false, 0, 48000);
      expectEqual(status().find("type") == nullptr, true);
      expectEqual(deaf.count(), size_t(0));
    });
    test("hands what the second input got to an editor of version 5", [] {
      Opened opened;
      Editor editor(opened.engine);
      Editor deaf(opened.engine);
      EditorMidi midi;
      editor.session.watchMidi(&midi);
      opened.engine.run([] {});
      RemoteEvent bend;
      bend.bytes[0] = 0xE1;
      bend.bytes[1] = 0;
      bend.bytes[2] = 64;
      bend.size = 3;
      bend.at = 4800;
      opened.engine.pushRemote(bend);
      opened.engine.publishRemote();
      Json found = Json::ofObject();
      for (int i = 0; i < 400 && found.find("type") == nullptr; ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
        std::lock_guard<std::mutex> lock(editor.mutex);
        for (const Json& heard : editor.heard) {
          if (textOf(heard, "type") == "remoteMidi") found = heard;
        }
      }
      const Json* events = found.find("events");
      expectEqual(events != nullptr && events->isArray() && events->array.size() == 1, true);
      if (events == nullptr || events->array.empty()) return;
      expectEqual(numberOf(events->array[0], "at"), 4800.0);
      const Json* bytes = events->array[0].find("bytes");
      expectEqual(bytes->array.size(), size_t(3));
      expectEqual(bytes->array[0].number, 225.0);
      expectEqual(deaf.count(), size_t(0));
    });
    test("hands the second input on at once", [] {
      Opened opened;
      Editor editor(opened.engine);
      EditorMidi midi;
      editor.session.watchMidi(&midi);
      opened.engine.run([] {});
      RemoteEvent note;
      note.bytes[0] = 0x90;
      note.bytes[1] = 60;
      note.bytes[2] = 100;
      note.size = 3;
      std::vector<double> waits;
      // Each note follows the last one at once, when the control thread has
      // just gone to sleep: one that does not wake it waits for 10 ms.
      for (size_t i = 1; i <= 21; ++i) {
        const auto start = std::chrono::steady_clock::now();
        opened.engine.pushRemote(note);
        opened.engine.publishRemote();
        editor.await(i);
        waits.push_back(std::chrono::duration<double, std::milli>(
                            std::chrono::steady_clock::now() - start)
                            .count());
      }
      std::sort(waits.begin(), waits.end());
      // In the round of the notifications it were 33 ms.
      expectEqual(waits[10] < 8, true);
    });
  });

  group("messages", [] {
    test("go to a node and come back from it", [] {
      Opened opened;
      Editor editor(opened.engine);
      editor.send(R"({"kind": "open"})");
      editor.edit(1, R"({"op": "create", "node": {"id": "tap",
          "type": "aud.graph.tap"}}, {"op": "connect", "from": "osc",
          "to": "tap"}, {"op": "param", "node": "tap", "param": "interval",
          "value": 0.02})");
      expectEqual(editor.next("result").find("code") == nullptr, true);
      const Json levels = editor.next("message", [&] { opened.render(4); });
      expectEqual(textOf(levels, "node"), std::string("tap"));
      expectEqual(textOf(*levels.find("message"), "address"),
                  std::string("/levels"));
      const auto& arguments = levels.find("message")->find("arguments")->array;
      expectEqual(!arguments.empty() && arguments[0].isObject(), true);
      expectEqual(numberOf(levels, "samplePosition") > 0, true);
      // A message that is taken is not answered, one that is refused is.
      const auto message = [](int id, const std::string& node,
                              const std::string& content,
                              const std::string& more = "") {
        return R"({"kind": "message", "id": )" + std::to_string(id) +
               R"(, "node": ")" + node + R"(", "message": )" + content + more +
               "}";
      };
      const std::string clear = R"({"address": "/clear", "arguments": []})";
      editor.send(message(2, "tap", clear, R"(, "at": 100000, "event": 3)"));
      editor.send(message(3, "tap", R"({"address": "/all", "arguments": [
          true, false, null, {"i": 1}, {"i": 5000000000}, {"h": 2}, {"f": 0.5},
          {"s": "text"}, {"b": "AAEC"}, {"I": true}]})"));
      editor.send(message(4, "none", clear));
      const auto refused = [&](int id, int32_t code) {
        const Json result = editor.next("result");
        expectEqual(numberOf(result, "id"), double(id));
        expectEqual(numberOf(result, "code"), double(code));
      };
      refused(4, AUD_ERROR_NOT_FOUND);
      editor.send(message(5, "osc", clear));
      refused(5, AUD_ERROR_UNSUPPORTED);
      for (const char* bad : {R"({"arguments": []})",
                              R"({"address": "/x", "arguments": 1})",
                              R"({"address": "/x", "arguments": [{"t": 1}]})",
                              R"({"address": "/x", "arguments": [7]})"}) {
        editor.send(message(6, "tap", bad));
        refused(6, AUD_ERROR_INVALID_ARGUMENT);
      }
      editor.send(message(7, "tap", clear, R"(, "at": 0.5)"));
      refused(7, AUD_ERROR_INVALID_ARGUMENT);
    });
  });

  group("midi", [] {
    const auto midi = [](int id, const std::string& node,
                         const std::string& bytes) {
      return R"({"kind": "midi", "id": )" + std::to_string(id) +
             R"(, "node": ")" + node + R"(", "bytes": )" + bytes + "}";
    };
    test("is refused if it is none", [=] {
      Opened opened;
      Editor editor(opened.engine);
      editor.send(R"({"kind": "open"})");
      const auto refused = [&](const std::string& message, int32_t code) {
        editor.send(message);
        const Json result = editor.next("result");
        expectEqual(numberOf(result, "id"), 7.0);
        expectEqual(numberOf(result, "code"), double(code));
      };
      for (const char* bad : {"[]", "[60, 60, 100]", "[248]", "[144, 60]",
                              "[144, 128, 1]", "[144, 60, -1]", "[192, 1, 1]",
                              "[144, 60, 1, 1]", "[144, 0.5, 1]", "1"}) {
        refused(midi(7, "osc", bad), AUD_ERROR_INVALID_ARGUMENT);
      }
      refused(midi(7, "none", "[144, 60, 100]"), AUD_ERROR_NOT_FOUND);
    });
  });

  group("PlayedNote", [] {
    constexpr int64_t kBlock = 100;
    test("needs an end while it sounds", [=] {
      PlayedNote note;
      expectEqual(note.isOver(0), true);
      note.play(true, 0, kBlock);
      expectEqual(PlayedNote(note).endsNeeded(0, kBlock), 1);
      expectEqual(PlayedNote(note).endsNeeded(900, kBlock), 1);
      note.play(false, 0, kBlock);
      expectEqual(note.isOver(0), true);
      expectEqual(note.endsNeeded(0, kBlock), 0);
    });
    test("needs two when it was struck again a moment ago", [=] {
      PlayedNote note;
      note.play(true, 0, kBlock);
      note.play(true, 500, kBlock);
      expectEqual(PlayedNote(note).endsNeeded(599, kBlock), 2);
      expectEqual(PlayedNote(note).endsNeeded(600, kBlock), 1);
      // A note off in the same block may have come before it.
      note.play(false, 550, kBlock);
      expectEqual(PlayedNote(note).endsNeeded(550, kBlock), 2);
      note.play(false, 600, kBlock);
      expectEqual(note.isOver(600), true);
    });
    test("follows what was sent ahead", [=] {
      PlayedNote note;
      note.playAt(false, 800, 2, 0, kBlock);
      note.playAt(true, 500, 1, 0, kBlock);
      expectEqual(note.isOver(499), false);
      expectEqual(PlayedNote(note).endsNeeded(100, kBlock), 0);
      // The block that plays may have it.
      expectEqual(PlayedNote(note).endsNeeded(450, kBlock), 1);
      expectEqual(PlayedNote(note).endsNeeded(700, kBlock), 1);
      expectEqual(PlayedNote(note).endsNeeded(801, kBlock), 0);
      // Taken back, its end is open again.
      note.takeBack(2, 600, kBlock);
      expectEqual(PlayedNote(note).endsNeeded(900, kBlock), 1);
      note.takeBack(7, 600, kBlock);
      note.close(700);
      expectEqual(note.isOver(700), true);
    });
    test("counts as sounding when two events share a frame", [=] {
      PlayedNote note;
      note.playAt(true, 500, 1, 0, kBlock);
      note.playAt(false, 500, 1, 0, kBlock);
      expectEqual(PlayedNote(note).isOver(501), true);
      note.play(true, 0, kBlock);
      expectEqual(PlayedNote(note).isOver(501), false);
      // One that is late plays at once.
      note.playAt(false, 300, 1, 501, kBlock);
      expectEqual(note.isOver(501), true);
    });
    test("does not trust an end that may come before the note", [=] {
      PlayedNote note;
      note.playAt(false, 350, 1, 0, kBlock);
      note.playAt(false, 900, 1, 0, kBlock);
      note.play(true, 300, kBlock);
      expectEqual(PlayedNote(note).isOver(800), false);
      expectEqual(PlayedNote(note).isOver(901), true);
    });
  });

  group("the inputs of a node", [] {
    // An instance whose graph has the node `in` with eight inputs, and an
    // editor that plays it.
    struct Played : Opened {
      Played() {
        engine.run([this] {
          const AudHostApi* host = aud_graph_host_api(engine.graph());
          host->register_node_type(host->host, &kInputsNode);
        });
        editor = std::make_unique<Editor>(engine);
        editor->send(R"({"kind": "open"})");
        document = editor->next("document");
        editor->edit(1, R"({"op": "create",
                            "node": {"id": "in", "type": "aud.test.inputs"}})");
        editor->next("adopted", [this] { render(1); });
        heardAtInputs.clear();
        heardAtInputs.reserve(4096);
      }

      int64_t position() {
        settle();
        return aud_graph_sample_position(engine.graph());
      }

      // Waits until the engine has worked off what the editor sent.
      void settle() {
        engine.run([] {});
      }

      // A message with an id of 7; `more` are further fields.
      void send(const std::string& kind, const std::string& more) {
        editor->send(R"({"kind": ")" + kind + R"(", "id": 7)" + more + "}");
      }
      void play(int status, int key, const std::string& more = "") {
        send("midi", R"(, "node": "in", "bytes": [)" + std::to_string(status) +
                         ", " + std::to_string(key) + ", 100]" + more);
      }
      static std::string at(int64_t frame) {
        return R"(, "at": )" + std::to_string(frame);
      }
      static std::string port(int input) {
        return R"(, "port": )" + std::to_string(input);
      }

      // What arrives while blocks render.
      std::vector<Heard> hear(int blocks = 1) {
        settle();
        heardAtInputs.clear();
        render(blocks);
        return heardAtInputs;
      }

      void expectRefused(int32_t code) {
        const Json result = editor->next("result");
        expectEqual(numberOf(result, "id"), 7.0);
        expectEqual(numberOf(result, "code"), double(code));
      }

      std::unique_ptr<Editor> editor;
      Json document;
    };
    const auto on = [](uint32_t key) {
      return aud_ump_midi1_word(0, 0x90, key, 100);
    };
    const auto off = [](uint32_t key, uint32_t velocity = 100) {
      return aud_ump_midi1_word(0, 0x80, key, velocity);
    };
    using All = std::vector<Heard>;

    test("play at the time an editor names", [=] {
      Played played;
      const Json* plays = played.document.find("playsInputs");
      expectEqual(plays != nullptr && plays->boolean, true);
      const int64_t start = played.position();
      played.play(0x90, 60, played.port(3) + played.at(start + 700));
      played.play(0x90, 62, played.port(7) + played.at(start + 30));
      played.play(0x90, 64);
      // One that is late plays at once, before one without a time.
      played.play(0x90, 65, played.port(1) + played.at(start - 99));
      expectEqual(played.hear(3) == All({{start, 1, on(65)},
                                         {start, 0, on(64)},
                                         {start + 30, 7, on(62)},
                                         {start + 700, 3, on(60)}}),
                  true);
    });
    test("take back what waits", [=] {
      Played played;
      const int64_t start = played.position();
      const std::string soon = played.at(start + 100);
      const std::string late = played.at(start + 900);
      played.play(0x90, 60, soon + R"(, "event": 5)");
      played.play(0x90, 61, late + R"(, "event": 5)");
      played.play(0x90, 62, late + R"(, "event": 6)");
      played.play(0x90, 63, late);
      played.send("cancel", R"(, "event": 5)");
      expectEqual(played.hear(2).empty(), true);
      played.send("cancel", R"(, "node": "in", "event": 6)");
      expectEqual(played.hear(2) == All({{start + 900, 0, on(63)}}), true);
      played.play(0x90, 64, played.at(start + 4 * 256 + 300));
      played.send("cancel", R"(, "node": "in")");
      expectEqual(played.hear(4).empty(), true);
    });
    test("end what the editor held and sent ahead when it goes", [=] {
      Played played;
      const int64_t start = played.position();
      // Two inputs hold the same key; one has its note off ahead.
      played.play(0x90, 60, played.port(1));
      played.play(0x90, 60, played.port(2) + played.at(start + 10));
      played.play(0x80, 60, played.port(2) + played.at(start + 5000));
      // A note that has ended, in time or at once.
      played.play(0x90, 61, played.port(1) + played.at(start + 20));
      played.play(0x80, 61, played.port(1) + played.at(start + 40));
      played.play(0x90, 62, played.port(1));
      played.play(0x80, 62, played.port(1));
      // One that would sound and end later.
      played.play(0x90, 63, played.port(3) + played.at(start + 4000));
      played.play(0x80, 63, played.port(3) + played.at(start + 4100));
      expectEqual(played.hear(1).size(), size_t{6});
      played.editor.reset();
      const All ended = played.hear(1);
      const int64_t end = start + 256;
      // The note that never sounded needs none.
      expectEqual(ended == All({{end, 1, off(60, 64)},
                                {end, 2, off(60, 64)}}),
                  true);
      expectEqual(played.hear(30).empty(), true);
    });
    test("end a note that began in the block the editor goes in", [=] {
      Played played;
      played.play(0x90, 62, played.port(1));
      played.hear(1);
      const int64_t start = played.position();
      played.play(0x90, 60, played.port(1) + played.at(start + 100));
      played.play(0x90, 61, played.port(1));
      // A key that sounds already is struck again.
      played.play(0x90, 62, played.port(1));
      played.editor.reset();
      // The first note off ends the note as it was, the second one the note as
      // it began again. That of 60 is one too many: the block may have been at
      // work already.
      expectEqual(played.hear(3) == All({{start, 1, off(62, 64)},
                                         {start, 1, on(61)},
                                         {start, 1, on(62)},
                                         {start, 1, off(60, 64)},
                                         {start, 1, off(61, 64)},
                                         {start, 1, off(62, 64)}}),
                  true);
    });
    test("end a note again that was taken back or began anew", [=] {
      Played played;
      const int64_t start = played.position();
      played.play(0x90, 60);
      played.play(0x80, 60, played.at(start + 900) + R"(, "event": 9)");
      played.send("cancel", R"(, "event": 9)");
      played.play(0x90, 61);
      played.play(0x80, 61, played.at(start + 20));
      played.play(0x90, 61, played.at(start + 20));
      // A note off before the last note on ends the one before.
      played.play(0x90, 62);
      played.play(0x90, 62, played.at(start + 200));
      played.play(0x80, 62, played.at(start + 100));
      played.hear(1);
      played.editor.reset();
      const int64_t end = start + 256;
      expectEqual(played.hear(8) == All({{end, 0, off(60, 64)},
                                         {end, 0, off(61, 64)},
                                         {end, 0, off(62, 64)}}),
                  true);
    });
    test("leave to others what is theirs", [=] {
      Played played;
      Editor other(played.engine);
      const auto playOther = [&](const std::string& more) {
        other.send(R"({"kind": "midi", "id": 1, "node": "in")" + more + "}");
      };
      const int64_t start = played.position();
      // The other editor holds a note and has sent its end ahead, under an id
      // this one uses as well.
      playOther(R"(, "bytes": [144, 60, 100])");
      playOther(R"(, "bytes": [128, 60, 100], "event": 5, "at": )" +
                std::to_string(start + 1500));
      played.play(0x90, 61, played.at(start + 1000) + R"(, "event": 5)");
      // The same key, but only ahead.
      played.play(0x90, 60, played.at(start + 5000));
      played.play(0xB0, 64, played.at(start + 1200));
      expectEqual(played.hear(1).size(), size_t{1});
      played.send("cancel", R"(, "event": 99)");
      played.editor.reset();
      expectEqual(played.hear(30) == All({{start + 1500, 0, off(60)}}), true);
    });
    test("close one by one", [=] {
      Played played;
      const int64_t start = played.position();
      played.play(0x90, 60, played.port(1));
      played.play(0x90, 60, played.port(3));
      played.play(0x90, 62, played.port(3) + played.at(start + 600));
      played.hear(1);
      played.send("closeNotes", R"(, "node": "in", "port": 3)");
      expectEqual(played.hear(2) == All({{start + 256, 3, off(60, 64)},
                                         {start + 600, 3, on(62)}}),
                  true);
      // The first input goes on until the editor does.
      played.send("closeNotes", R"(, "node": "in", "port": 3)");
      played.hear(1);
      played.editor.reset();
      expectEqual(played.hear(2) == All({{start + 4 * 256, 1, off(60, 64)}}),
                  true);
    });
    test("end a note that begins with the block of its closing", [=] {
      Played played;
      const int64_t start = played.position();
      played.play(0x90, 60, played.at(start + 256));
      played.hear(1);
      played.send("closeNotes", R"(, "node": "in")");
      expectEqual(played.hear(1) == All({{start + 256, 0, on(60)}}), true);
      played.editor.reset();
      expectEqual(played.hear(2) == All({{start + 512, 0, off(60, 64)}}), true);
    });
    test("forget what is past", [=] {
      Played played;
      const int64_t start = played.position();
      for (int i = 0; i < 600; ++i) {
        const std::string id = R"(, "event": )" + std::to_string(i + 1);
        played.play(0x90, i % 100, played.at(start + i) + id);
        played.play(0x80, i % 100, played.at(start + i + 1) + id);
      }
      expectEqual(played.hear(4).size(), size_t{1200});
      played.editor.reset();
      expectEqual(played.hear(4).empty(), true);
    });
    test("are refused when a node has none like it", [=] {
      Played played;
      for (const char* bad :
           {R"(, "port": 8)", R"(, "port": -1)", R"(, "port": "1")",
            R"(, "at": 0.5)", R"(, "event": -1)", R"(, "event": 16777216)"}) {
        played.play(0x90, 60, bad);
        played.expectRefused(AUD_ERROR_INVALID_ARGUMENT);
      }
      played.play(0x90, 60, played.at(int64_t{1} << 40));
      played.expectRefused(AUD_ERROR_LOOKAHEAD);
      for (const char* bad : {"", R"(, "event": 0)", R"(, "node": 5)",
                              R"(, "node": "in", "event": "5")"}) {
        played.send("cancel", bad);
        played.expectRefused(AUD_ERROR_INVALID_ARGUMENT);
      }
      played.send("cancel", R"(, "node": "none")");
      played.expectRefused(AUD_ERROR_NOT_FOUND);
      for (const char* bad : {"", R"(, "node": "in", "port": 8)",
                              R"(, "node": "in", "port": 0.5)"}) {
        played.send("closeNotes", bad);
        played.expectRefused(AUD_ERROR_INVALID_ARGUMENT);
      }
      played.send("closeNotes", R"(, "node": "none")");
      played.expectRefused(AUD_ERROR_NOT_FOUND);
      expectEqual(played.hear(2).empty(), true);
    });
  });

  return aud_plugin_test::finish();
}
