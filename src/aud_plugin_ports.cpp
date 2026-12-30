// @license
// Copyright (c) Audanika. All Rights Reserved.
//
// Use of this source code is governed by terms that can be
// found in the LICENSE file in the root of this package.

#include "aud_plugin_ports.hpp"

#include <algorithm>
#include <utility>

namespace aud_plugin {

namespace {

std::string defaultName(size_t port) { return "Port " + std::to_string(port); }

// `name` cut to kMaxPortName code units of UTF-16, between two characters.
std::string cut(const std::string& name) {
  size_t units = 0;
  size_t at = 0;
  while (at < name.size()) {
    const auto lead = static_cast<unsigned char>(name[at]);
    // A byte that starts nothing counts as a character of its own.
    const size_t length = lead >= 0xF0 ? 4 : lead >= 0xE0 ? 3 : lead >= 0xC0 ? 2 : 1;
    units += length == 4 ? 2 : 1;
    if (units > kMaxPortName) break;
    at += length;
  }
  return name.substr(0, std::min(at, name.size()));
}

}  // namespace

// #############################################################################
Ports::Ports(uint32_t count) : names_(std::min(count, kMaxMidiPorts)) {}

// .............................................................................
std::string Ports::name(uint32_t port) const {
  if (port == 0 || port > names_.size()) return {};
  const std::string& name = names_[port - 1];
  return name.empty() ? defaultName(port) : name;
}

// .............................................................................
Ports::Change Ports::rename(const std::vector<std::string>& names) {
  if (names.size() != names_.size()) return Change::refused;
  return take(names) ? Change::renamed : Change::none;
}

// .............................................................................
bool Ports::restore(const std::vector<std::string>& names) {
  std::vector<std::string> fitting = names;
  fitting.resize(names_.size());
  return take(std::move(fitting));
}

// .............................................................................
std::vector<std::string> Ports::saved() const {
  const bool isDefault =
      std::all_of(names_.begin(), names_.end(),
                  [](const std::string& name) { return name.empty(); });
  return isDefault ? std::vector<std::string>() : names_;
}

bool Ports::take(std::vector<std::string> names) {
  for (size_t i = 0; i < names.size(); ++i) {
    names[i] = cut(names[i]);
    if (names[i] == defaultName(i + 1)) names[i].clear();
  }
  if (names == names_) return false;
  names_ = std::move(names);
  return true;
}

}  // namespace aud_plugin
