// @license
// Copyright (c) Audanika. All Rights Reserved.
//
// Use of this source code is governed by terms that can be
// found in the LICENSE file in the root of this package.

import 'dart:async';

import 'package:aud_audio_core/aud_audio_core.dart';
import 'package:aud_audio_graph/aud_audio_graph.dart';

/// The version of the shell protocol that [AudShellHello] and
/// [AudShellWelcome] carry. Version 3 adds the editor's
/// settings: [AudShellSettings] and [AudShellWelcome.settings]. Version 4 adds
/// the graph of the instance, [AudShellGraph], and its [AudShellTransport], a
/// time and a way for [AudShellMidi], and longer [AudShellSettings]. Version 5
/// adds the MIDI outputs of an instance and its second MIDI input:
/// [AudShellWelcome.midiPorts] and [AudShellWelcome.hasRemoteInput],
/// [AudShellPortNames], [AudShellMidi.port], [AudShellRemoteMidi] and
/// [AudShellMidiStatus]. Version 6 adds an editor that stays without a view:
/// [AudShellWelcome.editorStays] and [AudShellHidden]. Version 7 tells which
/// audio inputs an instance has and which of them the host has switched on:
/// [AudShellWelcome.audioInputs], [AudShellWelcome.audioInputsOn] and
/// [AudShellAudioInputs].
const int audShellProtocolVersion = 7;

// #############################################################################
/// A message of the shell protocol between a plugin shell and its editor:
/// JSON objects with a `type`, framed by [AudShellCodec]. Parameter edits
/// travel as [AudCommand]s; gestures, the parameter list, input and the
/// editor's lifecycle are messages of the shell.
sealed class AudShellMessage {
  /// Creates a message for the plugin instance [instance].
  const AudShellMessage({this.instance = 0});

  /// A message from [toJson].
  factory AudShellMessage.fromJson(Map<String, Object?> json) =>
      switch (json['type']) {
        'hello' => AudShellHello.fromJson(json),
        'welcome' => AudShellWelcome.fromJson(json),
        'command' => AudShellCommand.fromJson(json),
        'gesture' => AudShellGesture.fromJson(json),
        'param' => AudShellParamValue.fromJson(json),
        'input' => AudShellInput.fromJson(json),
        'place' => AudShellPlace.fromJson(json),
        'cursor' => AudShellCursor.fromJson(json),
        'preset' => AudShellPreset.fromJson(json),
        'selectPreset' => AudShellSelectPreset.fromJson(json),
        'midi' => AudShellMidi.fromJson(json),
        'settings' => AudShellSettings.fromJson(json),
        'graph' => AudShellGraph.fromJson(json),
        'transport' => AudShellTransport.fromJson(json),
        'portNames' => AudShellPortNames.fromJson(json),
        'portRetrigger' => AudShellPortRetrigger.fromJson(json),
        'remoteMidi' => AudShellRemoteMidi.fromJson(json),
        'midiStatus' => AudShellMidiStatus.fromJson(json),
        'audioInputs' => AudShellAudioInputs.fromJson(json),
        'show' => AudShellShow(instance: _instance(json)),
        'hide' => AudShellHide(instance: _instance(json)),
        'hidden' => AudShellHidden(instance: _instance(json)),
        'remove' => AudShellRemove(instance: _instance(json)),
        'close' => const AudShellClose(),
        _ => throw FormatException('Unknown shell message', json),
      };

  /// The plugin instance the message belongs to: one editor may serve every
  /// instance of a plugin in the host's process.
  final int instance;

  /// The message as JSON.
  Map<String, Object?> toJson();

  @override
  String toString() => '$runtimeType(${toJson()})';
}

int _instance(Map<String, Object?> json) =>
    (json['instance'] as num?)?.toInt() ?? 0;

int _int(Map<String, Object?> json, String key) => (json[key]! as num).toInt();

double _double(Map<String, Object?> json, String key) =>
    (json[key]! as num).toDouble();

List<int> _ints(Object? list) => [
  for (final value in list as List<Object?>? ?? const [])
    (value! as num).toInt(),
];

// #############################################################################
/// The editor introduces itself with the token it was started with.
final class AudShellHello extends AudShellMessage {
  /// Creates the message.
  const AudShellHello({
    required this.token,
    required super.instance,
    required this.pid,
    this.version = audShellProtocolVersion,
  });

  /// A message from [toJson].
  factory AudShellHello.fromJson(Map<String, Object?> json) => AudShellHello(
    token: json['token']! as String,
    instance: _instance(json),
    pid: _int(json, 'pid'),
    version: _int(json, 'version'),
  );

  /// The token the plugin passed to the editor.
  final String token;

  /// The editor's process id.
  final int pid;

  /// The protocol version of the editor.
  final int version;

