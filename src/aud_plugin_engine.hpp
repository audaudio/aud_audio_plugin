// @license
// Copyright (c) Audanika. All Rights Reserved.
//
// Use of this source code is governed by terms that can be
// found in the LICENSE file in the root of this package.

// The engine of a plugin: a graph with the build's node packages and its
// headless host (plugin-002) with the threads the host demands.
//
// - The realtime thread calls pushParam(), pushRemote(), publishRemote(),
//   requestPreset(), render() and, rendering offline, waitForParams() and
//   waitForPreset(), nothing else.
//   The caller keeps every call of it out of the destructor's way.
// - One control thread per engine owns every [control] call of the graph
//   and the host: loading the document, applying presets, parameters and
//   notifications. aud_host_set_param is [control], so the parameter
//   changes a host hands the realtime thread travel through a lock-free ring
//   to the control thread, which wakes on a semaphore the realtime thread
//   posts. A change the graph's queue refuses waits on the control thread
//   and is passed on again; its value counts as current. A preset a host
//   asks for in a block travels the same way, newest request first.
// - Other threads hand tasks to the control thread with run() and wait.
// - The graph of the document can be edited while it plays, on the control
//   thread (editGraph). The parameters the host sees stay what they are: a
//   node that has one cannot be removed.
// - The control thread logs the graph's diagnostics - streams that fell
//   behind, blocks that took too long, events that came late - summed per
//   node and code, at most every 2 s, with the sample cache's use.

#ifndef AUD_PLUGIN_ENGINE_HPP
#define AUD_PLUGIN_ENGINE_HPP

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <vector>

#include "aud_audio_graph.h"
#include "aud_spsc_queue.hpp"

#include "aud_plugin_config.hpp"
#include "aud_plugin_remote.hpp"
#include "aud_plugin_settings.hpp"
#include "aud_plugin_sync.hpp"
#include "aud_plugin_transport.hpp"

namespace aud {
struct Json;
}  // namespace aud

namespace aud_plugin {

// #############################################################################
// The name of a graph diagnostic's `code` in the log, e.g. "stream
// underflow" for AUD_ERROR_UNDERFLOW; "code <n>" for one without a name.
std::string diagnosticName(int32_t code);

// #############################################################################
// A parameter of the loaded document.
struct EngineParam {
  // ...........................................................................
  // The stable id: FNV-1a of "<node id>/<param id>".
  uint32_t id = 0;

  // ...........................................................................
  // The node id and the parameter id in the document.
  std::string nodeId;
  std::string paramId;

  // ...........................................................................
  // The name and the unit of the parameter's descriptor.
  std::string name;
  std::string unit;

  // ...........................................................................
  // The node handle, and the index of the parameter in the node's
  // descriptor.
  int32_t node = 0;
  uint32_t index = 0;

  // ...........................................................................
  // The range of the plain value, and the value the document sets.
  float min = 0;
  float max = 1;
  float defaultValue = 0;

  // ...........................................................................
  // The AUD_PARAM_* flags, and the steps of an AUD_PARAM_STEPPED one.
  uint32_t flags = 0;
  uint32_t steps = 0;
};

// #############################################################################
// What one render call hands the engine.
struct EngineBlock {
  // The stereo inputs, two channels each: input b, from 0, has inputs[2 * b] and
  // inputs[2 * b + 1]. A null channel is silence, and so is every input from
  // numInputs on; null for silence at all of them, or for a plugin without any.
  const float* const* inputs = nullptr;
  uint32_t numInputs = 1;
  float* const* outputs = nullptr;
  uint32_t channels = 0;
  uint32_t frames = 0;
  bool offline = false;
  const AudEvent* events = nullptr;
  uint32_t numEvents = 0;
  const AudTransportSnapshot* transport = nullptr;
};

// #############################################################################
// What an edit of the graph came to: AUD_OK, or an error code with a message.
// With a revision the edits are in nevertheless, but for the values at the
// places `refused`.
struct GraphEdit {
  int32_t code = 0;
  std::string message;
  uint32_t revision = 0;
  std::vector<uint32_t> refused;
};

// #############################################################################
// Who follows the graph; the engine calls it on its control thread.
class EngineListener {
 public:
  // ...........................................................................
  virtual ~EngineListener() = default;

  // ...........................................................................
  // Whether it waits for a revision, so that the engine looks more often.
  virtual bool awaitsAdoption() const = 0;

  // ...........................................................................
  // The audio thread renders `revision` or a later one; told again and again.
  virtual void graphAdopted(uint32_t revision) = 0;

  // ...........................................................................
  // A node sent a message.
  virtual void graphMessage(const AudGraphMessage& message) = 0;

