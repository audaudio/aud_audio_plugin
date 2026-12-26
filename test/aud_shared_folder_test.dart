// @license
// Copyright (c) Audanika. All Rights Reserved.
//
// Use of this source code is governed by terms that can be
// found in the LICENSE file in the root of this package.

import 'package:aud_audio_plugin/aud_audio_plugin.dart';
import 'package:test/test.dart';

void main() {
  group('AudSharedFolder', () {
    test('has no path without a group and a name', () {
      expect(AudSharedFolder.path(appGroup: '', vendor: '', name: ''), isNull);
    });
  });
}
