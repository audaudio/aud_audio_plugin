<!--
@license
Copyright (c) Audanika. All Rights Reserved.

Use of this source code is governed by terms that can be
found in the LICENSE file in the root of this package.
-->

# MIDI-Ports und ein zweiter Eingang

## Motivation

- Ein Editor spielt mehr als einen Strom von MIDI: eine Stimme je Spur, eine je
  Instrument. Mit einem MIDI-Ausgang nimmt ein Host alle auf einer Spur auf
- Ein Editor antwortet auch auf MIDI, das nicht in den Graphen gehört: von einem
  Controller, von einem Sequenzer des Hosts. Das braucht einen Weg hinein, der
  beim Editor endet und nicht bei den Knoten
- Beides muss seine Zeit auf den Frame halten, auch wenn ein Ausgang voll ist, und
  ein Editor muss erfahren, wenn etwas verloren ging

## Strategie

- `plugin.json` bekommt zwei Schlüssel: `midiPorts`, die weiteren Ausgänge (0 bis
  255), und `remoteInput`, den Namen eines zweiten Eingangs. Ein Plugin ohne sie
  bleibt, was es war
- Der Kern behält die Namen der Ausgänge und legt sie in den Zustand; eine Shell
  zeigt sie nur
- Version 5 des Shell-Protokolls: `AudShellPortNames`, `AudShellMidi.port`,
  `AudShellRemoteMidi`, `AudShellMidiStatus`, dazu `midiPorts` und
  `hasRemoteInput` in der Begrüßung
- Was auf seine Zeit wartet, liegt in einem Heap mit Platz nach der Zahl der
  Ausgänge

## Konfiguration und Namen

- `Settings` liest `midiPorts` und `remoteInput`; `ShellState` behält `ports` nur,
  solange ein Name von seinem Standard abweicht. Eine unberührte Instanz schreibt
  also dieselben Bytes wie zuvor
- `Ports` hält die Namen: "Port 1", bis ein Editor sie benennt; eine Liste anderer
  Länge wird abgelehnt, ein Name an einem Zeichen auf 127 Einheiten von UTF-16
  gekürzt, ein leerer auf den Standard gesetzt

## Das MIDI eines Editors

- `EditorMidiMessage.port` schickt eine Nachricht nur an einen Ausgang, für den
  Host
- `EditorMidi::prepare(outputs)` schafft vor dem ersten Block Platz: 1.024 Plätze
  ohne Ausgänge, 256 je Ausgang mit ihnen, 16.384 bei 64; die Hälfte davon bleibt
  für das frei, was eine Note beendet
- Die wartenden Nachrichten sind ein Heap nach Zeit und Ankunft: Einer mit 16.384
  Plätzen kostet je Block nicht mehr als eine kurze Liste
- Gehaltene Noten und Pedale stehen je Weg - der Graph, der erste Ausgang, jeder
  weitere - in Worten von 64 Bit; geht ein Editor, enden sie dort, wo sie klingen
- `refused()` und `late()` zählen, was keinen Platz fand oder zu spät kam

## Der zweite Eingang

- `RemoteMidi` ist ein Ring für 4.096 Nachrichten aus dem Echtzeit-Thread, mit
  einem Zähler für das, was keinen Platz fand
- `Engine::pushRemote` legt eine Nachricht hinein und weckt den Kontroll-Thread, der
  sie sofort an jedes `EngineListener::remoteMidi` weitergibt
- `GraphSession` schickt einem Editor der Version 5 `remoteMidi` mit der
  Sample-Position jeder Nachricht und `midiStatus`, wenn sich ein Zähler geändert
  hat, höchstens zehnmal in der Sekunde; das Log bekommt höchstens eine Zeile je
  Sekunde

```mermaid
flowchart LR
  rt[Echtzeit-Thread] -- pushRemote --> ring[RemoteMidi]
  ring -- weckt --> ctl[Kontroll-Thread]
  ctl -- remoteMidi --> s[GraphSession]
  s -- remoteMidi / midiStatus --> e[Editor]
  e -- AudShellMidi.port --> em[Heap von EditorMidi]
  em -- Block --> out[Ausgang n]
```

## Tests

- Nativ: die Namen, die Schlüssel und ihre Grenzen, der Zustand mit und ohne
  `ports`, der Heap gegen eine sortierte Liste bei Blöcken von 64 und 1.000 Frames,
  der Platz bei 0, 1 und 64 Ausgängen, gehaltene Noten an drei Ausgängen, die
  Zähler, der Ring zwischen zwei Threads, `midiStatus` und `remoteMidi` der Sitzung
- Dart: jede neue Nachricht als JSON hin und zurück; eine Begrüßung der Version 4
  nennt keine Ports

## Offene Punkte

- Die Ausgänge und den zweiten Eingang ihres Formats legt eine Shell an; eine, die
  es nicht tut, nennt in ihrer Begrüßung keine Ausgänge
- Der ThreadSanitizer läuft nur auf einem Mac; die Tests liefen unter Windows
