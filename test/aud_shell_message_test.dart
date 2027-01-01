// @license
// Copyright (c) Audanika. All Rights Reserved.
//
// Use of this source code is governed by terms that can be
// found in the LICENSE file in the root of this package.

import 'dart:async';

import 'package:aud_audio_core/aud_audio_core.dart';
import 'package:aud_audio_graph/aud_audio_graph.dart';
import 'package:aud_audio_plugin/aud_audio_plugin.dart';
import 'package:test/test.dart';

void main() {
  const param = AudShellParam(
    id: 7,
    nodeId: 'filter',
    paramId: 'cutoff',
    node: 2,
    index: 0,
    name: 'Cutoff',
    unit: 'Hz',
    min: 20,
    max: 20000,
    defaultValue: 1000,
    value: 1200,
    logarithmic: true,
  );
  const paramJson = {
    'id': 7,
    'nodeId': 'filter',
    'paramId': 'cutoff',
    'node': 2,
    'index': 0,
    'name': 'Cutoff',
    'unit': 'Hz',
    'min': 20,
    'max': 20000,
    'default': 1000,
    'value': 1200,
    'logarithmic': true,
    'steps': 0,
  };
  const setParam = AudSetParamCommand(node: 2, paramIndex: 0, value: 440);

  // Every message with the JSON the plugin's C++ side reads and writes.
  final cases = <(AudShellMessage, Map<String, Object?>)>[
    (
      const AudShellTransport(
        tempo: 90,
        beat: 4.5,
        plays: true,
        samplePosition: 96000,
        sampleRate: 48000,
        timeNs: 123,
        instance: 1,
      ),
      {
        'type': 'transport',
        'instance': 1,
        'tempo': 90,
        'beat': 4.5,
        'plays': true,
        'samplePosition': 96000,
        'sampleRate': 48000,
        'timeNs': 123,
      },
    ),
    (
      const AudShellMidi([0x90, 60, 100], at: 4800, hostOnly: true),
      {
        'type': 'midi',
        'instance': 0,
        'bytes': [0x90, 60, 100],
        'at': 4800,
        'hostOnly': true,
      },
    ),
    (
      const AudShellGraph({'kind': 'adopted', 'revision': 3}, instance: 1),
      {'type': 'graph', 'instance': 1, 'kind': 'adopted', 'revision': 3},
    ),
    (
      const AudShellHello(token: 'abc', instance: 1, pid: 42),
      {
        'type': 'hello',
        'instance': 1,
        'token': 'abc',
        'pid': 42,
        'version': audShellProtocolVersion,
      },
    ),
    (
      const AudShellWelcome(
        instance: 1,
        name: 'spike',
        params: [param],
        width: 620,
        height: 220,
        scale: 2,
      ),
      {
        'type': 'welcome',
        'instance': 1,
        'name': 'spike',
        'params': [paramJson],
        'width': 620,
        'height': 220,
        'scale': 2,
        'version': audShellProtocolVersion,
        'presets': <Object?>[],
        'preset': -1,
        'settings': '',
      },
    ),
    (
      const AudShellWelcome(
        instance: 2,
        name: 'Audanika',
        params: [],
        width: 1024,
        height: 640,
        scale: 2,
        presets: [AudShellPresetInfo(id: 'a', name: 'A')],
        preset: 0,
        settings: '{"hold":true}',
      ),
      {
        'type': 'welcome',
        'instance': 2,
        'name': 'Audanika',
        'params': <Object?>[],
        'width': 1024,
        'height': 640,
        'scale': 2,
        'version': audShellProtocolVersion,
        'presets': [
          {'id': 'a', 'name': 'A'},
        ],
        'preset': 0,
        'settings': '{"hold":true}',
      },
    ),
    (
      const AudShellPreset(3, instance: 1),
      {'type': 'preset', 'instance': 1, 'index': 3},
    ),
    (
      const AudShellSelectPreset(4, instance: 1),
      {'type': 'selectPreset', 'instance': 1, 'index': 4},
    ),
    (
      const AudShellSettings('{"hold":true}', instance: 1),
      {'type': 'settings', 'instance': 1, 'settings': '{"hold":true}'},
    ),
    (
      const AudShellMidi([0x90, 60, 100], instance: 1),
      {
        'type': 'midi',
        'instance': 1,
        'bytes': [0x90, 60, 100],
      },
    ),
    (
      const AudShellCommand(setParam, input: 99, instance: 4),
      {
        'type': 'command',
        'instance': 4,
        'command': setParam.toJson(),
        'input': 99,
      },
    ),
    (
      const AudShellGesture(
        node: 2,
        paramIndex: 0,
        phase: AudShellGesturePhase.begin,
      ),
      {
        'type': 'gesture',
        'instance': 0,
        'node': 2,
        'paramIndex': 0,
        'phase': 'begin',
      },
    ),
    (
      const AudShellParamValue(id: 7, value: 1500),
      {'type': 'param', 'instance': 0, 'id': 7, 'value': 1500},
    ),
    (
      const AudShellInput(
        kind: AudShellInputKind.scroll,
        x: 1,
        y: 2,
        buttons: 1,
        dx: 3,
        dy: 4,
        keyCode: 5,
        characters: 't',
        modifiers: 6,
        focused: true,
        time: 7,
      ),
      {
        'type': 'input',
        'instance': 0,
        'kind': 'scroll',
        'x': 1,
        'y': 2,
        'buttons': 1,
        'dx': 3,
        'dy': 4,
        'keyCode': 5,
        'characters': 't',
        'modifiers': 6,
        'focused': true,
        't': 7,
      },
    ),
    (
      const AudShellPlace(
        x: 10,
        y: 20,
        width: 700,
        height: 300,
        scale: 1,
        window: 5,
        visible: false,
      ),
      {
        'type': 'place',
        'instance': 0,
        'x': 10,
        'y': 20,
        'width': 700,
        'height': 300,
        'scale': 1,
        'window': 5,
        'visible': false,
      },
    ),
    (
      const AudShellCursor('resizeUpDown'),
      {'type': 'cursor', 'instance': 0, 'kind': 'resizeUpDown'},
    ),
    (const AudShellShow(instance: 2), {'type': 'show', 'instance': 2}),
    (const AudShellHide(instance: 2), {'type': 'hide', 'instance': 2}),
    (const AudShellHidden(instance: 2), {'type': 'hidden', 'instance': 2}),
    (const AudShellRemove(instance: 2), {'type': 'remove', 'instance': 2}),
    (
      const AudShellWelcome(
        instance: 3,
        name: 'Ports',
        params: [],
        width: 1024,
        height: 640,
        scale: 1,
        midiPorts: 64,
        mergesSources: true,
        hasRemoteInput: true,
        editorStays: true,
        audioInputs: 16,
        audioInputsOn: [1, 16],
      ),
      {
        'type': 'welcome',
        'instance': 3,
        'name': 'Ports',
        'params': <Object?>[],
        'width': 1024,
        'height': 640,
        'scale': 1,
        'version': audShellProtocolVersion,
        'presets': <Object?>[],
        'preset': -1,
        'settings': '',
        'midiPorts': 64,
        'mergesSources': true,
        'hasRemoteInput': true,
        'editorStays': true,
        'audioInputs': 16,
        'audioInputsOn': [1, 16],
      },
    ),
    (
      const AudShellMidi([0xB0, 1, 64], at: 96, port: 12, instance: 3),
      {
        'type': 'midi',
        'instance': 3,
        'bytes': [0xB0, 1, 64],
        'at': 96,
        'port': 12,
      },
    ),
    (
      const AudShellMidi([0x90, 60, 100], port: 3, source: 63),
      {
        'type': 'midi',
        'instance': 0,
        'bytes': [0x90, 60, 100],
        'port': 3,
        'source': 63,
      },
    ),
    (
      const AudShellPortRetrigger(3, 0x7FFF, instance: 1),
      {'type': 'portRetrigger', 'instance': 1, 'port': 3, 'channels': 0x7FFF},
    ),
    (
      const AudShellPortNames(['Bass', 'Drums'], instance: 3),
      {
        'type': 'portNames',
        'instance': 3,
        'names': ['Bass', 'Drums'],
      },
    ),
    (
      const AudShellRemoteMidi([
        AudShellRemoteEvent([0x90, 60, 100], 4800),
        AudShellRemoteEvent([0xE0, 0, 64], 4810),
      ], instance: 3),
      {
        'type': 'remoteMidi',
        'instance': 3,
        'events': [
          {
            'bytes': [0x90, 60, 100],
            'at': 4800,
          },
          {
            'bytes': [0xE0, 0, 64],
            'at': 4810,
          },
        ],
      },
    ),
    (
      const AudShellMidiStatus(refused: 2, late: 1, remoteLost: 3, instance: 3),
      {
        'type': 'midiStatus',
        'instance': 3,
        'refused': 2,
        'late': 1,
        'remoteLost': 3,
      },
    ),
    (
      const AudShellAudioInputs([2, 5], instance: 3),
      {
        'type': 'audioInputs',
        'instance': 3,
        'on': [2, 5],
      },
    ),
    (const AudShellClose(), {'type': 'close'}),
  ];

  group('AudShellMessage', () {
    group('toJson()', () {
      for (final (message, json) in cases) {
        test('writes every field of ${message.runtimeType}', () {
          expect(message.toJson(), json);
        });
      }
    });

    group('fromJson(json)', () {
      for (final (message, json) in cases) {
        test('reads ${message.runtimeType} with its instance', () {
          final copy = AudShellMessage.fromJson(json);
          expect(copy.runtimeType, message.runtimeType);
          expect(copy.instance, message.instance);
          expect(copy.toJson(), json);
        });
      }

      test('takes instance 0 when the JSON names none', () {
        expect(AudShellMessage.fromJson({'type': 'show'}).instance, 0);
      });

      test('refuses an unknown type', () {
        expect(
          () => AudShellMessage.fromJson({'type': 'nonsense'}),
          throwsA(
            isA<FormatException>()
                .having((e) => e.message, 'message', 'Unknown shell message')
                .having((e) => e.source, 'source', {'type': 'nonsense'}),
          ),
        );
      });
    });

    group('toString()', () {
      test('names the type and the JSON', () {
        expect(
          const AudShellClose().toString(),
          'AudShellClose({type: close})',
        );
      });
    });
  });

  group('AudShellGraph', () {
    test('refuses a message without a kind', () {
      expect(
        () => AudShellMessage.fromJson({'type': 'graph', 'instance': 1}),
        throwsFormatException,
      );
    });

    test('link(messages, send) opens the graph of one instance', () async {
      final messages = StreamController<AudShellMessage>();
      final sent = <AudShellMessage>[];
      final opening = AudRemoteGraph.open(
        AudShellGraph.link(messages.stream, sent.add, instance: 2),
      );
      expect(sent.single.toJson(), {
        'type': 'graph',
        'instance': 2,
        'kind': 'open',
      });
      AudShellGraph document(int instance, String node) => AudShellGraph({
        'kind': 'document',
        'revision': 1,
        'document': {
          'schema': 1,
          'nodes': [
            {'id': node, 'type': 'aud.test.node'},
          ],
        },
        'types': [const AudNodeDescriptor(typeId: 'aud.test.node').toJson()],
      }, instance: instance);
      messages
        ..add(const AudShellShow(instance: 2))
        ..add(document(1, 'other'))
        ..add(document(2, 'mine'));
      final graph = await opening;
      expect(graph.nodes.single.name, 'mine');
      await graph.close();
      await messages.close();
    });
  });

  group('AudShellWelcome.fromJson(json)', () {
    test('takes no settings from a plugin of version 2', () {
      final welcome = AudShellWelcome.fromJson({
        'type': 'welcome',
        'name': 'Audanika',
        'params': <Object?>[],
        'width': 1024,
        'height': 640,
        'scale': 1,
        'version': 2,
      });
      expect(welcome.settings, isEmpty);
    });
  });

  group('AudShellWelcome.fromJson(json) of a plugin before version 5', () {
    test('names no ports, no inputs and no editor that stays', () {
      final welcome = AudShellWelcome.fromJson({
        'type': 'welcome',
        'name': 'old',
        'params': <Object?>[],
        'width': 100,
        'height': 100,
        'scale': 1,
        'version': 4,
      });
      expect(welcome.midiPorts, 0);
      expect(welcome.mergesSources, isFalse);
      expect(welcome.hasRemoteInput, isFalse);
      expect(welcome.editorStays, isFalse);
      expect(welcome.audioInputs, 0);
      expect(welcome.audioInputsOn, isEmpty);
    });
  });

  group('AudShellMidiStatus.fromJson(json)', () {
    test('defaults every count to 0', () {
      final status = AudShellMidiStatus.fromJson({'type': 'midiStatus'});
      expect(status.refused, 0);
      expect(status.late, 0);
      expect(status.remoteLost, 0);
    });
  });

  group('AudShellAudioInputs.fromJson(json)', () {
    test('has no input on without a list', () {
      final message = AudShellAudioInputs.fromJson({'type': 'audioInputs'});
      expect(message.on, isEmpty);
      expect(message.instance, 0);
    });
  });

  group('AudShellParam.fromJson(json)', () {
    test('defaults logarithmic to false and steps to 0', () {
      final json = {...paramJson}
        ..remove('logarithmic')
        ..remove('steps');
      expect(AudShellParam.fromJson(json).toJson(), {
        ...json,
        'logarithmic': false,
        'steps': 0,
      });
    });
  });

  group('AudShellCommand.fromJson(json)', () {
    test('defaults the input stamp to 0', () {
      final copy = AudShellCommand.fromJson({
        'type': 'command',
        'command': setParam.toJson(),
      });
      expect(copy.toJson(), {
        'type': 'command',
        'instance': 0,
        'command': setParam.toJson(),
        'input': 0,
      });
    });
  });

  group('AudShellInput.fromJson(json)', () {
    test('defaults every field but the kind', () {
      final copy = AudShellInput.fromJson({'kind': 'hover'});
      expect(copy.toJson(), {
        'type': 'input',
        'instance': 0,
        'kind': 'hover',
        'x': 0,
        'y': 0,
        'buttons': 0,
        'dx': 0,
        'dy': 0,
        'keyCode': 0,
        'characters': '',
        'modifiers': 0,
        'focused': false,
        't': 0,
      });
    });
  });

  group('AudShellPlace.fromJson(json)', () {
    test('defaults the window to 0 and the view to visible', () {
      final copy = AudShellPlace.fromJson({
        'x': 0,
        'y': 0,
        'width': 1,
        'height': 1,
        'scale': 2,
      });
      expect(copy.toJson(), {
        'type': 'place',
        'instance': 0,
        'x': 0,
        'y': 0,
        'width': 1,
        'height': 1,
        'scale': 2,
        'window': 0,
        'visible': true,
      });
    });
  });
}
