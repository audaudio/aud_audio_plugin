// @license
// Copyright (c) Audanika. All Rights Reserved.
//
// Use of this source code is governed by terms that can be
// found in the LICENSE file in the root of this package.

// The recorder of aud_audio_file in the graph of an instance: an editor adds
// it, and it writes what the host sends into the plugin.

#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "aud_plugin_engine.hpp"
#include "aud_plugin_graph.hpp"
#include "aud_plugin_harness.hpp"

using namespace aud_plugin;
using aud::Json;
using aud_plugin_test::expectEqual;
using aud_plugin_test::expectNear;
using aud_plugin_test::group;
using aud_plugin_test::test;

namespace {

constexpr uint32_t kFrames = 256;
constexpr float kLevel = 0.25f;

const char* const kDocument =
    R"({"schema": 1, "inputChannels": [2], "outputChannels": [2]})";

// An instance whose host sends a constant level, and its editor.
struct Instance {
  Instance()
      : session(engine, [this](Json message) {
          std::lock_guard<std::mutex> lock(mutex);
          heard.push_back(std::move(message));
        }) {
    std::string error;
    if (!engine.open(kDocument, "", 48000, kFrames, &error, 1) ||
        !engine.setActive(true)) {
      aud_plugin_test::fail("open: " + error, __FILE__, __LINE__);
    }
  }

  void send(const std::string& text) {
    Json message;
    std::string error;
    if (!aud::parseJson(text.data(), text.size(), &message, &error)) {
      aud_plugin_test::fail(error + ": " + text, __FILE__, __LINE__);
    }
    session.receive(std::move(message));
  }

  void tell(const std::string& address, const std::string& arguments) {
    send(R"({"kind": "message", "id": 9, "node": "take", "message": {"address": ")" +
         address + R"(", "arguments": [)" + arguments + "]}}");
  }

  void render(int blocks) {
    std::vector<float> in(kFrames, kLevel), left(kFrames), right(kFrames);
    const float* inputs[] = {in.data(), in.data()};
    float* outputs[] = {left.data(), right.data()};
    for (int i = 0; i < blocks; ++i) {
      EngineBlock block;
      block.inputs = inputs;
      block.outputs = outputs;
      block.channels = 2;
      block.frames = kFrames;
      engine.render(block);
    }
  }

  // The arguments of the next message of a node with `address`, while the host
  // renders; none after two seconds.
  std::vector<double> next(const std::string& address) {
    for (int i = 0; i < 1000; ++i) {
      render(1);
      {
        std::lock_guard<std::mutex> lock(mutex);
        for (const Json& message : heard) {
          const Json* content = message.find("message");
          if (content == nullptr || !content->isObject() ||
              content->find("address")->string != address) {
            continue;
          }
          std::vector<double> numbers;
          for (const Json& argument : content->find("arguments")->array) {
            numbers.push_back(argument.object.front().second.number);
          }
          return numbers;
        }
      }
      std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    aud_plugin_test::fail("no " + address + " arrived", __FILE__, __LINE__);
    return {};
  }

  std::mutex mutex;
  std::vector<Json> heard;
  Engine engine;
  GraphSession session;
};

}  // namespace

int main() {
  group("the recorder", [] {
    test("writes what the host sends", [] {
      const std::filesystem::path folder =
          std::filesystem::temp_directory_path() / "aud_plugin_recorder";
      std::filesystem::create_directories(folder);
      const std::filesystem::path file = folder / "take.flac";
      std::filesystem::remove(file);

      Instance instance;
      instance.send(R"({"kind": "open"})");
      instance.send(R"({"kind": "edit", "id": 1, "edits": [
          {"op": "create", "node": {"id": "take", "type": "aud.file.recorder",
           "inputChannels": [2, 1, 1, 1, 1, 1, 1, 1]}},
          {"op": "connect", "from": "graph", "to": "take"}]})");
      instance.render(4);
      instance.send(R"({"kind": "edit", "id": 2, "edits": [
          {"op": "string", "node": "take", "key": "files", "value": ")" +
                    file.generic_string() + R"("}]})");
      const int64_t start = instance.engine.samplePosition() + 1000;
      instance.tell("/record", R"({"h": )" + std::to_string(start) +
                                   R"(}, {"h": 0}, {"h": 0})");
      instance.tell("/stop", R"({"h": )" + std::to_string(start + 4800) + "}");

      const std::vector<double> finished = instance.next("/finished");
      expectEqual(finished.size(), size_t(4));
      expectNear(finished[0], double(start), 0);
      expectNear(finished[1], 4800, 0);
      expectNear(finished[2], 0, 0);
      expectNear(instance.next("/bus0")[0], kLevel, 1e-6);
      std::ifstream stream(file, std::ios::binary);
      char begin[5] = {};
      stream.read(begin, 4);
      expectEqual(std::string(begin), std::string("fLaC"));
      stream.close();
      std::filesystem::remove_all(folder);
    });
  });

  group("an instance with an input", [] {
    test("restores a project from before it had one", [] {
      Instance instance;
      std::string error;
      const std::string older = R"({"schema": 1, "outputChannels": [2],
          "nodes": [{"id": "osc", "type": "aud.graph.oscillator"}],
          "connections": [{"from": "osc", "to": "graph"}]})";
      expectEqual(instance.engine.restoreGraph(older, &error), true);
      expectEqual(error, std::string());
      const std::string now = instance.engine.editedGraph();
      expectEqual(now.find("osc") != std::string::npos, true);
      expectEqual(instance.engine.restoreGraph(now, &error), true);
    });
  });

  return aud_plugin_test::finish();
}