  @override
  Map<String, Object?> toJson() => {
    'type': 'hello',
    'instance': instance,
    'token': token,
    'pid': pid,
    'version': version,
  };
}

// #############################################################################
/// A parameter of the plugin's graph document, as the editor shows it.
final class AudShellParam {
  /// Creates the description.
  const AudShellParam({
    required this.id,
    required this.nodeId,
    required this.paramId,
    required this.node,
    required this.index,
    required this.name,
    required this.unit,
    required this.min,
    required this.max,
    required this.defaultValue,
    required this.value,
    this.logarithmic = false,
    this.steps = 0,
  });

  /// A description from [toJson].
  factory AudShellParam.fromJson(Map<String, Object?> json) => AudShellParam(
    id: _int(json, 'id'),
    nodeId: json['nodeId']! as String,
    paramId: json['paramId']! as String,
    node: _int(json, 'node'),
    index: _int(json, 'index'),
    name: json['name']! as String,
    unit: json['unit']! as String,
    min: _double(json, 'min'),
    max: _double(json, 'max'),
    defaultValue: _double(json, 'default'),
    value: _double(json, 'value'),
    logarithmic: json['logarithmic'] as bool? ?? false,
    steps: (json['steps'] as num?)?.toInt() ?? 0,
  );

  /// The stable id: FNV-1a of `<node id>/<param id>`, top bit cleared.
  final int id;

  /// The node id in the document.
  final String nodeId;

  /// The parameter id of the node.
  final String paramId;

  /// The node handle an [AudSetParamCommand] names.
  final int node;

  /// The parameter index an [AudSetParamCommand] names.
  final int index;

  /// The display name.
  final String name;

  /// The unit.
  final String unit;

  /// The smallest plain value.
  final double min;

  /// The largest plain value.
  final double max;

  /// The plain default.
  final double defaultValue;

  /// The current plain value.
  final double value;

  /// Whether positions map logarithmically.
  final bool logarithmic;

  /// The number of values of a stepped parameter, or 0.
  final int steps;

  /// The description as JSON.
  Map<String, Object?> toJson() => {
    'id': id,
    'nodeId': nodeId,
    'paramId': paramId,
    'node': node,
    'index': index,
    'name': name,
    'unit': unit,
    'min': min,
    'max': max,
    'default': defaultValue,
    'value': value,
    'logarithmic': logarithmic,
    'steps': steps,
  };
}

// #############################################################################
/// The plugin answers [AudShellHello]: the parameters and the editor's size.
final class AudShellWelcome extends AudShellMessage {
  /// Creates the message.
  const AudShellWelcome({
    required super.instance,
    required this.name,
    required this.params,
    required this.width,
    required this.height,
    required this.scale,
    this.version = audShellProtocolVersion,
    this.presets = const [],
    this.preset = -1,
    this.settings = '',
    this.midiPorts = 0,
    this.mergesSources = false,
    this.hasRemoteInput = false,
    this.editorStays = false,
    this.audioInputs = 0,
    this.audioInputsOn = const [],
  });

  /// A message from [toJson].
  factory AudShellWelcome.fromJson(Map<String, Object?> json) =>
      AudShellWelcome(
        instance: _instance(json),
        name: json['name']! as String,
        params: [
          for (final param in json['params']! as List<Object?>)
            AudShellParam.fromJson(param! as Map<String, Object?>),
        ],
        width: _double(json, 'width'),
        height: _double(json, 'height'),
        scale: _double(json, 'scale'),
        version: _int(json, 'version'),
        presets: [
          for (final preset in json['presets'] as List<Object?>? ?? const [])
            AudShellPresetInfo.fromJson(preset! as Map<String, Object?>),
        ],
        preset: (json['preset'] as num?)?.toInt() ?? -1,
        settings: json['settings'] as String? ?? '',
        midiPorts: (json['midiPorts'] as num?)?.toInt() ?? 0,
        mergesSources: json['mergesSources'] == true,
        hasRemoteInput: json['hasRemoteInput'] == true,
        editorStays: json['editorStays'] == true,
        audioInputs: (json['audioInputs'] as num?)?.toInt() ?? 0,
        audioInputsOn: _ints(json['audioInputsOn']),
      );

  /// The MIDI outputs of the instance behind its first one (version 5): an
  /// [AudShellMidi] names one of them by [AudShellMidi.port], from 1 to this
  /// number; [AudShellPortNames] names them all. 0 for none, and for a plugin
  /// of an older version, which would play such a message in its graph.
  final int midiPorts;

  /// Whether the instance merges what several sources play at one of the
  /// [midiPorts]: an editor sends [AudShellMidi.source] and
  /// [AudShellPortRetrigger] only then. Another instance plays every message as
  /// it comes.
  final bool mergesSources;

