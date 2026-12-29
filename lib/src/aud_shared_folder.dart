// @license
// Copyright (c) Audanika. All Rights Reserved.
//
// Use of this source code is governed by terms that can be
// found in the LICENSE file in the root of this package.

import 'aud_shared_folder_stub.dart'
    if (dart.library.ffi) 'aud_shared_folder_native.dart'
    as platform;

// #############################################################################
/// The folder an app shares with its plugins, for the content of the user: what
/// the app puts there, every plugin instance reads, and the other way round.
///
/// Graph documents and the state of a project name a file in it as
/// `shared:<path>`, e.g. in an `AudGraphAsset`. App and plugin resolve it to
/// the same place, on every machine to its own, so no document holds the path
/// of a machine.
abstract final class AudSharedFolder {
  /// The path of the folder, or null where there is none. It may not exist yet;
  /// the app creates it.
  ///
  /// - [appGroup] the app group that app and plugin are entitled to, `appGroup`
  ///   in plugin.json: on iOS and macOS the folder is its container
  /// - [vendor], [name] those of plugin.json: on Windows the folder is
  ///   `%LOCALAPPDATA%\<vendor>\<name>`
  static String? path({
    required String appGroup,
    required String vendor,
    required String name,
  }) => platform.sharedFolder(appGroup: appGroup, vendor: vendor, name: name);
}