  // ...........................................................................
  // Somebody else changed the graph or values of it.
  virtual void graphChanged() = 0;

  // ...........................................................................
  // The transport of the last block, with every look at the notifications.
  virtual void transportSeen(const TransportState& state) = 0;

  // ...........................................................................
  // Every look at the notifications, at the monotonic time `nowNs`.
  virtual void periodPassed(int64_t nowNs) { (void)nowNs; }

  // ...........................................................................
  // What arrived at the second MIDI input in whole blocks, as soon as the
  // control thread wakes for it, by time.
  virtual void remoteMidi(const std::vector<RemoteEvent>& events) { (void)events; }
};

// #############################################################################
// What a shell hears of edits, on the control thread. A shell that has to do
// more than note it hands it to a thread of its own.
struct EditObserver {
  // ...........................................................................
  // The graph is another one: the project of the host changed, and maybe the
  // latency.
  std::function<void()> edited;

  // ...........................................................................
  // An edit set a parameter the host sees to a plain value; the shell tells
  // the host, which would restore the old one otherwise.
  std::function<void(uint32_t id, float plain)> hostParamSet;

  // ...........................................................................
  // Whether the host hands such a value back with a later block.
  bool isEchoed = false;

  // ...........................................................................
  // An edit concerned temporary nodes only: the project is what it was, but the
  // latency may be another one while they are there.
  std::function<void()> temporarilyEdited;
};

// #############################################################################
// The graph, its host and the control thread that owns both; see above.
class Engine {
 public:
  // ...........................................................................
  // Starts the control thread.
  Engine();

  // ...........................................................................
  // Destroys the host and the graph on the control thread, then ends the
  // thread. No realtime call may be in flight.
  ~Engine();

  // ...........................................................................
  // Not copyable: the control thread works on this object.
  Engine(const Engine&) = delete;
  Engine& operator=(const Engine&) = delete;

  // ...........................................................................
  // [non-realtime] Creates the graph with the build's node packages and the
  // host, whose assets resolve against `baseDirectory`, and loads
  // `document`. The graph has `inputs` stereo input buses, kMaxAudioInputs at
  // most, of which the document names the first ones; false with `error` on a
  // failure.
  bool open(const std::string& document, const std::string& baseDirectory,
            double sampleRate, uint32_t maxFrames, std::string* error,
            uint32_t inputs = 0);

  // ...........................................................................
  // [non-realtime] The folder the paths `shared:<path>` of assets lead to
  // (sharedFolder); set before open().
  void setSharedFolder(std::string folder);

  // ...........................................................................
  // The parameters of the loaded document, ordered by id. Stable after
  // open(): presets change values, never the nodes.
  const std::vector<EngineParam>& params() const { return params_; }

  // ...........................................................................
  // The parameter with the stable `id`, or null.
  const EngineParam* param(uint32_t id) const;

  // ...........................................................................
  // [non-realtime] Prepares the graph for a sample rate and a block size.
  bool prepare(double sampleRate, uint32_t maxFrames);

  // ...........................................................................
  // [non-realtime] Starts or stops rendering.
  bool setActive(bool active);

  // ...........................................................................
  // [non-realtime] The presets requestPreset() picks from, and what the
  // control thread calls after it applied one, with its index; set before
  // the first block, they stay.
  void setPresets(const std::vector<ShellPreset>* presets,
                  std::function<void(uint32_t)> applied);

  // ...........................................................................
  // [non-realtime] Applies `preset` now; false with `error` when a node
  // refused a part of it.
  bool applyPreset(const ShellPreset& preset, std::string* error);

  // ...........................................................................
  // [realtime] Asks the control thread to apply the preset at `index` of
  // setPresets(); a newer request replaces one not yet applied.
  void requestPreset(uint32_t index);

  // ...........................................................................
  // [non-realtime] The current plain value of a parameter.
  float value(uint32_t id);

  // ...........................................................................
  // [non-realtime] Sets a parameter on the control thread.
  void setParam(uint32_t id, float plain);

  // ...........................................................................
  // [non-realtime] Sets the parameters of a restored state, by id, and tells
  // the listeners once.
  void setParams(const std::vector<std::pair<uint32_t, float>>& values);

  // ...........................................................................
  // [realtime] Hands a parameter change to the control thread.
  void pushParam(uint32_t id, float plain);

  // ...........................................................................
  // [realtime] Hands a message of the second MIDI input to the control thread;
  // it never reaches the graph. A full ring counts it (remoteLost).
  // publishRemote(), behind the last message of a block and before render(),
  // wakes the control thread, which passes them on to the listeners at once.
  void pushRemote(const RemoteEvent& event) AUD_PLUGIN_NONBLOCKING;
  void publishRemote() AUD_PLUGIN_NONBLOCKING;

