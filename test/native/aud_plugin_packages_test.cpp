// @license
// Copyright (c) Audanika. All Rights Reserved.
//
// Use of this source code is governed by terms that can be
// found in the LICENSE file in the root of this package.

// The node packages of a build (aud_plugin_packages.hpp): every recipe of
// scripts/plugin-build.js, compiled and linked into this executable the way
// a shell links them. A source a recipe misses leaves a symbol undefined,
// and the test does not link; that is what it is for.

#include "aud_plugin_packages.hpp"

#include <string>

#include "aud_plugin_harness.hpp"

using namespace aud_plugin;
using aud_plugin_test::expectEqual;
using aud_plugin_test::group;
using aud_plugin_test::test;

namespace {

// A graph without packages, destroyed with the test.
struct Graph {
  Graph() {
    const uint32_t channels[] = {2};
    AudGraphConfig config{};
    config.struct_size = sizeof(AudGraphConfig);
    config.sample_rate = 48000;
    config.max_frames = 256;
    config.num_output_buses = 1;
    config.output_channels = channels;
    graph = aud_graph_create(&config);
  }
  ~Graph() { aud_graph_destroy(graph); }

  AudGraph* graph = nullptr;
};

}  // namespace

int main() {
  group("registerPackages(graph, error)", [] {
    test("adds the nodes of every package with a recipe", [] {
      Graph graph;
      std::string error;
      expectEqual(registerPackages(graph.graph, &error), true);
      expectEqual(error, "");
      for (const char* type : {"aud.sampler.sfz", "aud.effects.chorus",
                               "aud.effects.freeverb", "aud.script.modulator",
                               "aud.file.recorder"}) {
        const bool found =
            aud_graph_node_type_by_id(graph.graph, type) != nullptr;
        expectEqual(std::string(type) + (found ? "" : " is missing"), type);
      }
    });
  });

  return aud_plugin_test::finish();
}
