// @license
// Copyright (c) Audanika. All Rights Reserved.
//
// Use of this source code is governed by terms that can be
// found in the LICENSE file in the root of this package.

@TestOn('mac-os || windows')
library;

import 'dart:io';

import 'package:test/test.dart';

void main() {
  group('scripts/test-native.js', () {
    test('links the recipes and runs the native tests', () {
      final result = Process.runSync('node', ['scripts/test-native.js']);
      final output = '${result.stdout}\n${result.stderr}';
      expect(result.exitCode, 0, reason: output);
      expect(result.stdout, contains('aud_plugin_packages_test:'));
      expect(result.stdout, contains('All native tests passed'));
    }, timeout: const Timeout(Duration(minutes: 15)));
  });
}
