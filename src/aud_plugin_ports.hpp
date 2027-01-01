// @license
// Copyright (c) Audanika. All Rights Reserved.
//
// Use of this source code is governed by terms that can be
// found in the LICENSE file in the root of this package.

// The names of the MIDI outputs of an instance behind the first one: output 1
// to output N, as the configuration counts them (Settings::midiPorts). An
// editor names them, a state keeps them. A name is UTF-8, cut to what a host
// takes, 127 code units of UTF-16, at a character; one that is empty or was
// never set is "Port 01" (defaultName).

#ifndef AUD_PLUGIN_PORTS_HPP
#define AUD_PLUGIN_PORTS_HPP

#include <cstddef>
#include <cstdint>
#include <mutex>
#include <string>
#include <vector>

namespace aud_plugin {

// #############################################################################
// The names of the outputs. Any thread; the calls are short.
class Ports {
 public:
  // ...........................................................................
  // The most code units of UTF-16 a name keeps.
  static constexpr size_t kMaxUtf16 = 127;

  // ...........................................................................
  // `count` outputs with their default names.
  explicit Ports(uint32_t count = 0);

  // ...........................................................................
  // The number of outputs.
  uint32_t count() const { return count_; }

  // ...........................................................................
  // The name of `port`, from 1 to count(); empty beyond.
  std::string name(uint32_t port) const;

  // ...........................................................................
  // All names, the first is output 1.
  std::vector<std::string> names() const;

  // ...........................................................................
  // An editor names all outputs. False with `error` when the list has another
  // length than count(); `changed` says whether a name differs now.
  bool set(const std::vector<std::string>& names, bool* changed,
           std::string* error);

  // ...........................................................................
  // The names of a state, taken as far as they go; the others keep their
  // default. True when a name differs now.
  bool restore(const std::vector<std::string>& names);

  // ...........................................................................
  // The names for a state: none while every name is its default, so an
  // instance nobody named writes no list. In a list, an output with its
  // default name is an empty text: a state never holds a default name, and
  // restore() gives the one of then.
  std::vector<std::string> saved() const;

  // ...........................................................................
  // "Port 01": the number has as many digits as count(), at least two, so
  // that a host which sorts the names keeps the order of the outputs.
  std::string defaultName(uint32_t port) const;

  // ...........................................................................
  // `name` cut to kMaxUtf16 code units of UTF-16 at a character; a byte that
  // is no UTF-8 ends it there.
  static std::string clip(const std::string& name);

 private:
  // Writes `names`, cut and defaulted; true when one differs from before.
  bool apply(const std::vector<std::string>& names);

  uint32_t count_ = 0;
  mutable std::mutex mutex_;
  std::vector<std::string> names_;
};

}  // namespace aud_plugin

#endif  // AUD_PLUGIN_PORTS_HPP
