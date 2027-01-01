<!--
@license
Copyright (c) Audanika. All Rights Reserved.

Use of this source code is governed by terms that can be
found in the LICENSE file in the root of this package.
-->
# Standardnamen der Ports, die in der Reihenfolge bleiben

## Motivation

- Ein Plugin mit weiteren MIDI-Ausgängen bietet sie unter Standardnamen an, bis
  ein Editor sie benennt. Das waren „Port 1“, „Port 2“ bis „Port 64“
- Eine DAW kann ihre Liste der Eingänge nach Namen sortieren. Dann steht
  „Port 10“ zwischen „Port 1“ und „Port 2“, und der gesuchte Ausgang ist schwer
  zu finden
- Außerdem setzten sich die Standardnamen in Projekten fest. Hatte ein Editor
  auch nur einen Ausgang benannt, enthielt der Zustand die Namen aller Ausgänge,
  auch die Standardnamen, und kein späterer Standard erreichte ein solches
  Projekt

## Strategie

- Nullen vor die Nummer setzen, damit die Reihenfolge nach Namen die der
  Ausgänge ist
- Die Anzahl der Ausgänge bestimmt, wie viele Stellen es sind, denn die
  Konfiguration erlaubt bis zu 255
- Standardnamen gehören nicht in den Zustand: Was niemand benannt hat, muss
  niemand aufbewahren
- Das Format des Zustands und das Protokoll des Editors bleiben, wie sie sind

## Die Namen

- `Ports::defaultName` gibt der Nummer so viele Stellen, wie die Anzahl der
  Ausgänge hat, mindestens zwei

| Ausgänge | Erster | Letzter |
| --- | --- | --- |
| 9 | Port 01 | Port 09 |
| 64 | Port 01 | Port 64 |
| 99 | Port 01 | Port 99 |
| 100 | Port 001 | Port 100 |
| 255 | Port 001 | Port 255 |

- Die Funktion ist nicht mehr statisch, weil sie die Anzahl der Ausgänge kennen
  muss
- Ein Editor, der einen leeren Namen schickt, bekommt weiterhin den
  Standardnamen dieses Ausgangs

## Der Zustand

- `Ports::saved` schreibt einen Ausgang mit Standardnamen als leeren Text:
  `["Bass", "Drums", ""]` statt `["Bass", "Drums", "Port 3"]`
- `Ports::restore` machte aus einem leeren Text schon bisher den Standardnamen.
  Auch ein Plugin, das vor dieser Änderung gebaut wurde, liest also die neuen
  Zustände und zeigt seine eigenen Standardnamen
- Eine Instanz, in der kein Ausgang einen eigenen Namen hat, schreibt weiterhin
  keine Liste
- Bekommt ein Plugin später mehr Ausgänge, zeigt ein Projekt eine einzige Art
  von Standardnamen, keine Mischung aus zwei und drei Stellen

## Ergebnis

- Neue native Tests prüfen die Stellen bei 9, 64, 99, 100 und 255 Ausgängen, die
  Reihenfolge nach dem Sortieren, einen Zustand mit unbenannten Ausgängen und
  einen mit alten Standardnamen
- Alle 185 nativen Tests bestehen unter Windows

## Offene Punkte

- Ein Zustand, der für einen Ausgang schon „Port 3“ enthält, behält diesen
  Namen. Jemand könnte ihn gewählt haben, deshalb wird er nicht umgeschrieben
- Auf einem Mac sind die Tests noch nicht gelaufen
