<!--
@license
Copyright (c) Audanika. All Rights Reserved.

Use of this source code is governed by terms that can be
found in the LICENSE file in the root of this package.
-->

# Link the node packages of all recipes

## Motivation

- A plugin compiles its node packages by the recipes of
  `scripts/plugin-build.js`, not by the build hooks of the packages. The two
  lists of sources have to agree, and nothing checked that
- `aud_dsp_effects` 1.1 brought a chorus. Its modulated delay lives in two new
  files, `FunctionTable.cpp` and `ModulatedDelay.cpp`; the hook names them, the
  recipe did not
- A plugin with the effects therefore did not link: eight symbols of
  `ModulatedDelay` were undefined. The tests of the package itself were green,
  as they use the hook

## Strategy

- Complete the recipe in a way that suits every version of the package
- Test what a shell does: compile the packages of all recipes and link them
- Let `dart test` run that test, so that every commit and every upgrade of a
  dependency goes through it

## The recipe

- The recipe of `aud_dsp_effects` takes every C++ file of the vendored folders
  `dunne_audio_kit` and `freeverb` instead of a list of names
- Versions before 1.1 do not have the two files; they build as before
- Sources, includes and flags are otherwise the same

## The test

- `test/native/aud_plugin_packages_test.cpp` is an executable with the graph and
  the packages of all recipes, compiled with the flags of each recipe. A source
  that is missing leaves a symbol undefined, and the test does not link
- It then registers the packages with a graph and looks up a node of each
- With the old recipe it failed with the eight symbols of `ModulatedDelay`
- The test takes the recipes from `plugin-build.js`: a new recipe is part of it
  without a further line
- The first run compiles the sampler and QuickJS and takes about 20 seconds on
  Apple silicon, later ones use the cached objects

## Run by dart test

- `test/scripts/test_native_test.dart` runs `scripts/test-native.js` on macOS and
  Windows. Before, the native tests ran by hand only
- `aud_dsp_sampler`, `aud_dsp_effects` and `aud_audio_script` are dev
  dependencies now, as the test needs their sources. A package with a new recipe
  joins them; without it the test names the package it misses
- Whoever uses this package does not get them

## Open Points

- The test did not run on Windows yet
- The specs of `plugin-build.js` still run by `node --test` only