  /// Whether the instance has a second MIDI input, whose messages reach the
  /// editor as [AudShellRemoteMidi] instead of the graph (version 5).
  final bool hasRemoteInput;

  /// Whether the instance keeps its editor without a view (version 6): the
  /// welcome may come before there is one, [AudShellShow] and [AudShellPlace]
  /// come with each view and [AudShellHide] when it goes, which the editor
  /// answers with [AudShellHidden]. Another welcome comes when the host
  /// restores a state: its [settings] replace those the editor has. The
  /// connection ends with the instance.
  final bool editorStays;

  /// The stereo audio inputs of the instance (version 7): input n, from 1, is
  /// the input bus n - 1 of the graph, so a connection from
  /// [AudGraphDocument.graphId] names it by [AudGraphConnection.fromBus]. 0 for
  /// none, and for a plugin of an older version, whose graph alone tells.
  final int audioInputs;

  /// The [audioInputs] the host has switched on, from 1 (version 7);
  /// [AudShellAudioInputs] tells when they change.
  final List<int> audioInputsOn;

  /// The presets of the plugin, in the order of its program list (version
  /// 2); empty for a plugin without.
  final List<AudShellPresetInfo> presets;

  /// The settings the editor sent last for the instance ([AudShellSettings],
  /// version 3), which the plugin keeps with the host's project; empty when
  /// there are none.
  final String settings;

  /// The index of the preset that plays, -1 for none.
  final int preset;

  /// The name of the graph document.
  final String name;

  /// The parameters of the document.
  final List<AudShellParam> params;

  /// The editor's width in points.
  final double width;

  /// The editor's height in points.
  final double height;

  /// The backing scale of the screen the editor shows on.
  final double scale;

  /// The protocol version of the plugin.
  final int version;

  @override
  Map<String, Object?> toJson() => {
    'type': 'welcome',
    'instance': instance,
    'name': name,
    'params': [for (final param in params) param.toJson()],
    'width': width,
    'height': height,
    'scale': scale,
    'version': version,
    'presets': [for (final preset in presets) preset.toJson()],
    'preset': preset,
    'settings': settings,
    if (midiPorts > 0) 'midiPorts': midiPorts,
    if (mergesSources) 'mergesSources': true,
    if (hasRemoteInput) 'hasRemoteInput': true,
    if (editorStays) 'editorStays': true,
    if (audioInputs > 0) 'audioInputs': audioInputs,
    if (audioInputsOn.isNotEmpty) 'audioInputsOn': audioInputsOn,
  };
}

// #############################################################################
/// A preset of the plugin as the welcome lists it.
final class AudShellPresetInfo {
  /// Creates the info.
  const AudShellPresetInfo({required this.id, required this.name});

  /// An info from [toJson].
  factory AudShellPresetInfo.fromJson(Map<String, Object?> json) =>
      AudShellPresetInfo(
        id: json['id']! as String,
        name: json['name']! as String,
      );

  /// The id of the preset.
  final String id;

  /// The name the host shows.
  final String name;

  /// The info as JSON.
  Map<String, Object?> toJson() => {'id': id, 'name': name};
}

// #############################################################################
/// From the plugin: the preset at [index] plays now - chosen in the host, by
/// its automation or by a restored project.
final class AudShellPreset extends AudShellMessage {
  /// Creates the message.
  const AudShellPreset(this.index, {super.instance});

  /// A message from [toJson].
  factory AudShellPreset.fromJson(Map<String, Object?> json) =>
      AudShellPreset(_int(json, 'index'), instance: _instance(json));

  /// The index of the preset in the welcome's list.
  final int index;

  @override
  Map<String, Object?> toJson() => {
    'type': 'preset',
    'instance': instance,
    'index': index,
  };
}

// #############################################################################
/// To the plugin: the editor chose the preset at [index]; the plugin plays
/// it and tells the host, which records it like a program change.
final class AudShellSelectPreset extends AudShellMessage {
  /// Creates the message.
  const AudShellSelectPreset(this.index, {super.instance});

  /// A message from [toJson].
  factory AudShellSelectPreset.fromJson(Map<String, Object?> json) =>
      AudShellSelectPreset(_int(json, 'index'), instance: _instance(json));

  /// The index of the preset in the welcome's list.
  final int index;

  @override
  Map<String, Object?> toJson() => {
    'type': 'selectPreset',
    'instance': instance,
    'index': index,
  };
}

// #############################################################################
/// To the plugin: the editor's [settings] of the instance changed, e.g. the
/// key or Hold of its play surface (version 3). The plugin keeps the text as
/// it is, saves it with the host's project and hands it to every
/// editor of the instance in its [AudShellWelcome], so that the settings
/// outlive the editor; at most [maxLength] bytes in UTF-8.
final class AudShellSettings extends AudShellMessage {
  /// Creates the message.
  const AudShellSettings(this.settings, {super.instance});

