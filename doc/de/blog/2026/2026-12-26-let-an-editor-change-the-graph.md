<!--
@license
Copyright (c) Audanika. All Rights Reserved.

Use of this source code is governed by terms that can be
found in the LICENSE file in the root of this package.
-->

# Ein Editor ändert den Graphen seiner Instanz

## Motivation

- Ein Editor konnte die Parameter setzen, die ein Host zeigt, und ein Preset
  wählen. Der Graph selbst stand mit dem Öffnen der Instanz fest
- Editoren mit den Seiten einer App brauchen vom ersten Tag an mehr: das Tempo,
  Noten zu einer genauen Zeit, längere Einstellungen
- App und Plugins hatten keinen gemeinsamen Ort für die Inhalte des Nutzers

## Strategie

- Eine neue Nachricht, `graph`, mit Arten darin, statt einer je Änderung
- Alles wächst in einer Version des Protokolls, 4; ältere Editoren und Plugins
  arbeiten weiter
- Eine Instanz, die niemand geändert hat, schreibt den Zustand wie immer

## Der Graph

- `GraphSession` nimmt die Nachrichten eines Editors und antwortet: mit dem
  Dokument, dem Ergebnis einer Änderung, ihrer Übernahme, Nachrichten von Knoten.
  Sie läuft auf dem Kontroll-Thread
- `AudShellGraph.link` gibt einem `AudRemoteGraph` den Weg über die Verbindung
- Andere Editoren, und einer, dessen Host ein Preset wählt, bekommen das Dokument
  neu
- Ein Knoten hinter einem Parameter des Hosts lässt sich nicht entfernen. Eine
  Änderung eines solchen Parameters erreicht auch den Host, der sonst den alten Wert
  zurückbrächte
- Unter iOS wird eine Änderung, die Speicher braucht, unterhalb einer Reserve
  abgelehnt, 64 MB ohne andere Angabe

## Der Zustand

- Ein geänderter Graph steht mit seinem Dokument im Zustand, als Schema 2. Jeder
  andere Zustand behält Schema 1
- Ein danach gewähltes Preset geht an die Knoten, die noch da sind

## Zeit, Noten, Einstellungen

- `AudShellTransport`: Tempo, Beat und Sample-Position des Graphen, zehnmal je
  Sekunde und bei jeder Änderung
- `AudShellMidi` mit `at` wartet auf sein Sample; höchstens 1.024 Nachrichten,
  höchstens zehn Sekunden. Mit `hostOnly` lässt es den Graphen aus
- Geht ein Editor, entfällt erst, was wartet, dann enden seine Noten
- Einstellungen dürfen 4 MB haben

## Der Eingang und der gemeinsame Ordner

- `inputs` in `plugin.json` gibt dem Graphen einen Eingangsbus
- `shared:<path>` führt in den Container der App-Gruppe oder in einen Ordner unter
  %LOCALAPPDATA%. `AudSharedFolder` gibt einer App denselben Pfad

## Nachweis

- Der Graph ändert sich allein durch Text, während ein Thread rendert, unter dem
  Thread- und dem Adress-Sanitizer
- Eine auf ein Sample gelegte Note kommt dort an, mit Blöcken von 64, 512, 1.000 und
  1.001 Frames
- Ein Test mit einem Editor und einem Audio-Thread fand, dass die Übergabe zwischen
  zwei Editoren eine Note doppelt beendete; das ist behoben

## Offene Punkte

- Die Windows-Teile sind noch nicht übersetzt
- Die Speicherreserve ist auf keinem iPad gemessen
