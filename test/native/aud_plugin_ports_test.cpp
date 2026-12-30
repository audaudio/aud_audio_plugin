// @license
// Copyright (c) Audanika. All Rights Reserved.
//
// Use of this source code is governed by terms that can be
// found in the LICENSE file in the root of this package.

// The names of the further MIDI outputs (aud_plugin_ports.hpp).

#include "aud_plugin_ports.hpp"

#include "aud_plugin_harness.hpp"

using namespace aud_plugin;
using aud_plugin_test::expectEqual;
using aud_plugin_test::group;
using aud_plugin_test::test;

namespace {

using Names = std::vector<std::string>;

Names all(const Ports& ports) {
  Names names;
  for (uint32_t port = 1; port <= ports.count(); ++port) {
    names.push_back(ports.name(port));
  }
  return names;
}

bool is(Ports::Change change, Ports::Change expected) { return change == expected; }

}  // namespace

int main() {
  group("Ports", [] {
    test("have a default name each", [] {
      expectEqual(all(Ports(3)), Names({"Port 1", "Port 2", "Port 3"}));
      expectEqual(Ports(0).count(), 0u);
      expectEqual(Ports(3).name(0), std::string());
      expectEqual(Ports(3).name(4), std::string());
      expectEqual(Ports(1000).count(), 255u);
    });
  });

  group("rename", [] {
    test("tells whether a name is another one", [] {
      Ports ports(2);
      expectEqual(is(ports.rename({"Strings", "Bass"}), Ports::Change::renamed), true);
      expectEqual(all(ports), Names({"Strings", "Bass"}));
      expectEqual(is(ports.rename({"Strings", "Bass"}), Ports::Change::none), true);
      expectEqual(is(ports.rename({"Strings", ""}), Ports::Change::renamed), true);
      expectEqual(all(ports), Names({"Strings", "Port 2"}));
      // The default written out is the default.
      expectEqual(is(ports.rename({"Strings", "Port 2"}), Ports::Change::none), true);
    });
    test("refuses a list of another length", [] {
      Ports ports(2);
      ports.rename({"a", "b"});
      expectEqual(is(ports.rename({"c"}), Ports::Change::refused), true);
      expectEqual(is(ports.rename({"c", "d", "e"}), Ports::Change::refused), true);
      expectEqual(all(ports), Names({"a", "b"}));
      expectEqual(is(Ports(0).rename({}), Ports::Change::none), true);
    });
    test("cuts a name between two characters", [] {
      const std::string letters(126, 'x');
      Ports ports(4);
      ports.rename({letters + "yz", letters + "\xC3\xA4z",
                    // Two code units, of which only one would fit.
                    letters + "\xF0\x9F\x8E\xB9", "\xE2\x82\xAC\xFF"});
      expectEqual(all(ports), Names({letters + "y", letters + "\xC3\xA4", letters,
                                     "\xE2\x82\xAC\xFF"}));
    });
  });

  group("saved", [] {
    test("is empty while every name is a default", [] {
      Ports ports(2);
      expectEqual(ports.saved(), Names());
      ports.rename({"", "Port 2"});
      expectEqual(ports.saved(), Names());
      ports.rename({"", "Bass"});
      expectEqual(ports.saved(), Names({"", "Bass"}));
    });
    test("goes back with restore", [] {
      Ports ports(3);
      ports.rename({"Strings", "", "Bass"});
      Ports other(3);
      expectEqual(other.restore(ports.saved()), true);
      expectEqual(all(other), Names({"Strings", "Port 2", "Bass"}));
      expectEqual(other.restore(ports.saved()), false);
      // A state without names has the defaults.
      expectEqual(other.restore({}), true);
      expectEqual(all(other), all(Ports(3)));
    });
    test("goes as far as an instance has outputs", [] {
      Ports fewer(1);
      expectEqual(fewer.restore({"a", "b", "c"}), true);
      expectEqual(all(fewer), Names({"a"}));
      Ports more(3);
      more.rename({"x", "y", "z"});
      expectEqual(more.restore({"a"}), true);
      expectEqual(all(more), Names({"a", "Port 2", "Port 3"}));
    });
  });

  return aud_plugin_test::finish();
}
