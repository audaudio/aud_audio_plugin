<!--
@license
Copyright (c) Audanika. All Rights Reserved.

Use of this source code is governed by terms that can be
found in the LICENSE file in the root of this package.
-->

# Ein Editor spielt jeden Eingang eines Knotens

## Motivation

- Ein Editor spielt einen Knoten seines Graphen allein, etwa um einen Klang zu
  probieren. Er erreichte nur den ersten Event-Eingang und nur den nächsten
  Block
- Ein Knoten, der mehrere Quellen zusammenführt, unterscheidet sie an ihrem
  Eingang. Und was ein Sequencer spielt, muss vor seiner Zeit los, denn der Weg
  von einem Prozess zum anderen dauert, so lange er dauert

## Strategie

- Der vorhandenen Nachricht Felder geben und keinen zweiten Weg zu spielen
- Dem Editor sagen, was die Instanz kann, damit er fragt, bevor er sich darauf
  verlässt
- Wenn der Editor geht, beenden, was er gespielt hat, und sonst nichts

## Die Nachricht `midi`

- `port` nennt den Event-Eingang, `at` eine Sample-Position der Instanz, `event`
  eine Id. Ohne sie spielt sie den ersten Eingang im nächsten Block, wie bisher
- `cancel` nimmt zurück, was wartet: unter einer Id, von einem Knoten oder
  beides
- `closeNotes` beendet, was an einem Eingang klingt, gleich wer ihn spielt
- Jedes Dokument, das die Instanz sendet, sagt `playsInputs: true`. Ein Editor,
  der das dort nicht findet, spielt wie bisher

## Wenn der Editor geht

- Die Sitzung verfolgt jede Note nach Knoten, Eingang, Kanal und Taste: ob sie
  klingt, und was auf seine Zeit wartet (`PlayedNote`)
- Jede Sitzung hat einen Bereich von Ids für das MIDI ihres Editors. Ein Aufruf
  nimmt alles zurück, was er vorausgeschickt hat, und nichts von anderen
- Eine Note, die dann klingt, bekommt ihr Note-off, an ihrem Eingang. Eine, die
  nie klang, bekommt keines, denn jemand anderes hält vielleicht dieselbe Taste
- Der Control-Thread kennt die Zeit nur auf einen Block genau. Wo offen bleibt,
  ob eine Note klingt, zählt sie als klingend
- Sie schließt die Eingänge nicht: Der Host oder ein anderer Editor spielt sie
  vielleicht auch

## Aktualisierte Abhängigkeiten

- `aud_audio_graph` schließt die Noten eines Eingangs (`aud_graph_close_notes`),
  nimmt einen Bereich von Ids auf einmal zurück (`aud_graph_cancel_ids`) und
  auch ein Event, das zusammen mit seiner Rücknahme ankam

## Ergebnis

- Zehn neue Tests spielen einen Knoten mit acht Eingängen über den Text des
  Protokolls, auch unter dem Thread-Sanitizer: Jede Note endet einmal, und nach
  dem Editor klingt nichts

## Offene Punkte

- Was ein Editor an den MIDI-Ausgang des Hosts sendet, nennt noch keine Quelle
