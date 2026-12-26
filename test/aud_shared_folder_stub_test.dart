// @license
// Copyright (c) Audanika. All Rights Reserved.
//
// Use of this source code is governed by terms that can be
// found in the LICENSE file in the root of this package.

import 'package:aud_audio_plugin/src/aud_shared_folder_stub.dart';
import 'package:test/test.dart';

void main() {
  group('sharedFolder of a platform without one', () {
    test('is null', () {
      expect(sharedFolder(appGroup: 'a', vendor: 'b', name: 'c'), isNull);
    });
  });
}
