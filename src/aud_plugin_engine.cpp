// @license
// Copyright (c) Audanika. All Rights Reserved.
//
// Use of this source code is governed by terms that can be
// found in the LICENSE file in the root of this package.

#include "aud_plugin_engine.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

#include "aud_clock.h"
#include "aud_json.hpp"

#include "aud_plugin_bundle.hpp"
#include "aud_plugin_packages.hpp"

namespace aud_plugin {

namespace {

// How often the control thread takes the graph's notifications.
constexpr int64_t kNotificationPeriodNs = 33'000'000;

// How long the control thread sleeps when nothing wakes it.
constexpr int64_t kIdleWaitNs = 10'000'000;

// How often it looks for the adoption of an edit, and for how long after the
// edit: without a block that renders nothing is adopted.
constexpr int64_t kAdoptionPeriodNs = 5'000'000;
constexpr int64_t kAdoptionWaitNs = 1'000'000'000;

// The longest document edits may make, in bytes: the message that carries it
// to an editor must fit a frame of 16 MB.
constexpr uint64_t kMaxDocumentBytes = 12 << 20;

// The memory an edit leaves free by default.
constexpr int64_t kMemoryReserve = 64 << 20;

// How long an offline block waits for the control thread at most.
constexpr int64_t kOfflineWaitNs = 100'000'000;

// How long an offline block waits for one pass of the control thread
// before it wakes the thread again.
constexpr int64_t kOfflinePassNs = 2'000'000;

// How often the control thread logs the diagnostics at most.
constexpr int64_t kDiagnosticsPeriodNs = 2'000'000'000;

// The ramp of a parameter change, in seconds: long enough that automation
// steps at block boundaries do not click, short enough to follow it.
constexpr double kRampSeconds = 0.005;

float clamp(const EngineParam& param, float value) {
  return std::min(param.max, std::max(param.min, value));
}


}  // namespace

// #############################################################################
std::string diagnosticName(int32_t code) {
  switch (code) {
    case AUD_ERROR_UNDERFLOW:
      return "stream underflow";
    case AUD_ERROR_OVERLOAD:
      return "overload";
    case AUD_ERROR_LATE:
      return "late events";
    case AUD_ERROR_QUEUE_FULL:
      return "queue full";
    case AUD_ERROR_CAPACITY:
      return "notes refused";
    case AUD_ERROR_RETIRED:
      return "events of a retired node";
    case AUD_ERROR_STATE:
      return "parked for state";
    case AUD_ERROR_UNSUPPORTED:
      return "unsupported";
    case AUD_GRAPH_ERROR_REALTIME_VIOLATION:
      return "realtime violation";
    default:
      return "code " + std::to_string(code);
  }
}

// #############################################################################
// Engine

// .............................................................................
Engine::Engine()
    : changes_(1024),
      availableMemory_(availableMemory),
      memoryReserve_(kMemoryReserve) {
  thread_ = std::thread([this] { loop(); });
}

// .............................................................................
Engine::~Engine() {
  // No realtime call is in flight: the caller waits for the last one.
  rtHost_.store(nullptr, std::memory_order_relaxed);
  run([this] {
    if (graph_ != nullptr) aud_graph_stop(graph_);
    if (host_ != nullptr) aud_host_destroy(host_);
    if (graph_ != nullptr) aud_graph_destroy(graph_);
    host_ = nullptr;
    graph_ = nullptr;
  });
  {
    std::lock_guard<std::mutex> lock(mutex_);
    stopping_ = true;
  }
  wake_.post();
  thread_.join();
}

// .............................................................................
bool Engine::open(const std::string& document, const std::string& baseDirectory,
                  double sampleRate, uint32_t maxFrames, std::string* error,
                  uint32_t inputs) {
  bool ok = false;
  run([&] {
    const std::vector<uint32_t> inputChannels(inputs, 2);
    const uint32_t outputChannels[] = {2};
    AudGraphConfig config{};
    config.struct_size = sizeof(AudGraphConfig);
    config.sample_rate = sampleRate;
    config.max_frames = maxFrames;
    config.num_input_buses = inputs;
    config.input_channels = inputChannels.data();
    config.num_output_buses = 1;
    config.output_channels = outputChannels;
    graph_ = aud_graph_create(&config);
    if (graph_ == nullptr) {
      if (error != nullptr) *error = "aud_graph_create failed";
      return;
    }
    if (!registerPackages(graph_, error)) return;
    AudHostOptions options{};
    options.struct_size = sizeof(AudHostOptions);
    options.base_directory = baseDirectory.empty() ? nullptr : baseDirectory.c_str();
    options.max_document_bytes = kMaxDocumentBytes;
    options.resolve_path = resolveAsset;
    options.resolve_user = this;
    host_ = aud_host_create(graph_, &options);
    if (host_ == nullptr) {
      if (error != nullptr) *error = "aud_host_create failed";
      return;
    }
    rampFrames_ = static_cast<uint32_t>(std::lround(sampleRate * kRampSeconds));
    sampleRate_.store(sampleRate, std::memory_order_relaxed);
    ok = loadOnControl(document, error);
    if (!ok) return;
    openedDocument_ = document;
    inputs_ = inputs;
    collectParams();
  });
  if (ok) rtHost_.store(host_, std::memory_order_release);
  return ok;
}

// .............................................................................
void Engine::setSharedFolder(std::string folder) {
  run([&] { sharedFolder_ = std::move(folder); });
}

// The path of an asset in the shared folder; null for one elsewhere.
const char* Engine::resolveAsset(void* engine, const char* path) {
  constexpr char kPrefix[] = "shared:";
  if (std::strncmp(path, kPrefix, sizeof(kPrefix) - 1) != 0) return nullptr;
  auto* self = static_cast<Engine*>(engine);
  self->sharedAsset_ = locate(path, {}, self->sharedFolder_);
  return self->sharedAsset_.empty() ? nullptr : self->sharedAsset_.c_str();
}

// .............................................................................
const EngineParam* Engine::param(uint32_t id) const {
  const auto it = std::lower_bound(
      params_.begin(), params_.end(), id,
      [](const EngineParam& p, uint32_t value) { return p.id < value; });
  return it != params_.end() && it->id == id ? &*it : nullptr;
}

// .............................................................................
bool Engine::prepare(double sampleRate, uint32_t maxFrames) {
  bool ok = false;
  run([&] {
    if (graph_ == nullptr) return;
    const bool running = aud_graph_state(graph_) == AUD_GRAPH_RUNNING;
    if (running) aud_graph_stop(graph_);
    ok = aud_graph_prepare(graph_, sampleRate, maxFrames) == AUD_OK;
    sampleRate_.store(sampleRate, std::memory_order_relaxed);
    rampFrames_ = static_cast<uint32_t>(std::lround(sampleRate * kRampSeconds));
    if (running) aud_graph_start(graph_);
  });
  return ok;
}

// .............................................................................
bool Engine::setActive(bool active) {
  bool ok = false;
  run([&] {
    if (graph_ == nullptr) return;
    const int32_t state = aud_graph_state(graph_);
    if (active) {
      ok = state == AUD_GRAPH_RUNNING || aud_graph_start(graph_) == AUD_OK;
    } else {
      ok = state != AUD_GRAPH_RUNNING || aud_graph_stop(graph_) == AUD_OK;
    }
  });
  return ok;
}

// .............................................................................
void Engine::setPresets(const std::vector<ShellPreset>* presets,
                        std::function<void(uint32_t)> applied) {
  run([&] {
    presets_ = presets;
    presetApplied_ = std::move(applied);
  });
}

// .............................................................................
bool Engine::applyPreset(const ShellPreset& preset, std::string* error) {
  bool ok = true;
  run([&] {
    if (host_ == nullptr) {
      ok = false;
      return;
    }
    for (const auto& [node, json] : preset.nodes) {
      if (aud_host_apply_preset(host_, node.c_str(), json.data(), json.size()) !=
          AUD_OK) {
        // The other nodes still take their part: a sound with one node
        // missing beats a mix of two presets.
        ok = false;
        if (error != nullptr) {
          *error = "preset " + preset.id + ", node " + node + ": " +
                   aud_host_last_error(host_);
        }
      }
    }
    tellListeners(nullptr);
  });
  return ok;
}

// .............................................................................
void Engine::requestPreset(uint32_t index) {
  requestedPreset_.store(static_cast<int32_t>(index), std::memory_order_relaxed);
  presetRequests_.fetch_add(1, std::memory_order_release);
  wake_.post();
}

// .............................................................................
float Engine::value(uint32_t id) {
  float result = 0;
  run([&] {
    drainParams();
    if (host_ != nullptr) aud_host_get_param(host_, id, &result);
    // A parked change is newer than what the host holds.
    for (const ParamChange& change : parked_) {
      if (change.id == id) result = change.plain;
    }
  });
  return result;
}

// .............................................................................
void Engine::setParam(uint32_t id, float plain) {
  run([&] {
    if (host_ == nullptr) return;
    drainParams();
    if (const EngineParam* p = param(id)) passOn(id, clamp(*p, plain));
  });
}

// .............................................................................
void Engine::pushParam(uint32_t id, float plain) {
  if (changes_.push({id, plain})) {
    pushed_.fetch_add(1, std::memory_order_release);
  } else {
    droppedParams_.fetch_add(1, std::memory_order_relaxed);
  }
  wake_.post();
}

// .............................................................................
void Engine::waitForParams() {
  const uint64_t target = pushed_.load(std::memory_order_acquire);
  const int64_t deadline = aud_clock_now_ns() + kOfflineWaitNs;
  while (taken_.load(std::memory_order_acquire) < target &&
         aud_clock_now_ns() < deadline) {
    wake_.post();
    drained_.waitFor(kOfflinePassNs);
  }
}

// .............................................................................
bool Engine::waitForPreset(uint32_t timeoutMs) {
  const uint64_t target = presetRequests_.load(std::memory_order_acquire);
  const int64_t deadline =
      aud_clock_now_ns() + static_cast<int64_t>(timeoutMs) * 1'000'000;
  while (presetsTaken_.load(std::memory_order_acquire) < target &&
         aud_clock_now_ns() < deadline) {
    wake_.post();
    drained_.waitFor(kOfflinePassNs);
  }
  const int64_t left = (deadline - aud_clock_now_ns()) / 1'000'000;
  int32_t result = AUD_PENDING;
  if (left > 0) {
    run([&] {
      if (host_ != nullptr) {
        result = aud_host_wait_loads(host_, static_cast<uint32_t>(left));
      }
    });
  }
  return result == AUD_OK &&
         presetsTaken_.load(std::memory_order_acquire) >= target;
}

// .............................................................................
int32_t Engine::latency() {
  int32_t result = 0;
  run([&] {
    if (host_ != nullptr) result = std::max(0, aud_host_latency(host_));
  });
  return result;
}

// .............................................................................
uint32_t Engine::tail() {
  uint32_t result = 0;
  run([&] {
    if (host_ != nullptr) result = aud_host_tail(host_);
  });
  return result;
}

// .............................................................................
void Engine::render(const EngineBlock& block) AUD_PLUGIN_NONBLOCKING {
  AudHost* host = rtHost_.load(std::memory_order_acquire);
  if (host == nullptr) {
    for (uint32_t c = 0; c < block.channels; ++c) {
      std::memset(block.outputs[c], 0, sizeof(float) * block.frames);
    }
    return;
  }
  AudAudioBus bus{sizeof(AudAudioBus), block.channels, block.outputs};
  AudRenderRequest request{};
  request.struct_size = sizeof(AudRenderRequest);
  request.frames = block.frames;
  request.num_output_buses = 1;
  request.outputs = &bus;
  // Without an input the graph renders silence into its input bus.
  AudAudioBus input{sizeof(AudAudioBus), 2, const_cast<float**>(block.inputs)};
  if (inputs_ > 0 && block.inputs != nullptr) {
    request.num_input_buses = 1;
    request.inputs = &input;
  }
  request.num_events = block.numEvents;
  request.events = block.events;
  request.transport = block.transport;
  AudHostRenderRequest hostRequest{};
  hostRequest.struct_size = sizeof(AudHostRenderRequest);
  hostRequest.flags = block.offline ? AUD_PROCESS_OFFLINE : 0;
  hostRequest.request = &request;
  aud_host_render(host, &hostRequest);
  position_.store(aud_graph_sample_position(aud_host_graph(host)),
                  std::memory_order_relaxed);
}

// .............................................................................
void Engine::publishTransport(const AudTransportSegment& segment,
                              bool plays) AUD_PLUGIN_NONBLOCKING {
  TransportState state;
  state.tempo = segment.tempo;
  state.beat = static_cast<double>(segment.beat) /
               static_cast<double>(AUD_BEAT_FACTOR);
  state.plays = plays;
  state.moving = (segment.flags & AUD_SEGMENT_PLAYING) != 0;
  state.samplePosition = samplePosition();
  state.sampleRate = sampleRate_.load(std::memory_order_relaxed);
  state.timeNs = aud_clock_now_ns();
  transport_.write(state);
}

// .............................................................................
void Engine::run(const std::function<void()>& task) {
  if (std::this_thread::get_id() == thread_.get_id()) {
    task();
    return;
  }
  std::unique_lock<std::mutex> lock(mutex_);
  tasks_.push_back(task);
  const uint64_t ticket = ++tasksQueued_;
  wake_.post();
  done_.wait(lock, [&] { return tasksDone_ >= ticket; });
}

// .............................................................................
void Engine::post(std::function<void()> task) {
  {
    std::lock_guard<std::mutex> lock(mutex_);
    tasks_.push_back(std::move(task));
    ++tasksQueued_;
  }
  wake_.post();
}

// .............................................................................
void Engine::setEditObserver(const std::vector<ShellParam>& hostParams,
                             EditObserver observer) {
  run([&] {
    hostParams_.clear();
    for (const ShellParam& param : hostParams) {
      hostParams_[param.id] = param.node;
    }
    observer_ = std::move(observer);
  });
}

// .............................................................................
void Engine::setMemoryGuard(std::function<int64_t()> available,
                            int64_t reserve) {
  run([&] {
    if (available != nullptr) availableMemory_ = std::move(available);
    memoryReserve_ = reserve;
  });
}

// .............................................................................
void Engine::addListener(EngineListener* listener) {
  listeners_.push_back(listener);
}

// .............................................................................
void Engine::removeListener(EngineListener* listener) {
  listeners_.erase(std::remove(listeners_.begin(), listeners_.end(), listener),
                   listeners_.end());
}

// .............................................................................
GraphEdit Engine::editGraph(const aud::Json& edits,
                            const EngineListener* origin) {
  GraphEdit result;
  if (host_ == nullptr) {
    result.code = AUD_ERROR_STATE;
    result.message = "no document is open";
    return result;
  }
  // The changes of the host that came before.
  drainParams();
  result.message = refusalOf(edits, &result.code);
  if (result.code != AUD_OK) return result;
  std::string text;
  aud::writeJson(edits, 0, &text);
  result.code =
      aud_host_edit(host_, text.data(), text.size(), &result.revision);
  if (result.code != AUD_OK) {
    result.message = aud_host_last_error(host_);
    if (result.revision == 0) return result;
    result.refused.resize(edits.array.size());
    const int32_t count = aud_host_refused_edits(
        host_, result.refused.data(),
        static_cast<uint32_t>(result.refused.size()));
    result.refused.resize(static_cast<size_t>(std::max(0, count)));
  }
  lastEditNs_ = aud_clock_now_ns();
  isEdited_ = isEdited_ || !edits.array.empty();
  for (size_t i = 0; i < edits.array.size(); ++i) {
    const aud::Json& edit = edits.array[i];
    if (edit.find("op")->string != "param" ||
        std::count(result.refused.begin(), result.refused.end(), i) > 0) {
      continue;
    }
    const uint32_t id =
        aud_host_param_id(edit.find("node")->string.c_str(),
                          edit.find("param")->string.c_str());
    if (hostParams_.count(id) == 0) continue;
    // A change of the host that waits is older.
    parked_.erase(std::remove_if(
                      parked_.begin(), parked_.end(),
                      [id](const ParamChange& p) { return p.id == id; }),
                  parked_.end());
    if (observer_.hostParamSet) {
      observer_.hostParamSet(
          id, static_cast<float>(edit.find("value")->number));
    }
  }
  if (!edits.array.empty()) {
    if (observer_.edited) observer_.edited();
    tellListeners(origin);
  }
  return result;
}

// .............................................................................
std::string Engine::editedGraph() {
  std::string document;
  run([&] {
    if (host_ == nullptr || !isEdited_) return;
    drainParams();
    size_t size = 0;
    // The states of the nodes may grow between the two calls.
    int32_t result = aud_host_save(host_, nullptr, 0, &size);
    while (result == AUD_ERROR_BUFFER_TOO_SMALL) {
      document.assign(size + 1, '\0');
      result = aud_host_save(host_, &document[0], document.size(), &size);
    }
    if (result != AUD_OK) {
      logError(std::string("The graph does not save: ") +
               aud_host_last_error(host_));
      size = 0;
    }
    document.resize(size);
  });
  return document;
}

// .............................................................................
bool Engine::restoreGraph(const std::string& document, std::string* error) {
  bool ok = true;
  run([&] {
    if (document.empty() && !isEdited_) return;
    // The document that plays, for one that turns out not to fit.
    const std::string before = editedGraph();
    ok = loadOnControl(document.empty() ? openedDocument_ : document, error);
    if (!ok) return;
    for (const auto& [id, node] : hostParams_) {
      if (aud_host_param_index(host_, id) >= 0) continue;
      if (error != nullptr) {
        *error = "the document has no node " + node + " with its parameter";
      }
      loadOnControl(before.empty() ? openedDocument_ : before, nullptr);
      ok = false;
      return;
    }
    isEdited_ = !document.empty();
    parked_.clear();
    tellListeners(nullptr);
  });
  return ok;
}

// Why the shell refuses edits before the graph sees them, with the code; the
// graph itself finds everything else.
std::string Engine::refusalOf(const aud::Json& edits, int32_t* code) const {
  *code = AUD_OK;
  bool grows = false;
  for (const aud::Json& edit : edits.array) {
    const aud::Json* op = edit.find("op");
    const aud::Json* node = edit.find("node");
    if (op == nullptr) continue;
    grows = grows || op->string == "create" || op->string == "string";
    if (op->string != "remove" || node == nullptr) continue;
    for (const auto& [id, name] : hostParams_) {
      if (name != node->string) continue;
      *code = AUD_ERROR_UNSUPPORTED;
      return "node " + name + " has a parameter of the plugin and stays";
    }
  }
  const int64_t available = grows ? availableMemory_() : -1;
  if (available >= 0 && available < memoryReserve_) {
    *code = AUD_ERROR_OUT_OF_MEMORY;
    return "the plugin has " + std::to_string(available >> 20) +
           " MB of memory left and keeps " +
           std::to_string(memoryReserve_ >> 20);
  }
  return {};
}

void Engine::tellListeners(const EngineListener* origin) {
  // A listener may end in the call.
  const std::vector<EngineListener*> listeners = listeners_;
  for (EngineListener* listener : listeners) {
    if (listener != origin) listener->graphChanged();
  }
}

bool Engine::awaitsAdoption(int64_t now) const {
  return now - lastEditNs_ < kAdoptionWaitNs &&
         std::any_of(listeners_.begin(), listeners_.end(),
                     [](const EngineListener* listener) {
                       return listener->awaitsAdoption();
                     });
}

void Engine::loop() {
  for (;;) {
    wake_.waitFor(awaitsAdoption(aud_clock_now_ns()) ? kAdoptionPeriodNs
                                                     : kIdleWaitNs);
    std::deque<std::function<void()>> tasks;
    {
      std::lock_guard<std::mutex> lock(mutex_);
      if (stopping_ && tasks_.empty()) break;
      tasks.swap(tasks_);
    }
    for (const auto& task : tasks) task();
    if (!tasks.empty()) {
      std::lock_guard<std::mutex> lock(mutex_);
      tasksDone_ += tasks.size();
      done_.notify_all();
    }
    drainParams();
    applyRequestedPreset();
    const int64_t now = aud_clock_now_ns();
    const bool period = now - lastNotificationsNs_ >= kNotificationPeriodNs;
    if (graph_ != nullptr && (period || awaitsAdoption(now))) {
      const uint32_t revision = aud_graph_revision(graph_);
      for (EngineListener* listener : listeners_) {
        listener->graphAdopted(revision);
      }
    }
    if (period) {
      lastNotificationsNs_ = now;
      takeNotifications();
      takeMessages();
      TransportState transport;
      if (!listeners_.empty() && transport_.read(&transport)) {
        for (EngineListener* listener : listeners_) {
          listener->transportSeen(transport);
        }
      }
    }
  }
}

bool Engine::loadOnControl(const std::string& document, std::string* error) {
  if (host_ == nullptr) return false;
  const int32_t result = aud_host_load(host_, document.data(), document.size());
  if (result != AUD_OK) {
    if (error != nullptr) {
      *error = std::string("aud_host_load: ") + aud_host_last_error(host_);
    }
    return false;
  }
  return true;
}

void Engine::collectParams() {
  params_.clear();
  const int32_t count = aud_host_num_params(host_);
  for (int32_t i = 0; i < count; ++i) {
    AudHostParam param{};
    param.struct_size = sizeof(AudHostParam);
    if (aud_host_param(host_, static_cast<uint32_t>(i), &param) != AUD_OK) {
      continue;
    }
    const AudParamDescriptor* d = param.descriptor;
    EngineParam entry;
    entry.id = param.id;
    entry.nodeId = param.node_id;
    entry.paramId = param.param_id;
    entry.name = d->name != nullptr ? d->name : param.param_id;
    entry.unit = d->unit != nullptr ? d->unit : "";
    entry.node = param.node;
    entry.index = param.index;
    entry.min = d->min_value;
    entry.max = d->max_value;
    entry.defaultValue = param.value;
    entry.flags = d->flags;
    entry.steps = d->steps;
    params_.push_back(entry);
  }
  std::sort(params_.begin(), params_.end(),
            [](const EngineParam& a, const EngineParam& b) { return a.id < b.id; });
}

void Engine::drainParams() {
  if (host_ == nullptr) return;
  // Parked changes first: they are older than the ring's.
  std::vector<ParamChange> parked;
  parked.swap(parked_);
  for (const ParamChange& change : parked) passOn(change.id, change.plain);
  ParamChange change{};
  uint64_t taken = 0;
  while (changes_.pop(change)) {
    ++taken;
    const EngineParam* p = param(change.id);
    if (p == nullptr) continue;
    passOn(change.id, clamp(*p, change.plain));
  }
  if (taken > 0) {
    taken_.fetch_add(taken, std::memory_order_release);
    drained_.post();
  }
}

void Engine::applyRequestedPreset() {
  const uint64_t requests = presetRequests_.load(std::memory_order_acquire);
  if (presetsTaken_.load(std::memory_order_relaxed) >= requests) return;
  const int32_t index = requestedPreset_.exchange(-1, std::memory_order_relaxed);
  if (index >= 0 && presets_ != nullptr &&
      static_cast<size_t>(index) < presets_->size()) {
    std::string error;
    if (!applyPreset((*presets_)[static_cast<size_t>(index)], &error)) {
      logError(error);
    }
    if (presetApplied_) presetApplied_(static_cast<uint32_t>(index));
  }
  presetsTaken_.store(requests, std::memory_order_release);
  drained_.post();
}

// Hands one change to the host. The graph's queue refuses it while no block
// drains the queue (a host flushing parameters with empty process calls);
// then the change is parked, newest value per id, and passed on again with
// the next drain. A parameter whose node an edit removed takes none.
bool Engine::passOn(uint32_t id, float value) {
  const int32_t result = aud_host_set_param(host_, id, value, rampFrames_);
  if (result == AUD_ERROR_NOT_FOUND) return false;
  if (result != AUD_OK) {
    for (ParamChange& parked : parked_) {
      if (parked.id == id) {
        parked.plain = value;
        return false;
      }
    }
    parked_.push_back({id, value});
    return false;
  }
  return true;
}

void Engine::takeNotifications() {
  if (graph_ == nullptr) return;
  AudGraphNotification notifications[32];
  for (auto& n : notifications) n.struct_size = sizeof(AudGraphNotification);
  int32_t taken = 0;
  do {
    taken = aud_graph_take_notifications(graph_, notifications, 32);
    for (int32_t i = 0; i < taken; ++i) {
      const AudGraphNotification& n = notifications[i];
      if (n.type != AUD_NOTIFY_DIAGNOSTIC) continue;
      diagnostics_[{n.node, n.code}] += std::max<uint32_t>(n.count, 1);
    }
  } while (taken == 32);
  logDiagnostics(aud_clock_now_ns());
}

// Takes the messages of the nodes for whom follows the graph.
void Engine::takeMessages() {
  if (graph_ == nullptr) return;
  AudGraphMessage messages[8];
  for (auto& message : messages) message.struct_size = sizeof(AudGraphMessage);
  int32_t taken = 0;
  do {
    taken = aud_graph_take_messages(graph_, messages, 8);
    for (int32_t i = 0; i < taken; ++i) {
      for (EngineListener* listener : listeners_) {
        listener->graphMessage(messages[i]);
      }
    }
  } while (taken == 8);
}

// Logs the diagnostics since the last log, at most every
// kDiagnosticsPeriodNs.
void Engine::logDiagnostics(int64_t now) {
  if (diagnostics_.empty() || now - lastDiagnosticsNs_ < kDiagnosticsPeriodNs) return;
  lastDiagnosticsNs_ = now;
  std::string line = "Diagnostics:";
  for (const auto& [key, count] : diagnostics_) {
    line += key.first == 0 ? " graph " : " node " + std::to_string(key.first) + " ";
    line += diagnosticName(key.second) + " " + std::to_string(count) + ",";
  }
  diagnostics_.clear();
  AudCacheUsage usage{};
  usage.struct_size = sizeof(AudCacheUsage);
  if (aud_cache_usage(&usage) == AUD_OK) {
    char cache[160];
    std::snprintf(cache, sizeof(cache),
                  " cache %lld of %llu MB, %llu trims, %u tasks",
                  static_cast<long long>(usage.bytes >> 20),
                  static_cast<unsigned long long>(usage.budget >> 20),
                  static_cast<unsigned long long>(usage.trims), usage.tasks);
    line += cache;
  } else {
    line.pop_back();
  }
  logError(line);
}

}  // namespace aud_plugin
