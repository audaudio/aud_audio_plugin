<!--
@license
Copyright (c) Audanika. All Rights Reserved.

Use of this source code is governed by terms that can be
found in the LICENSE file in the root of this package.
-->

# Ein Editor, der ohne Ansicht bleibt

## Motivation

- Ein Editor lebt so lange wie seine Ansicht. Ein Plugin, das seine Noten im Editor
  macht, verstummt, wenn der Host das Fenster schließt

## Strategie

- `plugin.json` sagt, wie lange ein Editor lebt: `"editorLifetime"` ist `"view"`, wie
  bisher und von selbst, oder `"instance"`
- Das Protokoll sagt, was ein Editor ohne Ansicht wissen muss, den Rest machen die
  Shells

## Was neu ist

- `Settings::keepsEditor`, aus `"editorLifetime"`
- Version 6 des Protokolls: `AudShellWelcome.editorStays` und `AudShellHidden`, mit
  dem ein Editor auf `AudShellHide` antwortet, sobald er das Fenster einer Ansicht
  verlassen hat
- Ein Editor, der bleibt, bekommt eine Begrüßung, und eine weitere, wenn der Host
  einen Zustand zurückholt: Seine eigenen Einstellungen sind dann die von vorher.
  Ansichten kommen mit `AudShellPlace` und `AudShellShow` und gehen mit
  `AudShellHide`
- Ein Host muss eine Instanz mit einem solchen Editor auch verarbeiten, während sie
  still ist (`Settings::playsSilently`)

## MIDI, das nicht verloren gehen darf

- Ein Editor, der ohne Ansicht spielt, spielt jederzeit, auch wenn ein Host nichts
  mehr nimmt: `EditorMidi::take` behält eine Nachricht, die der Host nicht nahm, und
  gibt sie mit dem nächsten Block weiter, in ihrer Reihenfolge. Das Ende einer
  gehaltenen Note fällt nie weg
- Eine Nachricht ohne Zeit kommt hinter denen, die schon zu spät sind. Vorher endete eine
  verspätete Note, die gleich beendet wurde, zuerst und begann danach
- `Engine::publishRemote` gibt den zweiten MIDI-Eingang in ganzen Blöcken weiter, nach
  der Zeit, denn ein Host übergibt die Controller eines Blocks getrennt von seinen
  Noten. Der Control-Thread wacht einmal je Block auf
- `test-native.js --tsan` führt die nativen Tests auf einem Mac unter ThreadSanitizer
  aus

## Offene Punkte

- Ein Editor, dessen Hello eine Version unter 6 nennt, antwortet nicht. Eine Shell,
  deren Host sich ein Fenster mit dem Editor teilt, beendet einen solchen mit seiner
  Ansicht
- `AudShellMessage` hat eine Art mehr für einen Editor, der über alle verzweigt
