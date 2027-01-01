// @license
// Copyright (c) Audanika. All Rights Reserved.
//
// Use of this source code is governed by terms that can be
// found in the LICENSE file in the root of this package.

#include "aud_plugin_ports.hpp"

#include <algorithm>

namespace aud_plugin {

namespace {

// The length of the UTF-8 sequence that starts with `lead`, 0 for no lead
// byte.
size_t sequenceLength(unsigned char lead) {
  if (lead < 0x80) return 1;
  if ((lead & 0xE0) == 0xC0) return 2;
  if ((lead & 0xF0) == 0xE0) return 3;
  if ((lead & 0xF8) == 0xF0) return 4;
  return 0;
}

}  // namespace

// #############################################################################
Ports::Ports(uint32_t count) : count_(count) {
  names_.reserve(count);
  for (uint32_t port = 1; port <= count; ++port) {
    names_.push_back(defaultName(port));
  }
}

std::string Ports::name(uint32_t port) const {
  std::lock_guard<std::mutex> lock(mutex_);
  return port >= 1 && port <= count_ ? names_[port - 1] : std::string();
}

std::vector<std::string> Ports::names() const {
  std::lock_guard<std::mutex> lock(mutex_);
  return names_;
}

bool Ports::set(const std::vector<std::string>& names, bool* changed,
                std::string* error) {
  if (names.size() != count_) {
    if (error != nullptr) {
      *error = "portNames has " + std::to_string(names.size()) +
               " names for " + std::to_string(count_) + " outputs";
    }
    if (changed != nullptr) *changed = false;
    return false;
  }
  const bool differs = apply(names);
  if (changed != nullptr) *changed = differs;
  return true;
}

bool Ports::restore(const std::vector<std::string>& names) {
  std::vector<std::string> all(names.begin(),
                               names.begin() + std::min<size_t>(names.size(), count_));
  all.resize(count_);
  return apply(all);
}

std::vector<std::string> Ports::saved() const {
  std::vector<std::string> all = names();
  bool isNamed = false;
  for (uint32_t port = 1; port <= count_; ++port) {
    std::string& name = all[port - 1];
    if (name == defaultName(port)) {
      name.clear();
    } else {
      isNamed = true;
    }
  }
  return isNamed ? all : std::vector<std::string>();
}

std::string Ports::defaultName(uint32_t port) const {
  const std::string number = std::to_string(port);
  const size_t digits = std::max<size_t>(2, std::to_string(count_).size());
  const size_t zeros = digits - std::min(digits, number.size());
  return "Port " + std::string(zeros, '0') + number;
}

std::string Ports::clip(const std::string& name) {
  size_t units = 0;
  size_t at = 0;
  while (at < name.size()) {
    const size_t length = sequenceLength(static_cast<unsigned char>(name[at]));
    if (length == 0 || at + length > name.size()) break;
    bool valid = true;
    for (size_t i = 1; i < length; ++i) {
      if ((static_cast<unsigned char>(name[at + i]) & 0xC0) != 0x80) valid = false;
    }
    if (!valid) break;
    // A character beyond the basic plane is a pair of UTF-16.
    const size_t needs = length == 4 ? 2 : 1;
    if (units + needs > kMaxUtf16) break;
    units += needs;
    at += length;
  }
  return name.substr(0, at);
}

bool Ports::apply(const std::vector<std::string>& names) {
  std::lock_guard<std::mutex> lock(mutex_);
  bool differs = false;
  for (uint32_t port = 1; port <= count_; ++port) {
    std::string name = clip(names[port - 1]);
    if (name.empty()) name = defaultName(port);
    if (name != names_[port - 1]) {
      names_[port - 1] = std::move(name);
      differs = true;
    }
  }
  return differs;
}

}  // namespace aud_plugin