  // ...........................................................................
  // [any thread] The messages of the second input that found no room.
  uint64_t remoteLost() const { return remote_.lost(); }

  // ...........................................................................
  // [realtime] Renders one block into planar output channels.
  void render(const EngineBlock& block) AUD_PLUGIN_NONBLOCKING;

  // ...........................................................................
  // [realtime] The first frame of the next block in the samples of the graph:
  // the clock of the times an editor names.
  int64_t samplePosition() const AUD_PLUGIN_NONBLOCKING {
    return position_.load(std::memory_order_relaxed);
  }

  // ...........................................................................
  // [realtime] Tells the editors where the transport stands with the block
  // that renders next: `segment` is what TransportClock made for it, `plays`
  // what the host said.
  void publishTransport(const AudTransportSegment& segment,
                        bool plays) AUD_PLUGIN_NONBLOCKING;

  // ...........................................................................
  // [any thread but realtime] The transport of the last block; false before
  // the first.
  bool transport(TransportState* state) const { return transport_.read(state); }

  // ...........................................................................
  // [offline rendering thread] Waits until the control thread has passed
  // on every change pushed so far, so that an offline block renders with
  // its changes, as playback does at the latest one block later. It may
  // block: offline rendering is not realtime.
  void waitForParams();

  // ...........................................................................
  // [offline rendering thread, non-realtime] Waits until the requested
  // preset is applied and the loads it started have ended, `timeoutMs` at
  // most; true when nothing is left.
  bool waitForPreset(uint32_t timeoutMs);

  // ...........................................................................
  // [non-realtime] The latency and the tail of the graph in frames.
  int32_t latency();
  uint32_t tail();

  // ...........................................................................
  // [non-realtime] Runs `task` on the control thread and waits for it.
  void run(const std::function<void()>& task);

  // ...........................................................................
  // [non-realtime] Runs `task` on the control thread, behind the tasks before
  // it, and returns at once.
  void post(std::function<void()> task);

  // ...........................................................................
  // [non-realtime] Whom edits of the graph concern: the parameters the host
  // sees, whose nodes cannot be removed, and the shell; set before the first
  // edit.
  void setEditObserver(const std::vector<ShellParam>& hostParams,
                       EditObserver observer);

  // ...........................................................................
  // [non-realtime] Keeps `reserve` bytes of the memory `available` tells
  // free: an edit that creates a node or sets a string is refused below it. A
  // negative number says that the memory has no limit. By default this is
  // availableMemory() with 64 MB.
  void setMemoryGuard(std::function<int64_t()> available, int64_t reserve);

  // ...........................................................................
  // [non-realtime] The document of a graph that was edited, with the states of
  // its nodes and without the temporary ones; empty while the graph is the one of open(). After
  // restoreGraph() refused a document it is that document, so that a project
  // saved without e.g. a missing file keeps it, until an edit or another preset
  // makes another graph.
  std::string editedGraph();

  // ...........................................................................
  // [non-realtime] Makes the graph the one of `document`, which
  // editedGraph() gave, or the one of open() again for an empty text; false
  // with `error` when it does not load or lacks a parameter the host sees. Then
  // the graph of open() plays, and editedGraph() still gives the document. The
  // graph of open() takes `preset`, null for none; an edited one holds what its
  // preset set and what the editor made of it.
  bool restoreGraph(const std::string& document, std::string* error,
                    const ShellPreset* preset = nullptr);

  // ...........................................................................
  // [control thread] Applies a list of edits of aud_host_edit as one
  // transaction and tells the shell and every listener but `origin`. Edits of
  // temporary nodes only leave the graph what it is for the project: it does not
  // become an edited one, and presets pass over those nodes.
  GraphEdit editGraph(const aud::Json& edits, const EngineListener* origin);

  // ...........................................................................
  // [control thread] Adds or removes a listener.
  void addListener(EngineListener* listener);
  void removeListener(EngineListener* listener);

  // ...........................................................................
  // [control thread] Sets in `document`, which the host wrote, the values that
  // still wait for the queue of the graph.
  void addParked(aud::Json* document) const;

  // ...........................................................................
  // [control thread] The graph and its host; null before open().
  AudGraph* graph() const { return graph_; }
  AudHost* host() const { return host_; }

  // ...........................................................................
  // The count of parameter changes the ring refused since the start.
  uint64_t droppedParams() const {
    return droppedParams_.load(std::memory_order_relaxed);
  }

 private:
  struct ParamChange {
    uint32_t id;
    float plain;
  };