  /// A message from [toJson].
  factory AudShellSettings.fromJson(Map<String, Object?> json) =>
      AudShellSettings(json['settings']! as String, instance: _instance(json));

  /// The longest settings the plugin keeps; it ignores longer ones.
  static const int maxLength = 4 * 1024 * 1024;

  /// The longest settings a plugin keeps whose welcome names a version below
  /// 4.
  static const int maxLengthBeforeVersion4 = 256 * 1024;

  /// The settings, a text of the editor's own format.
  final String settings;

  @override
  Map<String, Object?> toJson() => {
    'type': 'settings',
    'instance': instance,
    'settings': settings,
  };
}

// #############################################################################
/// The graph of the instance, in both directions (version 4): what an
/// [AudRemoteGraph] and the plugin say to each other. [link] makes the way
/// between them, so an editor changes the graph that sounds in the host with
/// the calls an app uses on its own graph:
///
/// ```dart
/// if (welcome.version >= AudShellGraph.sinceVersion) {
///   final link = AudShellGraph.link(messages, send);
///   final graph = await AudRemoteGraph.open(link);
/// }
/// ```
///
/// A plugin of an older version does not answer, so an editor opens the graph
/// only when the welcome names version [sinceVersion] or a later one. The
/// plugin sends the message only to an editor that opened the graph.
///
/// The nodes behind the parameters the host shows can be connected otherwise
/// but not removed. What the editor creates as a temporary node is in no
/// project of the host and goes when the connection of the editor ends.
final class AudShellGraph extends AudShellMessage {
  /// Creates the message with its [body].
  const AudShellGraph(this.body, {super.instance});

  /// A message from [toJson].
  factory AudShellGraph.fromJson(Map<String, Object?> json) {
    if (json['kind'] is! String) {
      throw FormatException('A graph message needs a kind', json);
    }
    return AudShellGraph({
      for (final MapEntry(:key, :value) in json.entries)
        if (key != 'type' && key != 'instance') key: value,
    }, instance: _instance(json));
  }

  /// The first version of the protocol with this message.
  static const int sinceVersion = 4;

  /// The `kind` of the message and its fields.
  final Map<String, Object?> body;

  /// The link to the graph of [instance] over the connection of an editor:
  /// it hears the graph messages of [messages] and sends with [send].
  static AudGraphLink link(
    Stream<AudShellMessage> messages,
    void Function(AudShellMessage message) send, {
    int instance = 0,
  }) => AudGraphLink(
    send: (json) => send(AudShellGraph(json, instance: instance)),
    received: messages
        .where(
          (message) => message is AudShellGraph && message.instance == instance,
        )
        .map((message) => (message as AudShellGraph).body),
  );

  @override
  Map<String, Object?> toJson() => {
    ...body,
    'type': 'graph',
    'instance': instance,
  };
}

// #############################################################################
/// From the plugin: where the transport of the graph stands (version 4), while
/// a view of the editor is open. It comes ten times a second, and at once when
/// the tempo or [plays] changes or the beat jumps. An editor counts with 120
/// quarter notes per minute until the first one arrives.
///
/// The transport names the sample position of the graph, not the position in
/// the song of the host: that is the clock the times of [AudShellMidi.at] and
/// of an [AudRemoteGraph] count in, and it does not jump back when the song
/// loops.
final class AudShellTransport extends AudShellMessage {
  /// Creates the message.
  const AudShellTransport({
    super.instance,
    required this.tempo,
    required this.beat,
    required this.plays,
    required this.samplePosition,
    required this.sampleRate,
    required this.timeNs,
  });

  /// A message from [toJson].
  factory AudShellTransport.fromJson(Map<String, Object?> json) =>
      AudShellTransport(
        tempo: _double(json, 'tempo'),
        beat: _double(json, 'beat'),
        plays: json['plays']! as bool,
        samplePosition: _int(json, 'samplePosition'),
        sampleRate: _double(json, 'sampleRate'),
        timeNs: _int(json, 'timeNs'),
        instance: _instance(json),
      );

  /// The tempo in quarter notes per minute.
  final double tempo;

  /// The beat in quarter notes as the graph counts it: a node that follows the
  /// tempo agrees with it, also while the host is stopped.
  final double beat;

  /// Whether the host plays; the beat may run on without it.
  final bool plays;

  /// The first frame of the block the transport was read for, in the samples of
  /// the graph.
  final int samplePosition;

  /// The sample rate of the graph.
  final double sampleRate;

  /// When that block was rendered, in the time of `AudClock`. A host may render
  /// ahead of what is heard.
  final int timeNs;

