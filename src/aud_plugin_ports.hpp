// @license
// Copyright (c) Audanika. All Rights Reserved.
//
// Use of this source code is governed by terms that can be
// found in the LICENSE file in the root of this package.

// The further MIDI outputs of an instance, behind "MIDI Out", and their names.
//
// An output is a number: 0 is "MIDI Out", 1 to count() are the further ones, in
// every plugin format. The configuration sets how many there are, as a host
// counts them once; only their names change while the plugin runs. The editor
// names them, the state keeps the names.

#ifndef AUD_PLUGIN_PORTS_HPP
#define AUD_PLUGIN_PORTS_HPP

#include <cstdint>
#include <string>
#include <vector>

namespace aud_plugin {

// #############################################################################
// The most further outputs a plugin may have: an output fits a byte.
constexpr uint32_t kMaxMidiPorts = 255;

// #############################################################################
// The longest name of an output, in code units of UTF-16.
constexpr size_t kMaxPortName = 127;

// #############################################################################
// The names of the outputs of one instance in UTF-8; see above. One thread at a
// time uses it.
class Ports {
 public:
  // ...........................................................................
  // Creates `count` outputs with their default names.
  explicit Ports(uint32_t count = 0);

  // ...........................................................................
  // The number of further outputs.
  uint32_t count() const { return static_cast<uint32_t>(names_.size()); }

  // ...........................................................................
  // The name of output `port`, from 1 to count().
  std::string name(uint32_t port) const;

  // ...........................................................................
  // What a list of names came to.
  enum class Change { refused, none, renamed };

  // ...........................................................................
  // Names all outputs, the first name is that of output 1. A list of another
  // length is refused. A name is cut to kMaxPortName; an output with an empty
  // one gets its default.
  Change rename(const std::vector<std::string>& names);

  // ...........................................................................
  // Names the outputs as a state has them, which another version of the plugin
  // may have written: a shorter list leaves the rest with their defaults, of a
  // longer one the rest is passed over. True when a name is another one.
  bool restore(const std::vector<std::string>& names);

  // ...........................................................................
  // The names for a state, empty for a default one; no names at all while every
  // output has its default.
  std::vector<std::string> saved() const;

 private:
  bool take(std::vector<std::string> names);

  // Empty for a default name.
  std::vector<std::string> names_;
};

}  // namespace aud_plugin

#endif  // AUD_PLUGIN_PORTS_HPP
