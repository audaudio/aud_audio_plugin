<!--
@license
Copyright (c) Audanika. All Rights Reserved.

Use of this source code is governed by terms that can be
found in the LICENSE file in the root of this package.
-->

# Den Eingang eines Plugins aufnehmen

## Motivation

- Ein Plugin konnte einen Audio-Eingang haben, aber keinen Knoten, der ihn aufnimmt: Der
  Build hatte kein Rezept für den Rekorder aus `aud_audio_file`
- Ein Projekt, das vor dem Eingang gespeichert wurde, verlor seinen Graphen
- Ein Programm, das die DAW ohne offenen Editor wählte, mischte zwei Klänge: Der Graph
  eines Editors behielt seine Instrumente und bekam die Effekte des Programms

## Strategie

- Den ganzen Weg nativ nachweisen: Ein Editor fügt den Rekorder ein, der Host schickt
  Audio, und eine Datei ist da
- Ein Graph, den ein Editor gemacht hat, gehört dem Editor

## Der Rekorder

- Das Rezept nimmt die C++-Quellen des Pakets und libFLAC nach seinem Manifest, mit den
  Defines des Build-Hooks. Der native Test verlinkt es neben dem Sampler, der dieselben
  Decoder mitbringt. Dafür braucht es `aud_audio_file` 1.2.2, das seine versteckt
- `aud_plugin_editor_test` nimmt 4.800 Frames ab einem Sample in eine FLAC-Datei auf,
  mit den Nachrichten, die ein Editor sendet

## Ältere Projekte

- `restoreGraph` nimmt ein Dokument ohne Eingang, wie `aud_audio_graph` 1.3.1

## Programme

- Ein Graph, den ein Editor geändert hat, nimmt ein Preset ganz oder gar nicht: Er lehnt
  es ab, wenn ein Knoten seinen Teil ablehnt oder wenn Knoten fehlen und andere da sind.
  Das Programm gilt als gewählt, und der nächste Editor sieht es
- Fehlt nur ein Knoten, etwa weil das Projekt älter ist, nehmen die übrigen das Preset
  wie bisher

## Einen Knoten vorhören

- Ein Editor spielt mit `graph.sendMidi` einen Knoten allein, etwa einen Sampler neben dem
  Klang. Es sind Events wie die des Hosts, der Graph beendet sie also mit dem Knoten
- Die Sitzung des Editors merkt sich, was er hält, und beendet es, wenn er geht. Ein Test
  lässt den Editor mitten in einer Note verschwinden

## Offene Punkte

- Das Rezept lief noch nicht unter Windows
- Ohne Editor zeigt die DAW ein neues Programm, und der Klang von davor spielt weiter