  @override
  Map<String, Object?> toJson() => {
    'type': 'transport',
    'instance': instance,
    'tempo': tempo,
    'beat': beat,
    'plays': plays,
    'samplePosition': samplePosition,
    'sampleRate': sampleRate,
    'timeNs': timeNs,
  };
}

// #############################################################################
/// To the plugin: MIDI 1.0 bytes the editor played, e.g. the notes of its
/// play surface. The plugin plays them with its next block, or at [at], and
/// sends them to the host through its event output, so that a MIDI track
/// records them.
///
/// A plugin whose welcome names a version below 4 knows neither [at] nor
/// [hostOnly]: it plays the message at once and in the graph. One below 5 does
/// not know [port].
final class AudShellMidi extends AudShellMessage {
  /// Creates the message.
  const AudShellMidi(
    this.bytes, {
    this.at,
    this.hostOnly = false,
    this.port,
    this.source,
    super.instance,
  }) : assert(source == null || (source >= 0 && source < sources));

  /// A message from [toJson].
  factory AudShellMidi.fromJson(Map<String, Object?> json) => AudShellMidi(
    [
      for (final byte in json['bytes']! as List<Object?>)
        (byte! as num).toInt(),
    ],
    at: (json['at'] as num?)?.toInt(),
    hostOnly: json['hostOnly'] == true,
    port: (json['port'] as num?)?.toInt(),
    source: (json['source'] as num?)?.toInt(),
    instance: _instance(json),
  );

  /// The number of sources an output tells apart.
  static const int sources = 64;

  /// The MIDI output the messages leave at, from 1 to
  /// [AudShellWelcome.midiPorts] (version 5): to the host only, there, at
  /// their time; neither the graph nor the first output gets them. Null sends
  /// them as [hostOnly] says. The plugin refuses a port beyond its outputs.
  final int? port;

  /// Who plays the output [port], from 0 to [sources] - 1, when several do: a
  /// tone more than one of them plays leaves once, with the first note on and
  /// the last note off, each at its time. [AudShellPortRetrigger] says what
  /// becomes of a note on in between. All notes off and its relatives end the
  /// notes of their channel for every source; everything else leaves as it
  /// comes.
  ///
  /// It counts with a [port] only. Null leaves the message out of this: send
  /// everything for an output with a source, or nothing. An instance merges if
  /// [AudShellWelcome.mergesSources] says so.
  final int? source;

  /// Complete MIDI 1.0 messages with their status bytes.
  final List<int> bytes;

  /// The sample position of the graph the messages play at, which
  /// [AudShellTransport.samplePosition] tells; null plays them at once, as does
  /// a time that is over. At most 1024 messages wait, none longer than ten
  /// seconds; the plugin drops what is beyond.
  final int? at;

  /// Whether the messages go to the MIDI output of the plugin only, not into
  /// its graph.
  final bool hostOnly;

  @override
  Map<String, Object?> toJson() => {
    'type': 'midi',
    'instance': instance,
    'bytes': bytes,
    'at': ?at,
    if (hostOnly) 'hostOnly': true,
    'port': ?port,
    'source': ?source,
  };
}

// #############################################################################
/// To the plugin: on which channels a note on of a tone that sounds already
/// strikes it again at the output [port], when several sources play it
/// ([AudShellMidi.source]). On the others it is dropped.
///
/// Every channel strikes again until an editor says otherwise. No project keeps
/// it: an editor sends it when it connects. It counts for the notes that sound
/// afterwards.
final class AudShellPortRetrigger extends AudShellMessage {
  /// Creates the message.
  const AudShellPortRetrigger(this.port, this.channels, {super.instance});

  /// A message from [toJson].
  factory AudShellPortRetrigger.fromJson(Map<String, Object?> json) =>
      AudShellPortRetrigger(
        _int(json, 'port'),
        _int(json, 'channels'),
        instance: _instance(json),
      );

  /// The output, from 1 to [AudShellWelcome.midiPorts].
  final int port;

  /// The channels that strike again: bit n stands for MIDI channel n + 1, 65535
  /// for all. `AudNoteMerge.mask` makes the number from a list of channels.
  final int channels;

  @override
  Map<String, Object?> toJson() => {
    'type': 'portRetrigger',
    'instance': instance,
    'port': port,
    'channels': channels,
  };
}

// #############################################################################
/// The editor names the MIDI outputs of the instance (version 5): all
/// [AudShellWelcome.midiPorts] of them, the first is output 1. The plugin
/// refuses a list of another length. An empty name is "Port 01"; a name is cut
/// to 127 code units of UTF-16. The host learns the names once per change, and
/// the plugin keeps them in its state.
final class AudShellPortNames extends AudShellMessage {
  /// Creates the message.
  const AudShellPortNames(this.names, {super.instance});

