<!--
@license
Copyright (c) Audanika. All Rights Reserved.

Use of this source code is governed by terms that can be
found in the LICENSE file in the root of this package.
-->

# Ein Ton verlässt einen MIDI-Ausgang einmal

## Motivation

- Ein Editor spielt die MIDI-Ausgänge seines Plugins von mehreren Stellen aus,
  etwa einen Arpeggiator und ein Keyboard an einem Ausgang
- Spielten beide dieselbe Taste, bekam die Spur hinter dem Ausgang zwei Noten,
  und das erste Note-off beendete beide

## Strategie

- Eine Nachricht nennen lassen, wer sie spielt, und sonst nichts ändern: Eine,
  die niemanden nennt, geht hinaus wie bisher
- Die Regeln nehmen, die `aud_audio_graph` für die Eingänge eines Knotens hat,
  je Ausgang ein Satz. Sie kennen keinen Graphen
- Eine Nachricht zählen, wenn sie klingt, und nicht, wenn sie ankommt, denn ein
  Editor sendet voraus

## Quellen an einem Ausgang

- `AudShellMidi.source` ist eine Zahl von 0 bis 63 und zählt zusammen mit einem
  `port`
- Von einem Ton geht das erste Note-on hinaus und das letzte Note-off, jedes zu
  seiner Zeit. Das Note-off einer Quelle, die den Ton nicht hält, entfällt,
  solange eine andere ihn hält
- All Notes Off und seine Verwandten beenden ihren Kanal für jede Quelle; alles
  andere geht hinaus, wie es kommt
- `AudShellPortRetrigger` sagt je Kanal, ob ein Note-on dazwischen den Ton neu
  anschlägt. Es reist mit dem MIDI und gilt deshalb ab seinem Platz
- `AudShellWelcome.mergesSources` sagt einem Editor, dass die Shell die Quelle
  weitergibt

## Im Kern

- `EditorMidi` hält je Ausgang eine Tabelle von 256 Halten, 2 KB, angelegt mit
  dem Platz der Ausgänge. In einem Block wird nichts angelegt
- Die Regeln stehen zwischen den fälligen Nachrichten und den Noten, die der
  Kern je Ausgang verfolgt. Geht der Editor, endet dort, was einen Ausgang
  verlassen hat, einmal
- Der nächste Editor findet nichts gehalten und jeden Kanal neu anschlagend
- Ein Host darf eine Nachricht ablehnen, wenn seine Liste voll ist, und bekommt
  sie mit dem nächsten Block wieder. Die Regeln zählen eine Nachricht erst, wenn
  alles angenommen ist, was für sie hinausgeht. Wird ein Ton neu angeschlagen,
  kann das Note-off mit einem Block hinausgehen und das Note-on mit dem nächsten;
  keines wird zweimal gesendet

## Aktualisierte Abhängigkeiten

- `aud_audio_graph` hat die Regeln in einem eigenen Header,
  `aud_graph_note_merge_rules.hpp`

## Ergebnis

- Sieben neue Tests spielen Ausgänge aus mehreren Quellen, sofort und mit
  Zeiten, in Blöcken von 64 und 1.000 Frames, auch unter dem Thread-Sanitizer
- Vier weitere lehnen Nachrichten ab: Ein Host ohne Platz bekommt dieselben Noten
  in derselben Reihenfolge wie einer mit Platz, über 20.000 zufällige Nachrichten
  von vier Quellen

## Offene Punkte

- Ein Ausgang zählt nur, was seine Quelle nennt. Ein Editor, der an einem
  Ausgang beides sendet, kann einen Ton weiterhin verdoppeln
- Ein Ausgang führt 256 Halte. Ein Note-on darüber hinaus wird abgelehnt und in
  `AudShellMidiStatus.refused` gezählt
- „MIDI Out“ hat keine Quellen
