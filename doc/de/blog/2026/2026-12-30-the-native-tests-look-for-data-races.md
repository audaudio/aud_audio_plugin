<!--
@license
Copyright (c) Audanika. All Rights Reserved.

Use of this source code is governed by terms that can be
found in the LICENSE file in the root of this package.
-->

# Die nativen Tests suchen nach Data Races

## Motivation

- Der Editor einer Instanz, ihr Kontroll-Thread und der Echtzeit-Thread des Hosts
  geben einander MIDI, Zähler und Namen, ohne Sperren auf der Seite der Echtzeit.
  Ein Data Race zeigt sich dort einmal in tausend Blöcken oder nie
- Die Tests mit mehreren Threads bestanden, was über ein Data Race nichts sagt

## Strategie

- Der ThreadSanitizer von clang über die Tests, die es gibt, keine neue Art von
  Test
- Eine Option des Skripts, das sie baut, damit er jedes Mal gleich läuft

## Die Option

- `node scripts/test-native.js --tsan` übersetzt die Tests, den Kern und die
  Graph-Engine mit `-fsanitize=thread` und startet sie; ein Name dahinter wählt
  Tests aus wie bisher
- Das geht nur unter macOS; unter Windows sagt das Skript es und hört auf
- Objekte sind nach ihren Flags abgelegt, beide Arten von Builds liegen also
  nebeneinander

## Was er gefunden hat

- Nichts in den Tests der Ausgänge, des MIDI eines Editors, des zweiten Eingangs,
  der Engine, des Graphen, des Editors, der Uhr und des Transports

## Offene Punkte

- Die nächtlichen Prüfungen starten ihn nicht
