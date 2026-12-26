// @license
// Copyright (c) Audanika. All Rights Reserved.
//
// Use of this source code is governed by terms that can be
// found in the LICENSE file in the root of this package.

// The recorder of aud_audio_file and a sampler of aud_dsp_sampler in the graph
// of an instance: an editor adds them, records what the host sends into the
// plugin and plays the sampler alone.

#include <algorithm>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <functional>
#include <memory>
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
      : session(std::make_unique<GraphSession>(engine, [this](Json message) {
          std::lock_guard<std::mutex> lock(mutex);
          heard.push_back(std::move(message));
        })) {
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
    session->receive(std::move(message));
  }

  void tell(const std::string& address, const std::string& arguments) {
    send(R"({"kind": "message", "id": 9, "node": "take", "message": {"address": ")" +
         address + R"(", "arguments": [)" + arguments + "]}}");
  }

  // Returns the level of the last block.
  float render(int blocks) {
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
    float peak = 0;
    for (const float sample : left) peak = std::max(peak, std::fabs(sample));
    return peak;
  }

  // Renders until the output is loud, or silent; false after two seconds.
  bool until(bool loud, const std::function<void()>& meanwhile = nullptr) {
    for (int i = 0; i < 1000; ++i) {
      if (meanwhile) meanwhile();
      if ((render(1) > 0.001f) == loud) return true;
      std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    return false;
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
  std::unique_ptr<GraphSession> session;
};

}  // namespace

int main() {
  group("a sampler", [] {
    test("is played alone, until its note ends or the editor goes", [] {
      Instance instance;
      const auto play = [&](const std::string& bytes) {
        instance.send(R"({"kind": "midi", "id": 3, "node": "sampler", "bytes": )" +
                      bytes + "}");
      };
      instance.send(R"({"kind": "open"})");
      instance.send(R"({"kind": "edit", "id": 1, "edits": [
          {"op": "create", "node": {"id": "sampler", "type": "aud.sampler.sfz"}},
          {"op": "connect", "from": "sampler", "to": "graph"}]})");
      instance.send(R"({"kind": "edit", "id": 2, "edits": [
          {"op": "string", "node": "sampler", "key": "sfz_text", "value":
           "<region> sample=*sine loop_mode=loop_continuous ampeg_release=0.001"}
          ]})");
      // The instrument loads beside.
      expectEqual(instance.until(true, [&] {
        play("[128, 60, 0]");
        play("[144, 60, 100]");
      }), true);
      play("[128, 60, 0]");
      expectEqual(instance.until(false), true);
      play("[144, 60, 100]");
      expectEqual(instance.until(true), true);
      instance.render(50);
      expectEqual(instance.render(1) > 0.001f, true);
      instance.session.reset();
      expectEqual(instance.until(false), true);
    });
  });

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
