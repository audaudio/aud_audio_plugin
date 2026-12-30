// @license
// Copyright (c) Audanika. All Rights Reserved.
//
// Use of this source code is governed by terms that can be
// found in the LICENSE file in the root of this package.

import 'dart:ffi';
import 'dart:io';

import 'package:ffi/ffi.dart';

/// The shared folder of the native platforms: the container of [appGroup] on
/// Apple's platforms, a folder below %LOCALAPPDATA% on Windows, null elsewhere.
///
/// - [system], [environment] stand for [Platform.operatingSystem] and
///   [Platform.environment], so that tests reach every platform
String? sharedFolder({
  required String appGroup,
  required String vendor,
  required String name,
  String? system,
  Map<String, String>? environment,
}) {
  switch (system ?? Platform.operatingSystem) {
    case 'ios' || 'macos':
      return appGroup.isEmpty ? null : _container(appGroup);
    case 'windows':
      final local = (environment ?? Platform.environment)['LOCALAPPDATA'];
      if (local == null || vendor.isEmpty || name.isEmpty) return null;
      return '$local\\$vendor\\$name';
    default:
      return null;
  }
}

// ............................................................................
typedef _Lookup = Pointer<Void> Function(Pointer<Utf8>);
typedef _Send0 = Pointer<Void> Function(Pointer<Void>, Pointer<Void>);
typedef _Send1 = Pointer<Void> Function(
  Pointer<Void>,
  Pointer<Void>,
  Pointer<Void>,
);

// The container of an app group, which only the system knows: a sandboxed app
// sees another home folder. Asked in Objective-C, since no Dart library offers
// it:
// [[NSFileManager defaultManager]
//     containerURLForSecurityApplicationGroupIdentifier:appGroup].path
// It runs on a Mac only, where its test runs; elsewhere no test can reach it.
// coverage:ignore-start
String? _container(String appGroup) {
  final library = DynamicLibrary.open(
    '/System/Library/Frameworks/Foundation.framework/Foundation',
  );
  final classOf = library.lookupFunction<_Lookup, _Lookup>('objc_getClass');
  final selector = library.lookupFunction<_Lookup, _Lookup>('sel_registerName');
  final send0 = library.lookupFunction<_Send0, _Send0>('objc_msgSend');
  final send1 = library.lookupFunction<_Send1, _Send1>('objc_msgSend');
  final push = library
      .lookupFunction<Pointer<Void> Function(), Pointer<Void> Function()>(
        'objc_autoreleasePoolPush',
      );
  final pop = library
      .lookupFunction<
        Void Function(Pointer<Void>),
        void Function(Pointer<Void>)
      >('objc_autoreleasePoolPop');
  return using((arena) {
    Pointer<Void> cls(String name) =>
        classOf(name.toNativeUtf8(allocator: arena));
    Pointer<Void> sel(String name) =>
        selector(name.toNativeUtf8(allocator: arena));
    final pool = push();
    try {
      final group = send1(
        cls('NSString'),
        sel('stringWithUTF8String:'),
        appGroup.toNativeUtf8(allocator: arena).cast(),
      );
      final url = send1(
        send0(cls('NSFileManager'), sel('defaultManager')),
        sel('containerURLForSecurityApplicationGroupIdentifier:'),
        group,
      );
      if (url == nullptr) return null;
      return send0(
        send0(url, sel('path')),
        sel('UTF8String'),
      ).cast<Utf8>().toDartString();
    } finally {
      pop(pool);
    }
  });
}
// coverage:ignore-end
