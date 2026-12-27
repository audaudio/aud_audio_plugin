<!--
@license
Copyright (c) Audanika. All Rights Reserved.

Use of this source code is governed by terms that can be
found in the LICENSE file in the root of this package.
-->

# Knoten, die mit ihrem Editor gehen

## Motivation

- Ein Editor legt Knoten für sich an: einen Rekorder, während der Nutzer
  aufnimmt, einen Sampler, während er ein Sample ausprobiert. Sie standen im
  Graphen der Instanz wie jeder andere
- Ein Projekt, das in dem Moment gespeichert wurde, enthielt sie. Eines, das
  mitten in einer Aufnahme gespeichert wurde, nannte deren Datei und lud nicht
  auf einem anderen Rechner, auf dem ihr Ordner fehlt
- Schloss das Fenster gerade dann, blieben sie: Der Code eines Editors erfährt
  nicht immer, dass er endet. Ein Rekorder schrieb dann noch Minuten weiter

## Strategie

- Der Editor sagt, welche Knoten vorübergehend sind (`aud_audio_graph` 1.5), und
  das Plugin macht den Rest: Nichts hängt an den letzten Worten eines Editors
- Für das Projekt, die Presets und den Host ist ein solcher Knoten nicht da

## Die Sitzung

- `GraphSession` merkt sich die vorübergehenden Knoten, die ihr Editor angelegt
  hat, und entfernt sie in ihrem Destruktor, in einer Transaktion, gleich
  nachdem sie die gehaltenen Noten beendet hat
- Sie kennt sie an ihren Handles: Ein Knoten, der inzwischen die Id eines
  solchen trägt, etwa aus einem anderen Projekt, bleibt
- Jedes `document` nennt die vorübergehenden Knoten, ein Editor kennt also die
  eines anderen

## Die Engine

- Änderungen an vorübergehenden Knoten machen einen Graphen nicht zu einem
  bearbeiteten. Ein Projekt, das nur mit Presets gespielt wurde, bleibt ohne
  eigenen Graphen
- Ein Projekt, dessen Graph nicht lud, behält ihn, auch wenn ein Editor dem
  Graphen, der stattdessen spielt, einen Knoten hinzufügt. Bisher ersetzte ihn
  der erste Knoten eines Editors
- Ein Preset erreicht einen vorübergehenden Knoten nicht und zählt ihn nicht
  mit: `takesPreset` und `hasOwnNodes` übergehen ihn

## Die Shells

- `EditObserver.edited` kommt nur noch, wenn sich das Projekt ändert. Für
  vorübergehende Knoten gibt es `temporarilyEdited`: Solange sie da sind, kann
  die Latenz eine andere sein

## Ergebnis

- Native Tests nehmen mit dem echten Rekorder auf. Ein Projekt, das während der
  Aufnahme gespeichert wird, enthält weder Rekorder noch Datei und lädt ohne den
  Ordner; endet die Sitzung, ist der Knoten weg und die Datei vollständig

## Offene Punkte

- Solange der Host keinen Block rechnet, schließt der Rekorder seine Datei erst
  mit dem nächsten
- Ein anderer Zustand des Projekts ersetzt den ganzen Graphen, eine laufende
  Aufnahme mit ihm
