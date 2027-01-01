// @license
// Copyright (c) Audanika. All Rights Reserved.
//
// Use of this source code is governed by terms that can be
// found in the LICENSE file in the root of this package.

#include "aud_plugin_graph.hpp"

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstring>
#include <iterator>
#include <limits>
#include <string>
#include <utility>
#include <vector>

#include "aud_ump.h"

#include "aud_plugin_bundle.hpp"

namespace aud_plugin {

using aud::Json;

namespace {

Json graphMessageOf(const char* kind) {
  Json message = Json::ofObject();
  message.set("type", Json::ofString("graph"));
  message.set("kind", Json::ofString(kind));
  return message;
}

// A text the host writes into a buffer of the caller, parsed.
template <class Call>
bool jsonFrom(Call call, Json* out) {
  size_t size = 0;
  call(nullptr, 0, &size);
  std::string text(size + 1, '\0');
  if (call(&text[0], text.size(), &size) != AUD_OK) return false;
  return aud::parseJson(text.data(), size, out, nullptr);
}

// The arguments of a message in the memory they need while it is sent.
struct Arguments {
  std::vector<AudMessageArg> args;
  std::vector<std::vector<uint8_t>> blobs;

  // Reads the JSON form of AudOscTypeTags; false for what no node takes.
  bool read(const Json& list) {
    args.reserve(list.array.size());
    blobs.reserve(list.array.size());
    for (const Json& json : list.array) {
      AudMessageArg arg{};
      arg.struct_size = sizeof(AudMessageArg);
      if (!readOne(json, &arg)) return false;
      args.push_back(arg);
    }
    return true;
  }

 private:
  bool readOne(const Json& json, AudMessageArg* arg) {
    if (json.isBool()) {
      arg->type = json.boolean ? AUD_ARG_TRUE : AUD_ARG_FALSE;
      return true;
    }
    if (json.isNull()) {
      arg->type = AUD_ARG_NIL;
      return true;
    }
    if (!json.isObject() || json.object.size() != 1) return false;
    const std::string& tag = json.object[0].first;
    const Json& value = json.object[0].second;
    if ((tag == "i" || tag == "h") && value.isInteger()) {
      const int64_t number = value.integer();
      const bool fits = number >= std::numeric_limits<int32_t>::min() &&
                        number <= std::numeric_limits<int32_t>::max();
      arg->type = tag == "i" && fits ? AUD_ARG_INT32 : AUD_ARG_INT64;
      if (arg->type == AUD_ARG_INT32) {
        arg->value.i = static_cast<int32_t>(number);
      } else {
        arg->value.h = number;
      }
      return true;
    }
    if (tag == "f" && value.isNumber()) {
      arg->type = AUD_ARG_FLOAT;
      arg->value.f = static_cast<float>(value.number);
      return true;
    }
    if (tag == "s" && value.isString()) {
      arg->type = AUD_ARG_STRING;
      arg->value.s = value.string.c_str();
      return true;
    }
    if (tag == "b" && value.isString()) {
      blobs.emplace_back();
      if (!aud::base64Decode(value.string, &blobs.back())) return false;
      arg->type = AUD_ARG_BLOB;
      arg->size = static_cast<uint32_t>(blobs.back().size());
      arg->value.b = blobs.back().data();
      return true;
    }
    if (tag == "I") {
      arg->type = AUD_ARG_IMPULSE;
      return true;
    }
    return false;
  }
};

// Reads the record of a message a node sent (AudGraphMessage).
class RecordReader {
 public:
  explicit RecordReader(const AudGraphMessage& message) : message_(message) {}

  std::string text() {
    std::string value;
    while (at_ < message_.size && message_.data[at_] != 0) {
      value.push_back(static_cast<char>(message_.data[at_++]));
    }
    ++at_;
    return value;
  }

  // An argument in the JSON form of AudOscTypeTags.
  Json argument() {
    const uint8_t tag = at_ < message_.size ? message_.data[at_++] : 'N';
    switch (tag) {
      case 'i':
        return tagged("i", Json::ofNumber(number<int32_t>()));
      case 'h':
        return tagged("h", Json::ofNumber(static_cast<double>(number<int64_t>())));
      case 'f':
        return tagged("f", Json::ofNumber(number<float>()));
      case 'd':
        return tagged("f", Json::ofNumber(number<double>()));
      case 's':
        return tagged("s", Json::ofString(text()));
      case 'b': {
        const uint32_t size = number<uint32_t>();
        const uint32_t left = at_ < message_.size ? message_.size - at_ : 0;
        const uint32_t bytes = size < left ? size : left;
        const Json blob =
            Json::ofString(aud::base64Encode(message_.data + at_, bytes));
        at_ += bytes;
        return tagged("b", blob);
      }
      case 'T':
        return Json::ofBool(true);
      case 'F':
        return Json::ofBool(false);
      case 'I':
        return tagged("I", Json::ofBool(true));
      default:
        return Json::ofNull();
    }
  }

