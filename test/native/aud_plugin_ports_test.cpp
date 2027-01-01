// @license
// Copyright (c) Audanika. All Rights Reserved.
//
// Use of this source code is governed by terms that can be
// found in the LICENSE file in the root of this package.

// The names of the MIDI outputs of an instance.

#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>

#include "aud_plugin_harness.hpp"
#include "aud_plugin_ports.hpp"

using aud_plugin::Ports;
using aud_plugin_test::expectEqual;
using aud_plugin_test::group;
using aud_plugin_test::test;

int main() {
  group("the names of the outputs", [] {
    test("are Port 01 to Port N until an editor names them", [] {
      const Ports ports(3);
      expectEqual(ports.count(), 3u);
      expectEqual(ports.name(1), std::string("Port 01"));
      expectEqual(ports.name(3), std::string("Port 03"));
      expectEqual(ports.name(0), std::string());
      expectEqual(ports.name(4), std::string());
      expectEqual(ports.saved().empty(), true);
    });

    test("have as many digits as the number of outputs, at least two", [] {
      expectEqual(Ports(9).name(9), std::string("Port 09"));
      expectEqual(Ports(64).name(9), std::string("Port 09"));
      expectEqual(Ports(64).name(64), std::string("Port 64"));
      expectEqual(Ports(99).name(1), std::string("Port 01"));
      expectEqual(Ports(99).name(99), std::string("Port 99"));
      expectEqual(Ports(100).name(1), std::string("Port 001"));
      expectEqual(Ports(100).name(99), std::string("Port 099"));
      expectEqual(Ports(100).name(100), std::string("Port 100"));
      expectEqual(Ports(255).name(10), std::string("Port 010"));
      expectEqual(Ports(255).name(255), std::string("Port 255"));
    });

    test("are in the order of the outputs when a host sorts them", [] {
      for (const uint32_t count : {9u, 64u, 99u, 100u, 255u}) {
        const std::vector<std::string> names = Ports(count).names();
        expectEqual(std::is_sorted(names.begin(), names.end()), true);
      }
    });

    test("are set all at once and say whether one changed", [] {
      Ports ports(2);
      bool changed = false;
      std::string error;
      expectEqual(ports.set({"Bass", "Drums"}, &changed, &error), true);
      expectEqual(changed, true);
      expectEqual(ports.name(2), std::string("Drums"));
      expectEqual(ports.set({"Bass", "Drums"}, &changed, &error), true);
      expectEqual(changed, false);
      expectEqual(ports.saved(), std::vector<std::string>({"Bass", "Drums"}));
    });

    test("refuse a list of another length", [] {
      Ports ports(2);
      bool changed = true;
      std::string error;
      expectEqual(ports.set({"Bass"}, &changed, &error), false);
      expectEqual(changed, false);
      expectEqual(error, std::string("portNames has 1 names for 2 outputs"));
      expectEqual(ports.name(1), std::string("Port 01"));
    });

    test("turn an empty name into the default", [] {
      Ports ports(2);
      bool changed = false;
      ports.set({"", "Keys"}, &changed, nullptr);
      expectEqual(ports.name(1), std::string("Port 01"));
      ports.set({"Port 01", "Port 02"}, &changed, nullptr);
      expectEqual(changed, true);
      expectEqual(ports.saved().empty(), true);
    });

    test("are cut to 127 code units of UTF-16 at a character", [] {
      expectEqual(Ports::clip(std::string(200, 'a')).size(), size_t{127});
      // An umlaut is one unit and two bytes.
      std::string umlauts;
      for (int i = 0; i < 130; ++i) umlauts += "\xC3\xA4";
      expectEqual(Ports::clip(umlauts).size(), size_t{254});
      // A character beyond the basic plane is two units: the last that would
      // pass 127 stays out whole.
      std::string emoji = std::string(126, 'a') + "\xF0\x9F\x8E\xB9";
      expectEqual(Ports::clip(emoji), std::string(126, 'a'));
      emoji = std::string(125, 'a') + "\xF0\x9F\x8E\xB9";
      expectEqual(Ports::clip(emoji).size(), size_t{129});
      // A byte that is no UTF-8 ends a name.
      expectEqual(Ports::clip("Bass\xFFTail"), std::string("Bass"));
      expectEqual(Ports::clip("Bass\xC3"), std::string("Bass"));
    });

    test("of a state are taken as far as they go", [] {
      Ports ports(3);
      expectEqual(ports.restore({"Bass"}), true);
      expectEqual(ports.name(1), std::string("Bass"));
      expectEqual(ports.name(2), std::string("Port 02"));
      expectEqual(ports.restore({"A", "B", "C", "D"}), true);
      expectEqual(ports.name(3), std::string("C"));
      expectEqual(ports.restore({}), true);
      expectEqual(ports.saved().empty(), true);
      expectEqual(ports.restore({}), false);
    });

    test("that are defaults are empty in a state", [] {
      Ports ports(3);
      ports.set({"Bass", "", "Port 03"}, nullptr, nullptr);
      expectEqual(ports.saved(), std::vector<std::string>({"Bass", "", ""}));
      Ports back(3);
      expectEqual(back.restore(ports.saved()), true);
      expectEqual(back.names(), ports.names());
      // An instance with more outputs gives them its own defaults.
      Ports more(100);
      more.restore(ports.saved());
      expectEqual(more.name(1), std::string("Bass"));
      expectEqual(more.name(2), std::string("Port 002"));
    });

    test("of a state that holds them stay as they are", [] {
      Ports ports(3);
      expectEqual(ports.restore({"Bass", "Port 2", "Port 3"}), true);
      expectEqual(ports.name(2), std::string("Port 2"));
      expectEqual(ports.saved(),
                  std::vector<std::string>({"Bass", "Port 2", "Port 3"}));
    });

    test("of an instance without outputs are none", [] {
      Ports ports;
      expectEqual(ports.count(), 0u);
      bool changed = true;
      expectEqual(ports.set({}, &changed, nullptr), true);
      expectEqual(changed, false);
      expectEqual(ports.restore({"Bass"}), false);
    });
  });
  return aud_plugin_test::finish();
}
