// @license
// Copyright (c) Audanika. All Rights Reserved.
//
// Use of this source code is governed by terms that can be
// found in the LICENSE file in the root of this package.

// The recorder of aud_audio_file and a sampler of aud_dsp_sampler in the graph
// of an instance: an editor adds them, records what the host sends into the
// plugin and plays the sampler alone. The project of the host never has them.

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

// An instance whose host sends a constant level into each of its inputs, half as
// much into one as into the one before it, and its editor.
struct Instance {
  explicit Instance(uint32_t count = 1)
      : numInputs(count), session(std::make_unique<GraphSession>(engine, [this](Json message) {
          std::lock_guard<std::mutex> lock(mutex);
          heard.push_back(std::move(message));
        })) {
    std::string error;
    if (!engine.open(kDocument, "", 48000, kFrames, &error, count) ||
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
    std::vector<std::vector<float>> in;
    for (uint32_t b = 0; b < numInputs; ++b) in.emplace_back(kFrames, levelOf(b));
    std::vector<const float*> inputs;
    for (const auto& channel : in) inputs.insert(inputs.end(), 2, channel.data());
    std::vector<float> left(kFrames), right(kFrames);
    float* outputs[] = {left.data(), right.data()};
    for (int i = 0; i < blocks; ++i) {
      EngineBlock block;
      block.inputs = inputs.data();
      block.numInputs = numInputs;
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

  // The level at the input `b`, from 0.
  static float levelOf(uint32_t b) { return std::ldexp(kLevel, -static_cast<int>(b)); }

  const uint32_t numInputs;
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

  group("the recorder", [] {
    test("writes several inputs in one take, a file each", [] {
      const std::filesystem::path folder =
          std::filesystem::temp_directory_path() / "aud_plugin_recorder_inputs";
      std::filesystem::remove_all(folder);
      std::filesystem::create_directories(folder);
      const uint32_t inputs[] = {2, 4, 15};  // 3, 5 and 16
      const auto fileOf = [&](uint32_t bus) {
        return folder / (std::to_string(inputs[bus] + 1) + ".flac");
      };
      std::string files;
      std::string connections;
      for (uint32_t bus = 0; bus < 3; ++bus) {
        files += (bus == 0 ? "" : "\\n") + fileOf(bus).generic_string();
        connections += R"(, {"op": "connect", "from": "graph", "fromBus": )" +
                       std::to_string(inputs[bus]) + R"(, "to": "take", "toBus": )" +
                       std::to_string(bus) + "}";
      }
      {
        Instance instance(16);
        instance.send(R"({"kind": "open"})");
        instance.send(R"({"kind": "edit", "id": 1, "edits": [
            {"op": "create", "node": {"id": "take", "type": "aud.file.recorder",
             "inputChannels": [2, 2, 2, 1, 1, 1, 1, 1]}})" + connections + "]}");
        instance.render(4);
        instance.send(R"({"kind": "edit", "id": 2, "edits": [
            {"op": "string", "node": "take", "key": "files", "value": ")" + files +
                      R"("}]})");
        const int64_t start = instance.engine.samplePosition() + 1000;
        instance.tell("/record", R"({"h": )" + std::to_string(start) +
                                     R"(}, {"h": 0}, {"h": 0})");
        instance.tell("/stop", R"({"h": )" + std::to_string(start + 4800) + "}");
        const std::vector<double> finished = instance.next("/finished");
        expectEqual(finished.size(), size_t(4));
        expectNear(finished[0], double(start), 0);
        expectNear(finished[1], 4800, 0);
        for (uint32_t bus = 0; bus < 3; ++bus) {
          expectNear(instance.next("/bus" + std::to_string(bus))[0],
                     Instance::levelOf(inputs[bus]), 1e-7);
          expectEqual(std::filesystem::exists(fileOf(bus)), true);
        }
      }
      std::filesystem::remove_all(folder);
    });
  });

  group("the recorder of an editor", [] {
    // A take that runs into a folder of its own.
    // The folder is removed after the instance has ended and let go of the
    // file: Windows removes no file that is open.
    struct Folder {
      Folder() : path(std::filesystem::temp_directory_path() / "aud_plugin_take") {
        std::filesystem::remove_all(path);
        std::filesystem::create_directories(path);
      }
      ~Folder() {
        std::error_code error;
        std::filesystem::remove_all(path, error);
      }
      std::filesystem::path path;
    };

    struct Take {
      Take() : folder(cleanup.path), file(folder / "take.flac") {
        instance.send(R"({"kind": "open"})");
      }

      // Five minutes, if nobody stops it.
      void start() {
        instance.send(R"({"kind": "edit", "id": 1, "edits": [
            {"op": "create", "temporary": true, "node": {"id": "take",
             "type": "aud.file.recorder",
             "inputChannels": [2, 1, 1, 1, 1, 1, 1, 1]}},
            {"op": "connect", "from": "graph", "to": "take"}]})");
        instance.render(4);
        instance.send(R"({"kind": "edit", "id": 2, "edits": [
            {"op": "string", "node": "take", "key": "files", "value": ")" +
                      file.generic_string() + R"("}]})");
        instance.tell("/record",
                      R"({"h": )" +
                          std::to_string(instance.engine.samplePosition()) +
                          R"(}, {"h": 14400000}, {"h": 0})");
        renderUntil([&] { return std::filesystem::exists(file); });
        expectEqual(std::filesystem::exists(file), true);
        expectEqual(frames(), int64_t{0});
      }

      // Gives up after a second.
      void renderUntil(const std::function<bool()>& isDone) {
        for (int i = 0; i < 500 && !isDone(); ++i) {
          instance.render(1);
          std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
      }

      bool isThere() {
        int32_t node = -1;
        instance.engine.run(
            [&] { node = aud_host_node(instance.engine.host(), "take"); });
        return node >= 0;
      }

      // How many frames the file says it has: none while it is written.
      int64_t frames() const {
        std::ifstream stream(file, std::ios::binary);
        unsigned char head[26] = {};
        if (!stream.read(reinterpret_cast<char*>(head), sizeof(head))) return 0;
        int64_t count = head[21] & 0x0F;
        for (int i = 22; i < 26; ++i) count = count << 8 | head[i];
        return count;
      }

      Folder cleanup;
      std::filesystem::path folder;
      std::filesystem::path file;
      Instance instance;
    };

    test("is not in a project that is saved during the take", [] {
      std::string saved;
      {
        Take take;
        take.instance.send(R"({"kind": "edit", "id": 3, "edits": [
            {"op": "create", "node": {"id": "osc",
             "type": "aud.graph.oscillator"}},
            {"op": "connect", "from": "osc", "to": "graph"}]})");
        take.start();
        saved = take.instance.engine.editedGraph();
        expectEqual(take.isThere(), true);
      }
      expectEqual(saved.find("\"osc\"") != std::string::npos, true);
      for (const char* part : {"\"take\"", "aud.file.recorder", "take.flac"}) {
        expectEqual(saved.find(part), std::string::npos);
      }
      // The folder is gone by now, as on another machine.
      Instance other;
      std::string error;
      expectEqual(other.engine.restoreGraph(saved, &error), true);
      expectEqual(error, std::string());
      expectEqual(other.render(16) > 0.1f, true);
    });

    test("ends its take when the editor goes", [] {
      Take take;
      take.start();
      take.instance.render(100);
      take.instance.session.reset();
      expectEqual(take.isThere(), false);
      // The file is complete as soon as the audio thread has let go of the node.
      take.renderUntil([&] { return take.frames() > 0; });
      const int64_t frames = take.frames();
      expectEqual(frames >= 100 * kFrames && frames < 14400000, true);
      take.instance.render(100);
      expectEqual(take.frames(), frames);
      expectEqual(take.instance.engine.editedGraph(), std::string());
    });

    test("leaves a project that was played with presets only what it is", [] {
      Take take;
      ShellPreset preset;
      preset.id = "empty";
      std::string error;
      expectEqual(take.instance.engine.applyPreset(preset, &error), true);
      take.start();
      expectEqual(take.instance.engine.editedGraph(), std::string());
      expectEqual(take.instance.engine.applyPreset(preset, &error), true);
      // The host restores that project while the take runs.
      expectEqual(take.instance.engine.restoreGraph("", &error, &preset), true);
      expectEqual(take.isThere(), true);
      expectEqual(take.instance.engine.editedGraph(), std::string());
      take.instance.session.reset();
      expectEqual(take.instance.engine.editedGraph(), std::string());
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