 private:
  static Json tagged(const char* tag, Json value) {
    Json json = Json::ofObject();
    json.set(tag, std::move(value));
    return json;
  }

  // The platforms of the shells are little endian, as the record is.
  template <class T>
  T number() {
    T value{};
    if (at_ + sizeof(T) <= message_.size) {
      std::memcpy(&value, message_.data + at_, sizeof(T));
    }
    at_ += sizeof(T);
    return value;
  }

  const AudGraphMessage& message_;
  uint32_t at_ = 0;
};

// The cancel ids of a graph are shared by all who play it. Each session has a
// range of its own for the MIDI of its editor, so that it takes back what it sent
// ahead and nothing of others: the top bit, the number of the session and the id
// the editor gave, 0 for none.
constexpr uint32_t kSessionIds = 0x80000000u;
constexpr uint32_t kSessionShift = 24;
constexpr uint32_t kSessions = 0x7F;
constexpr uint32_t kEditorIds = 0xFFFFFF;

uint32_t nextFirstId() {
  static std::atomic<uint32_t> sessions{0};
  return kSessionIds | (sessions.fetch_add(1) & kSessions) << kSessionShift;
}

// The notes a session keeps before it looks for those that are over.
constexpr size_t kKept = 256;

// How often the editor hears of a count of the MIDI, or of the audio inputs, at
// most.
constexpr int64_t kStatusPeriodNs = 100'000'000;

// Whether an entry of a message is missing or a whole number in a range.
bool fits(const Json* value, int64_t lowest, int64_t highest) {
  return value == nullptr || (value->isInteger() && value->integer() >= lowest &&
                              value->integer() <= highest);
}

uint32_t numberOr(const Json* value, uint32_t fallback) {
  return value == nullptr ? fallback : static_cast<uint32_t>(value->integer());
}

}  // namespace

// #############################################################################
Json audioInputsOn(uint32_t on) {
  Json list = Json::ofArray();
  for (uint32_t b = 0; b < 32; ++b) {
    if ((on >> b & 1) != 0) list.push(Json::ofNumber(b + 1));
  }
  return list;
}

// #############################################################################
GraphSession::GraphSession(Engine& engine, Sender send)
    : engine_(engine),
      send_(std::move(send)),
      keptAtMost_(kKept),
      firstId_(nextFirstId()) {
  engine_.run([this] { engine_.addListener(this); });
}

// .............................................................................
GraphSession::~GraphSession() {
  // Behind every message that was received before.
  engine_.run([this] {
    endNotes();
    removeTemporary();
    engine_.removeListener(this);
  });
}

// .............................................................................
void GraphSession::receive(Json message) {
  engine_.post([this, message = std::move(message)] { handle(message); });
}

// .............................................................................
bool GraphSession::awaitsAdoption() const { return revision_ > adopted_; }

// .............................................................................
void GraphSession::graphAdopted(uint32_t revision) {
  if (!opened_ || revision <= adopted_) return;
  adopted_ = revision;
  Json message = graphMessageOf("adopted");
  message.set("revision", Json::ofNumber(revision));
  send_(std::move(message));
}

// .............................................................................
void GraphSession::graphMessage(const AudGraphMessage& record) {
  if (!opened_) return;
  const char* node = aud_host_node_id(engine_.host(), record.node);
  if (node == nullptr) return;
  RecordReader reader(record);
  Json content = Json::ofObject();
  content.set("address", Json::ofString(reader.text()));
  Json arguments = Json::ofArray();
  for (uint32_t i = 0; i < record.num_args; ++i) {
    arguments.push(reader.argument());
  }
  content.set("arguments", std::move(arguments));
  Json message = graphMessageOf("message");
  message.set("node", Json::ofString(node));
  message.set("message", std::move(content));
  message.set("samplePosition",
              Json::ofNumber(static_cast<double>(record.sample_position)));
  send_(std::move(message));
}

// .............................................................................
void GraphSession::graphChanged() {
  if (opened_) sendDocument(false);
}

// .............................................................................
void GraphSession::setHearsTransport(bool hears) {
  engine_.post([this, hears] {
    hearsTransport_ = hears;
    transport_ = TransportFilter();
  });
}

// .............................................................................
void GraphSession::transportSeen(const TransportState& state) {
  if (!hearsTransport_ || !transport_.passes(state)) return;
  Json message = Json::ofObject();
  message.set("type", Json::ofString("transport"));
  message.set("tempo", Json::ofNumber(state.tempo));
  message.set("beat", Json::ofNumber(state.beat));
  message.set("plays", Json::ofBool(state.plays));
  message.set("samplePosition",
              Json::ofNumber(static_cast<double>(state.samplePosition)));
  message.set("sampleRate", Json::ofNumber(state.sampleRate));
  message.set("timeNs", Json::ofNumber(static_cast<double>(state.timeNs)));
  send_(std::move(message));
}

// .............................................................................
void GraphSession::watchMidi(const EditorMidi* midi) {
  engine_.post([this, midi] {
    midi_ = midi;
    counted_ = midi_ != nullptr
                   ? MidiCounts{midi_->refused(), midi_->late(), engine_.remoteLost()}
                   : MidiCounts{};
  });
}

// .............................................................................
void GraphSession::watchInputs(const std::atomic<uint32_t>* on) {
  engine_.post([this, on] {
    inputsOn_ = on;
    toldInputs_.reset();
  });
}

// .............................................................................
void GraphSession::periodPassed(int64_t nowNs) {
  tellInputs(nowNs);
  tellMidiCounts(nowNs);
}

// Each with a time of its own: neither waits for the other.
void GraphSession::tellInputs(int64_t nowNs) {
  if (inputsOn_ == nullptr) return;
  if (toldInputs_ && nowNs - toldInputsNs_ < kStatusPeriodNs) return;
  const uint32_t on = inputsOn_->load(std::memory_order_relaxed);
  if (toldInputs_ == on) return;
  toldInputs_ = on;
  toldInputsNs_ = nowNs;
  Json message = Json::ofObject();
  message.set("type", Json::ofString("audioInputs"));
  message.set("on", audioInputsOn(on));
  send_(std::move(message));
}

void GraphSession::tellMidiCounts(int64_t nowNs) {
  constexpr int64_t kLogPeriodNs = 1'000'000'000;
  if (midi_ == nullptr || nowNs - countedNs_ < kStatusPeriodNs) return;
  const MidiCounts counts{midi_->refused(), midi_->late(), engine_.remoteLost()};
  if (counts == counted_) return;
  countedNs_ = nowNs;
  if (nowNs - loggedNs_ >= kLogPeriodNs) {
    loggedNs_ = nowNs;
    logInfo("The editor's MIDI since the start: " + std::to_string(counts.refused) +
            " refused, " + std::to_string(counts.late) + " late; " +
            std::to_string(counts.remoteLost) + " of the second input lost");
  }
  counted_ = counts;
  Json message = Json::ofObject();
  message.set("type", Json::ofString("midiStatus"));
  message.set("refused", Json::ofNumber(static_cast<double>(counts.refused)));
  message.set("late", Json::ofNumber(static_cast<double>(counts.late)));
  message.set("remoteLost", Json::ofNumber(static_cast<double>(counts.remoteLost)));
  send_(std::move(message));
}

// .............................................................................
void GraphSession::remoteMidi(const std::vector<RemoteEvent>& events) {
  if (midi_ == nullptr) return;
  Json list = Json::ofArray();
  for (const RemoteEvent& event : events) {
    Json bytes = Json::ofArray();
    for (uint8_t i = 0; i < event.size && i < 3; ++i) bytes.push(Json::ofNumber(event.bytes[i]));
    Json entry = Json::ofObject();
    entry.set("bytes", std::move(bytes));
    entry.set("at", Json::ofNumber(static_cast<double>(event.at)));
    list.push(std::move(entry));
  }
  Json message = Json::ofObject();
  message.set("type", Json::ofString("remoteMidi"));
  message.set("events", std::move(list));
  send_(std::move(message));
}

void GraphSession::handle(const Json& message) {
  const Json* kind = message.find("kind");
  if (kind == nullptr || !kind->isString() || engine_.host() == nullptr) return;
  if (kind->string == "open") {
    opened_ = true;
    if (!sendDocument(true)) {
      refuse(message, AUD_ERROR_STATE, aud_host_last_error(engine_.host()));
    }
  } else if (kind->string == "edit") {
    edit(message);
  } else if (kind->string == "message") {
    sendToNode(message);
  } else if (kind->string == "midi") {
    playNode(message);
  } else if (kind->string == "cancel") {
    cancel(message);
  } else if (kind->string == "closeNotes") {
    closeNotes(message);
  }
}

bool GraphSession::sendDocument(bool withTypes) {
  AudHost* host = engine_.host();
  Json message = graphMessageOf("document");
  Json document;
  if (!jsonFrom(
          [host](char* buffer, size_t capacity, size_t* size) {
            return aud_host_describe(host, buffer, capacity, size);
          },
          &document)) {
    logError(std::string("The graph has no document: ") +
             aud_host_last_error(host));
    return false;
  }
  engine_.addParked(&document);
  adopted_ = aud_graph_revision(engine_.graph());
  message.set("revision", Json::ofNumber(adopted_));
  message.set("document", std::move(document));
  Json temporary = Json::ofArray();
  const int32_t count = aud_host_num_nodes(host);
  for (int32_t i = 0; i < count; ++i) {
    const int32_t node = aud_host_node_at(host, static_cast<uint32_t>(i));
    if (aud_host_is_temporary(host, node) == 1) {
      temporary.push(Json::ofString(aud_host_node_id(host, node)));
    }
  }
  message.set("temporary", std::move(temporary));
  message.set("playsInputs", Json::ofBool(true));
  Json types;
  if (withTypes &&
      jsonFrom(
          [host](char* buffer, size_t capacity, size_t* size) {
            return aud_host_node_types(host, buffer, capacity, size);
          },
          &types)) {
    message.set("types", std::move(types));
  }
  send_(std::move(message));
  return true;
}

void GraphSession::edit(const Json& message) {
  const Json* edits = message.find("edits");
  if (edits == nullptr) {
    refuse(message, AUD_ERROR_INVALID_ARGUMENT, "an edit needs edits");
    return;
  }
  const GraphEdit result = engine_.editGraph(*edits, this);
  if (result.code != AUD_OK && result.revision == 0) {
    refuse(message, result.code, result.message);
    return;
  }
  keepTemporary(*edits);
  Json answer = graphMessageOf("result");
  if (const Json* id = message.find("id")) answer.set("id", *id);
  answer.set("revision", Json::ofNumber(result.revision));
  if (result.code != AUD_OK) {
    answer.set("code", Json::ofNumber(result.code));
    answer.set("message", Json::ofString(result.message));
    Json refused = Json::ofArray();
    for (const uint32_t place : result.refused) {
      refused.push(Json::ofNumber(place));
    }
    answer.set("refused", std::move(refused));
  }
  revision_ = result.revision;
  send_(std::move(answer));
}

void GraphSession::sendToNode(const Json& message) {
  const Json* node = message.find("node");
  const Json* content = message.find("message");
  const Json* address = content == nullptr ? nullptr : content->find("address");
  const Json* arguments =
      content == nullptr ? nullptr : content->find("arguments");
  const Json* at = message.find("at");
  const Json* event = message.find("event");
  Arguments args;
  if (node == nullptr || !node->isString() || address == nullptr ||
      !address->isString() || (at != nullptr && !at->isInteger()) ||
      (event != nullptr && (!event->isInteger() || event->integer() < 0 ||
                            event->integer() > UINT32_MAX)) ||
      (arguments != nullptr &&
       (!arguments->isArray() || !args.read(*arguments)))) {
    refuse(message, AUD_ERROR_INVALID_ARGUMENT, "not a message for a node");
    return;
  }
  const int32_t handle = aud_host_node(engine_.host(), node->string.c_str());
  if (handle < 0) {
    refuse(message, handle, "unknown node " + node->string);
    return;
  }
  AudMessage native{};
  native.struct_size = sizeof(AudMessage);
  native.path = address->string.c_str();
  native.num_args = static_cast<uint32_t>(args.args.size());
  native.args = args.args.data();
  AudTimestamp time{};
  time.struct_size = sizeof(AudTimestamp);
  time.domain = AUD_TIME_SAMPLE;
  if (at != nullptr) time.value = std::max<int64_t>(0, at->integer());
  const int32_t result = aud_graph_send_message(
      engine_.graph(), handle, &native, at == nullptr ? nullptr : &time,
      event == nullptr ? 0 : static_cast<uint32_t>(event->integer()));
  if (result < AUD_OK) {
    refuse(message, result,
           "node " + node->string + " refused " + address->string);
  }
}

void GraphSession::playNode(const Json& message) {
  const Json* node = message.find("node");
  const Json* bytes = message.find("bytes");
  uint32_t midi[3] = {0, 0, 0};
  bool ok = node != nullptr && node->isString() && bytes != nullptr &&
            bytes->isArray() && !bytes->array.empty() &&
            bytes->array.size() <= 3;
  for (size_t i = 0; ok && i < bytes->array.size(); ++i) {
    const Json& byte = bytes->array[i];
    const int64_t lowest = i == 0 ? 0x80 : 0;
    const int64_t highest = i == 0 ? 0xEF : 0x7F;
    ok = byte.isInteger() && byte.integer() >= lowest &&
         byte.integer() <= highest;
    if (ok) midi[i] = static_cast<uint32_t>(byte.integer());
  }
  const uint32_t status = midi[0] & 0xF0;
  const Json* port = message.find("port");
  const Json* at = message.find("at");
  const Json* id = message.find("event");
  // Program change and channel pressure have one data byte.
  if (!ok || bytes->array.size() != (status == 0xC0 || status == 0xD0 ? 2 : 3) ||
      !fits(port, 0, UINT32_MAX) || (at != nullptr && !at->isInteger()) ||
      !fits(id, 0, kEditorIds)) {
    refuse(message, AUD_ERROR_INVALID_ARGUMENT, "not MIDI for a node");
    return;
  }
  const int32_t handle = aud_host_node(engine_.host(), node->string.c_str());
  if (handle < 0) {
    refuse(message, handle, "unknown node " + node->string);
    return;
  }
  const uint32_t input = numberOr(port, 0);
  const uint32_t word = aud_ump_midi1_word(0, midi[0], midi[1], midi[2]);
  const AudEvent event = aud_event_ump(&word, 1, 0, input);
  AudTimestamp time{};
  time.struct_size = sizeof(AudTimestamp);
  time.domain = AUD_TIME_SAMPLE;
  if (at != nullptr) time.value = std::max<int64_t>(0, at->integer());
  const uint32_t cancelId = at == nullptr ? 0 : firstId_ | numberOr(id, 0);
  // Read before the event is sent: it lands there at the earliest.
  const int64_t now = position();
  const int32_t result =
      aud_graph_send_event(engine_.graph(), handle, &event,
                           at == nullptr ? nullptr : &time, cancelId);
  if (result < AUD_OK) {
    refuse(message, result, "node " + node->string + " refused MIDI");
    return;
  }
  const bool isOn = aud_ump_is_note_on(word, 0) != 0;
  if (!isOn && !aud_ump_is_note_off(word, 0)) return;
  const int64_t block = longestBlock();
  const auto played =
      played_.try_emplace(Key{handle, input, midi[0] & 0x0F, midi[1]}).first;
  if (at == nullptr) {
    played->second.play(isOn, now, block);
  } else {
    played->second.playAt(isOn, time.value, cancelId, now, block);
  }
  if (played->second.isOver(now)) played_.erase(played);
  if (played_.size() > keptAtMost_) forgetPast(now);
}

// Takes back what waits.
void GraphSession::cancel(const Json& message) {
  const Json* node = message.find("node");
  const Json* id = message.find("event");
  if ((node != nullptr && !node->isString()) || !fits(id, 0, kEditorIds) ||
      (node == nullptr && numberOr(id, 0) == 0)) {
    refuse(message, AUD_ERROR_INVALID_ARGUMENT, "a cancellation names no event");
    return;
  }
  int32_t handle = AUD_GRAPH_NODE;
  if (node != nullptr) {
    handle = aud_host_node(engine_.host(), node->string.c_str());
    if (handle < 0) {
      refuse(message, handle, "unknown node " + node->string);
      return;
    }
  }
  AudGraph* graph = engine_.graph();
  const uint32_t event = numberOr(id, 0);
  int32_t result = aud_graph_cancel_ids(
      graph, handle, firstId_ | event,
      event == 0 ? firstId_ | kEditorIds : firstId_ | event);
  // The messages of the editor wait under the id it gave them.
  if (result == AUD_OK && event != 0) {
    result = aud_graph_cancel(graph, handle, event);
  }
  if (result < AUD_OK) {
    refuse(message, result, "the cancellation was refused");
    return;
  }
  // Read behind the cancellation: what is past by now may have sounded.
  const int64_t now = position();
  for (auto& [key, note] : played_) {
    if (node != nullptr && std::get<0>(key) != handle) continue;
    note.takeBack(event == 0 ? 0 : firstId_ | event, now, longestBlock());
  }
}

// Ends what sounds at an input.
void GraphSession::closeNotes(const Json& message) {
  const Json* node = message.find("node");
  const Json* port = message.find("port");
  if (node == nullptr || !node->isString() || !fits(port, 0, UINT32_MAX)) {
    refuse(message, AUD_ERROR_INVALID_ARGUMENT, "no input of a node");
    return;
  }
  const int32_t handle = aud_host_node(engine_.host(), node->string.c_str());
  if (handle < 0) {
    refuse(message, handle, "unknown node " + node->string);
    return;
  }
  const uint32_t input = numberOr(port, 0);
  const int64_t now = position();
  const int32_t result =
      aud_graph_close_notes(engine_.graph(), handle, input);
  if (result < AUD_OK) {
    refuse(message, result, "node " + node->string + " closed no input");
    return;
  }
  for (auto& [key, note] : played_) {
    if (std::get<0>(key) == handle && std::get<1>(key) == input) note.close(now);
  }
}

// Ends what the editor holds, e.g. because it is gone, and takes back the MIDI it
// sent ahead. Only its own notes end: others may play the same input. A node that
// was removed needs nothing: the graph has ended its notes.
void GraphSession::endNotes() {
  AudGraph* graph = engine_.graph();
  if (graph != nullptr) {
    aud_graph_cancel_ids(graph, AUD_GRAPH_NODE, firstId_, firstId_ | kEditorIds);
    const int64_t now = position();
    for (auto& [key, note] : played_) {
      const auto& [node, port, channel, pitch] = key;
      const uint32_t word = aud_ump_midi1_word(0, 0x80 | channel, pitch, 64);
      const AudEvent event = aud_event_ump(&word, 1, 0, port);
      for (int i = note.endsNeeded(now, longestBlock()); i > 0; --i) {
        aud_graph_send_event(graph, node, &event, nullptr, 0);
      }
    }
  }
  played_.clear();
}

// Forgets the notes that are over.
void GraphSession::forgetPast(int64_t now) {
  for (auto it = played_.begin(); it != played_.end();) {
    it = it->second.isOver(now) ? played_.erase(it) : std::next(it);
  }
  keptAtMost_ = std::max(kKept, 2 * played_.size());
}

// Where the block begins that renders next, or the one that renders now.
int64_t GraphSession::position() const {
  return aud_graph_sample_position(engine_.graph());
}

int64_t GraphSession::longestBlock() const {
  return aud_graph_max_frames(engine_.graph());
}

// Remembers the temporary nodes the edits have created.
void GraphSession::keepTemporary(const Json& edits) {
  AudHost* host = engine_.host();
  for (const Json& edit : edits.array) {
    if (edit.find("op")->string != "create") continue;
    const int32_t node =
        aud_host_node(host, edit.find("node")->find("id")->string.c_str());
    if (aud_host_is_temporary(host, node) == 1) temporary_.insert(node);
  }
}

// Removes the temporary nodes of the editor. One that was removed, or that went
// with its document, has no id any more.
void GraphSession::removeTemporary() {
  Json edits = Json::ofArray();
  for (const int32_t node : temporary_) {
    const char* id = aud_host_node_id(engine_.host(), node);
    if (id == nullptr) continue;
    Json edit = Json::ofObject();
    edit.set("op", Json::ofString("remove"));
    edit.set("node", Json::ofString(id));
    edits.push(std::move(edit));
  }
  temporary_.clear();
  if (edits.array.empty()) return;
  const GraphEdit result = engine_.editGraph(edits, this);
  if (result.code != AUD_OK) {
    logError("The nodes of the editor stay: " + result.message);
  }
}

void GraphSession::refuse(const Json& message, int32_t code,
                          const std::string& text) {
  Json answer = graphMessageOf("result");
  if (const Json* id = message.find("id")) answer.set("id", *id);
  answer.set("code", Json::ofNumber(code));
  answer.set("message", Json::ofString(text));
  send_(std::move(answer));
}

}  // namespace aud_plugin