  /// A message from [toJson].
  factory AudShellPortNames.fromJson(Map<String, Object?> json) =>
      AudShellPortNames([
        for (final name in json['names']! as List<Object?>) name! as String,
      ], instance: _instance(json));

  /// The names, the first is output 1.
  final List<String> names;

  @override
  Map<String, Object?> toJson() => {
    'type': 'portNames',
    'instance': instance,
    'names': names,
  };
}

// #############################################################################
/// A MIDI message that arrived at the second MIDI input of the instance.
final class AudShellRemoteEvent {
  /// Creates the event.
  const AudShellRemoteEvent(this.bytes, this.at);

  /// An event from [toJson].
  factory AudShellRemoteEvent.fromJson(Map<String, Object?> json) =>
      AudShellRemoteEvent([
        for (final byte in json['bytes']! as List<Object?>)
          (byte! as num).toInt(),
      ], _int(json, 'at'));

  /// One complete MIDI 1.0 channel voice message.
  final List<int> bytes;

  /// The sample position of the graph it arrived at, on the clock of
  /// [AudShellMidi.at]: an answer at [at] plus a fixed number of frames
  /// leaves that far behind its cause, as long as the way took less.
  final int at;

  /// The event as JSON.
  Map<String, Object?> toJson() => {'bytes': bytes, 'at': at};
}

/// What arrived at the second MIDI input of the instance since the last such
/// message (version 5): notes, and the controllers, the pressure and the pitch
/// bend of all 16 channels, which never reach the graph. Sent to an editor
/// whose hello says 5 or more, and never left out.
final class AudShellRemoteMidi extends AudShellMessage {
  /// Creates the message.
  const AudShellRemoteMidi(this.events, {super.instance});

  /// A message from [toJson].
  factory AudShellRemoteMidi.fromJson(Map<String, Object?> json) =>
      AudShellRemoteMidi([
        for (final event in json['events']! as List<Object?>)
          AudShellRemoteEvent.fromJson(event! as Map<String, Object?>),
      ], instance: _instance(json));

  /// The events of whole blocks of the host, by their time.
  final List<AudShellRemoteEvent> events;

  @override
  Map<String, Object?> toJson() => {
    'type': 'remoteMidi',
    'instance': instance,
    'events': [for (final event in events) event.toJson()],
  };
}

// #############################################################################
/// What the MIDI of the editor and of the second input lost (version 5): the
/// counts since the instance started, sent when one changed, ten times a second
/// at most, to an editor whose hello says 5 or more.
final class AudShellMidiStatus extends AudShellMessage {
  /// Creates the message.
  const AudShellMidiStatus({
    this.refused = 0,
    this.late = 0,
    this.remoteLost = 0,
    super.instance,
  });

  /// A message from [toJson].
  factory AudShellMidiStatus.fromJson(Map<String, Object?> json) =>
      AudShellMidiStatus(
        refused: (json['refused'] as num?)?.toInt() ?? 0,
        late: (json['late'] as num?)?.toInt() ?? 0,
        remoteLost: (json['remoteLost'] as num?)?.toInt() ?? 0,
        instance: _instance(json),
      );

  /// Messages of the editor the instance could not take: no room, a time too
  /// far ahead, a port beyond its outputs.
  final int refused;

  /// Timed messages of the editor that came behind their time and played at
  /// the start of a block.
  final int late;

  /// Messages of the second input that found no room on their way to the
  /// editor.
  final int remoteLost;

  @override
  Map<String, Object?> toJson() => {
    'type': 'midiStatus',
    'instance': instance,
    'refused': refused,
    'late': late,
    'remoteLost': remoteLost,
  };
}

// #############################################################################
/// From the plugin: the audio inputs the host has switched on (version 7). It
/// comes once behind the welcome of an instance with
/// [AudShellWelcome.audioInputs] and then when they changed, ten times a second
/// at most, to an editor whose hello says 7 or more.
///
/// An input that is off is silence. One that is on need not carry audio: a
/// host may switch on all of them at once, and only the level of an input
/// tells whether something is routed there.
final class AudShellAudioInputs extends AudShellMessage {
  /// Creates the message.
  const AudShellAudioInputs(this.on, {super.instance});

  /// A message from [toJson].
  factory AudShellAudioInputs.fromJson(Map<String, Object?> json) =>
      AudShellAudioInputs(_ints(json['on']), instance: _instance(json));

  /// All inputs that are on, from 1, in their order.
  final List<int> on;

  @override
  Map<String, Object?> toJson() => {
    'type': 'audioInputs',
    'instance': instance,
    'on': on,
  };
}

// #############################################################################
/// An engine command of the editor, with the time stamp of the input event
/// that caused it (mach time in nanoseconds, 0 for none).
final class AudShellCommand extends AudShellMessage {
  /// Creates the message.
  const AudShellCommand(this.command, {this.input = 0, super.instance});

