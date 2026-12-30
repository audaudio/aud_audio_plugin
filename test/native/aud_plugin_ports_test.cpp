// @license
// Copyright (c) Audanika. All Rights Reserved.
//
// Use of this source code is governed by terms that can be
// found in the LICENSE file in the root of this package.

// The names of the MIDI outputs of an instance.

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
    test("are Port 1 to Port N until an editor names them", [] {
      const Ports ports(3);
      expectEqual(ports.count(), 3u);
      expectEqual(ports.name(1), std::string("Port 1"));
      expectEqual(ports.name(3), std::string("Port 3"));
      expectEqual(ports.name(0), std::string());
      expectEqual(ports.name(4), std::string());
      expectEqual(ports.saved().empty(), true);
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
      expectEqual(ports.name(1), std::string("Port 1"));
    });

    test("turn an empty name into the default", [] {
      Ports ports(2);
      bool changed = false;
      ports.set({"", "Keys"}, &changed, nullptr);
      expectEqual(ports.name(1), std::string("Port 1"));
      ports.set({"Port 1", "Port 2"}, &changed, nullptr);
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
      expectEqual(ports.name(2), std::string("Port 2"));
      expectEqual(ports.restore({"A", "B", "C", "D"}), true);
      expectEqual(ports.name(3), std::string("C"));
      expectEqual(ports.restore({}), true);
      expectEqual(ports.saved().empty(), true);
      expectEqual(ports.restore({}), false);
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