  // An edit of a parameter the host sees, which the host may hand back.
  struct Echo {
    uint32_t id;
    float plain;
    int64_t untilNs;
  };

  static const char* resolveAsset(void* engine, const char* path);
  void loop();
  bool loadOnControl(const std::string& document, std::string* error);
  void collectParams();
  void drainParams();
  void takeRemote();
  void applyRequestedPreset();
  void dropRequestedPreset();
  bool restoreOnControl(const std::string& document, std::string* error);
  std::string comparable(const std::string& document) const;
  bool applyOnControl(const ShellPreset& preset, std::string* error);
  bool takesPreset(const ShellPreset& preset, std::string* error);
  bool hasNode(const std::string& id) const;
  bool hasOwnNodes() const;
  bool isEcho(const EngineParam& param, float plain);
  void forgetEchoes(uint32_t id);
  void park(uint32_t id, float value);
  void parkRefused(const aud::Json& edits, GraphEdit* result);
  void unpark(uint32_t id);
  std::vector<uint32_t> parkedOfRemoved(const aud::Json& edits) const;
  void parkPreset(const std::string& node, const std::string& json,
                  bool isRefused);
  bool passOn(uint32_t id, float value);
  void takeNotifications();
  void takeMessages();
  void tellListeners(const EngineListener* origin);
  bool awaitsAdoption(int64_t now) const;
  std::string refusalOf(const aud::Json& edits, int32_t* code) const;
  void logDiagnostics(int64_t now);

  AudGraph* graph_ = nullptr;
  AudHost* host_ = nullptr;
  // The host as the realtime thread sees it, published by open().
  std::atomic<AudHost*> rtHost_{nullptr};
  std::atomic<int64_t> position_{0};
  std::atomic<double> sampleRate_{48000};
  TransportSnapshot transport_;
  std::vector<EngineParam> params_;
  uint32_t rampFrames_ = 0;
  uint32_t inputs_ = 0;
  // What an input gets that the host brings nothing for; as long as a block may
  // be (written by open() and prepare(), while nothing renders).
  std::vector<float> silence_;
  std::string sharedFolder_;
  // What resolveAsset() found last.
  std::string sharedAsset_;

  // Realtime to control.
  AudSpscQueue<ParamChange> changes_;
  RemoteMidi remote_;
  // What takeRemote() hands on, kept for the next time (control thread only).
  std::vector<RemoteEvent> remoteEvents_;
  Semaphore wake_;
  std::atomic<uint64_t> droppedParams_{0};
  // The changes pushed, and those the control thread took from the ring
  // and passed on or parked; the control thread signals drained_ after
  // each pass, for waitForParams() and waitForPreset().
  std::atomic<uint64_t> pushed_{0};
  std::atomic<uint64_t> taken_{0};
  Semaphore drained_;
  // Changes the graph's queue refused, newest value per id (control thread
  // only).
  std::vector<ParamChange> parked_;
  // What the host is about to hand back, oldest first (control thread only).
  std::vector<Echo> echoes_;

  // The presets and the preset the realtime thread asked for (-1: none),
  // with the count of requests and of those the control thread took.
  const std::vector<ShellPreset>* presets_ = nullptr;
  std::function<void(uint32_t)> presetApplied_;
  std::atomic<int32_t> requestedPreset_{-1};
  std::atomic<uint64_t> presetRequests_{0};
  std::atomic<uint64_t> presetsTaken_{0};

  // Edits of the graph (control thread only).
  std::string openedDocument_;
  // The ids of its nodes.
  std::set<std::string> openedNodes_;
  bool isEdited_ = false;
  // The document restoreGraph() refused last.
  std::string refusedDocument_;
  bool appliesPreset_ = false;
  std::vector<EngineListener*> listeners_;
  EditObserver observer_;
  std::map<uint32_t, std::string> hostParams_;  // the node by the stable id
  std::function<int64_t()> availableMemory_;
  int64_t memoryReserve_;
  int64_t lastEditNs_ = 0;

  // Tasks for the control thread.
  std::mutex mutex_;
  std::condition_variable done_;
  std::deque<std::function<void()>> tasks_;
  uint64_t tasksQueued_ = 0;
  uint64_t tasksDone_ = 0;
  bool stopping_ = false;
  int64_t lastNotificationsNs_ = 0;
  // The diagnostics since the last log, count per node and code.
  std::map<std::pair<int32_t, int32_t>, uint64_t> diagnostics_;
  int64_t lastDiagnosticsNs_ = 0;

  std::thread thread_;
};

}  // namespace aud_plugin

#endif  // AUD_PLUGIN_ENGINE_HPP
