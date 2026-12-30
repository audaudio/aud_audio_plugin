// @license
// Copyright (c) Audanika. All Rights Reserved.
//
// Use of this source code is governed by terms that can be
// found in the LICENSE file in the root of this package.

import 'dart:io';

import 'package:aud_audio_plugin/src/aud_shared_folder_native.dart';
import 'package:test/test.dart';

void main() {
  group('sharedFolder of a native platform', () {
    String? folder(
      String system, {
      String group = 'TEAM.com.example.audAudioPluginTest',
      String vendor = 'Vendor',
      Map<String, String> environment = const {'LOCALAPPDATA': r'C:\Local'},
    }) => sharedFolder(
      appGroup: group,
      vendor: vendor,
      name: 'App',
      system: system,
      environment: environment,
    );

    test('is a folder of the user on Windows', () {
      expect(folder('windows'), r'C:\Local\Vendor\App');
      expect(folder('windows', vendor: ''), isNull);
      expect(folder('windows', environment: const {}), isNull);
    });

    test('is null on Apple platforms without an app group', () {
      expect(folder('macos', group: ''), isNull);
      expect(folder('ios', group: ''), isNull);
    });

    test('is the container of the app group on Apple platforms', () {
      expect(
        folder('macos'),
        endsWith(
          '/Library/Group Containers/TEAM.com.example.audAudioPluginTest',
        ),
      );
    }, skip: Platform.isMacOS ? null : 'Needs the Foundation of a Mac');

    test('takes the platform and the environment it runs on', () {
      expect(sharedFolder(appGroup: '', vendor: '', name: ''), isNull);
      expect(
        sharedFolder(appGroup: '', vendor: '', name: '', system: 'windows'),
        isNull,
      );
    });

    test('is null elsewhere', () {
      expect(folder('linux'), isNull);
      expect(folder('android'), isNull);
    });
  });
}