  /// A message from [toJson].
  factory AudShellCommand.fromJson(Map<String, Object?> json) =>
      AudShellCommand(
        AudCommand.fromJson(json['command']! as Map<String, Object?>),
        input: (json['input'] as num?)?.toInt() ?? 0,
        instance: _instance(json),
      );

  /// The command.
  final AudCommand command;

  /// The time stamp of the input event behind the command.
  final int input;

  @override
  Map<String, Object?> toJson() => {
    'type': 'command',
    'instance': instance,
    'command': command.toJson(),
    'input': input,
  };
}

// #############################################################################
/// The phase of a parameter gesture.
enum AudShellGesturePhase {
  /// The gesture starts: the host's begin of an edit.
  begin,

  /// The gesture ends: the host's end of an edit.
  end,
}

// #############################################################################
/// A parameter gesture of the editor; the plugin turns it into the host's
/// begin and end of an automation edit.
final class AudShellGesture extends AudShellMessage {
  /// Creates the message.
  const AudShellGesture({
    super.instance,
    required this.node,
    required this.paramIndex,
    required this.phase,
  });

  /// A message from [toJson].
  factory AudShellGesture.fromJson(Map<String, Object?> json) =>
      AudShellGesture(
        node: _int(json, 'node'),
        paramIndex: _int(json, 'paramIndex'),
        phase: AudShellGesturePhase.values.byName(json['phase']! as String),
        instance: _instance(json),
      );

  /// The node handle.
  final int node;

  /// The parameter index.
  final int paramIndex;

  /// Begin or end.
  final AudShellGesturePhase phase;

  @override
  Map<String, Object?> toJson() => {
    'type': 'gesture',
    'instance': instance,
    'node': node,
    'paramIndex': paramIndex,
    'phase': phase.name,
  };
}

// #############################################################################
/// A parameter changed in the plugin: through the host's automation, the
/// generic view or a state load.
final class AudShellParamValue extends AudShellMessage {
  /// Creates the message.
  const AudShellParamValue({
    super.instance,
    required this.id,
    required this.value,
  });

  /// A message from [toJson].
  factory AudShellParamValue.fromJson(Map<String, Object?> json) =>
      AudShellParamValue(
        id: _int(json, 'id'),
        value: _double(json, 'value'),
        instance: _instance(json),
      );

  /// The stable id.
  final int id;

  /// The plain value.
  final double value;

  @override
  Map<String, Object?> toJson() => {
    'type': 'param',
    'instance': instance,
    'id': id,
    'value': value,
  };
}

// #############################################################################
/// What an input event of the plugin's view does.
enum AudShellInputKind {
  /// A button went down.
  down,

  /// The pointer moved with a button down.
  move,

  /// A button went up.
  up,

  /// The pointer moved without a button.
  hover,

  /// The pointer entered the view.
  enter,

  /// The pointer left the view.
  exit,

  /// The wheel or the trackpad scrolled.
  scroll,

  /// A key went down.
  keyDown,

  /// A key went up.
  keyUp,

  /// The view gained or lost the keyboard focus.
  focus,
}

// #############################################################################
/// An input event of the plugin's view, forwarded to the editor: positions
/// in points from the top left, the time stamp of the event in mach time
/// nanoseconds.
final class AudShellInput extends AudShellMessage {
  /// Creates the message.
  const AudShellInput({
    super.instance,
    required this.kind,
    this.x = 0,
    this.y = 0,
    this.buttons = 0,
    this.dx = 0,
    this.dy = 0,
    this.keyCode = 0,
    this.characters = '',
    this.modifiers = 0,
    this.focused = false,
    this.time = 0,
  });

  /// A message from [toJson].
  factory AudShellInput.fromJson(Map<String, Object?> json) => AudShellInput(
    kind: AudShellInputKind.values.byName(json['kind']! as String),
    x: (json['x'] as num?)?.toDouble() ?? 0,
    y: (json['y'] as num?)?.toDouble() ?? 0,
    buttons: (json['buttons'] as num?)?.toInt() ?? 0,
    dx: (json['dx'] as num?)?.toDouble() ?? 0,
    dy: (json['dy'] as num?)?.toDouble() ?? 0,
    keyCode: (json['keyCode'] as num?)?.toInt() ?? 0,
    characters: json['characters'] as String? ?? '',
    modifiers: (json['modifiers'] as num?)?.toInt() ?? 0,
    focused: json['focused'] as bool? ?? false,
    time: (json['t'] as num?)?.toInt() ?? 0,
    instance: _instance(json),
  );

  /// What happened.
  final AudShellInputKind kind;

  /// The position from the left in points.
  final double x;

  /// The position from the top in points.
  final double y;

  /// The pressed buttons: 1 primary, 2 secondary, 4 middle.
  final int buttons;

  /// The scroll in points, positive to the right.
  final double dx;

  /// The scroll in points, positive down.
  final double dy;

  /// The macOS key code of a key event.
  final int keyCode;

  /// The characters of a key event.
  final String characters;

  /// The modifier flags of the event.
  final int modifiers;

  /// Whether the view has the focus, for [AudShellInputKind.focus].
  final bool focused;

  /// The time stamp of the event in mach time nanoseconds.
  final int time;

  @override
  Map<String, Object?> toJson() => {
    'type': 'input',
    'instance': instance,
    'kind': kind.name,
    'x': x,
    'y': y,
    'buttons': buttons,
    'dx': dx,
    'dy': dy,
    'keyCode': keyCode,
    'characters': characters,
    'modifiers': modifiers,
    'focused': focused,
    't': time,
  };
}

// #############################################################################
/// Where the plugin's view is: its frame on the screen in AppKit's global
/// coordinates (points, origin bottom left), the backing scale of its
/// screen, the number of the host's window and whether the view shows.
/// The plugin sends it when the editor starts and whenever the view or
/// the host's window moves, resizes, changes the screen or hides.
final class AudShellPlace extends AudShellMessage {
  /// Creates the message.
  const AudShellPlace({
    super.instance,
    required this.x,
    required this.y,
    required this.width,
    required this.height,
    required this.scale,
    this.window = 0,
    this.visible = true,
  });

  /// A message from [toJson].
  factory AudShellPlace.fromJson(Map<String, Object?> json) => AudShellPlace(
    x: _double(json, 'x'),
    y: _double(json, 'y'),
    width: _double(json, 'width'),
    height: _double(json, 'height'),
    scale: _double(json, 'scale'),
    window: (json['window'] as num?)?.toInt() ?? 0,
    visible: json['visible'] as bool? ?? true,
    instance: _instance(json),
  );

  /// The left edge on the screen.
  final double x;

  /// The bottom edge on the screen.
  final double y;

  /// The width in points.
  final double width;

  /// The height in points.
  final double height;

  /// The backing scale of the screen.
  final double scale;

  /// The window number of the host's window, or 0.
  final int window;

  /// Whether the view shows: false while the host's window is minimized or
  /// on another space.
  final bool visible;

  @override
  Map<String, Object?> toJson() => {
    'type': 'place',
    'instance': instance,
    'x': x,
    'y': y,
    'width': width,
    'height': height,
    'scale': scale,
    'window': window,
    'visible': visible,
  };
}

// #############################################################################
/// The cursor the editor wants over the plugin's view.
final class AudShellCursor extends AudShellMessage {
  /// Creates the message.
  const AudShellCursor(this.kind, {super.instance});

  /// A message from [toJson].
  factory AudShellCursor.fromJson(Map<String, Object?> json) =>
      AudShellCursor(json['kind']! as String, instance: _instance(json));

  /// The kind of Flutter's system cursors, e.g. `basic` or `resizeUpDown`.
  final String kind;

  @override
  Map<String, Object?> toJson() => {
    'type': 'cursor',
    'instance': instance,
    'kind': kind,
  };
}

// #############################################################################
/// The plugin's view is shown again: the instance's view resumes.
final class AudShellShow extends AudShellMessage {
  /// Creates the message.
  const AudShellShow({super.instance});

  @override
  Map<String, Object?> toJson() => {'type': 'show', 'instance': instance};
}

// #############################################################################
/// The plugin's view was removed: the editor keeps the instance's view
/// warm and sends no frames for it.
final class AudShellHide extends AudShellMessage {
  /// Creates the message.
  const AudShellHide({super.instance});

  @override
  Map<String, Object?> toJson() => {'type': 'hide', 'instance': instance};
}

// #############################################################################
/// To the plugin: the answer to [AudShellHide] (version 6). The editor has left
/// the window of the view, so that the host can take it away. Where the editor
/// shares a window with the host, as on Windows, one that stays and does not
/// answer within 300 ms is ended and started again.
final class AudShellHidden extends AudShellMessage {
  /// Creates the message.
  const AudShellHidden({super.instance});

  @override
  Map<String, Object?> toJson() => {'type': 'hidden', 'instance': instance};
}

// #############################################################################
/// The plugin instance is gone: the editor drops its view.
final class AudShellRemove extends AudShellMessage {
  /// Creates the message.
  const AudShellRemove({super.instance});

  @override
  Map<String, Object?> toJson() => {'type': 'remove', 'instance': instance};
}

// #############################################################################
/// To the editor: quit. A plugin may end the connection instead; an editor
/// quits on either.
final class AudShellClose extends AudShellMessage {
  /// Creates the message.
  const AudShellClose();

  @override
  Map<String, Object?> toJson() => {'type': 'close'};
}
