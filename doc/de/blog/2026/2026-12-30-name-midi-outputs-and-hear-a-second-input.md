<!--
@license
Copyright (c) Audanika. All Rights Reserved.

Use of this source code is governed by terms that can be
found in the LICENSE file in the root of this package.
-->

# MIDI-Ausgänge benennen und einen zweiten Eingang hören

## Motivation

- Ein Plugin hatte einen MIDI-Ausgang. Ein Editor, der viele Stimmen spielt,
  konnte sie dem Host nicht einzeln geben, sodass jede auf ihrer eigenen Spur
  landet
- Was ein Host in das Plugin sendete, erreichte den Graphen und nie den Editor:
  Eine Spur konnte den Editor nicht spielen
- 1.024 Nachrichten eines Editors konnten auf ihre Zeit warten, die Hälfte davon
  für das Ende von Noten. Was darüber lag, ging verloren, und der Editor erfuhr es
  nicht

## Strategie

- Ein Ausgang ist eine Zahl: 0 ist „MIDI Out“, 1 bis 255 sind die weiteren. Ein
  Host zählt sie einmal, ihre Zahl steht deshalb in `plugin.json`; nur ihre Namen
  wandern
- Was einen Ausgang nennt, geht nur an den Host und lässt den Graphen in Ruhe
- Der zweite Eingang liegt auf der Uhr des Graphen, wie die Zeiten eines Editors.
  Eine Antwort, die zur Zeit ihrer Ursache eine feste Zahl addiert, hält den
  Rhythmus

## Die Ausgänge

- `"midiPorts"` in `plugin.json`, von 0 bis 255
- `Ports` behält ihre Namen: auf 127 Einheiten UTF-16 zwischen zwei Zeichen
  gekürzt, „Port 12“ für einen ohne. Es sagt, ob sich ein Name geändert hat, und
  nur dann sagt eine Shell es ihrem Host
- Der Zustand bekommt den Schlüssel `"ports"`, sobald ein Name nicht mehr der
  Standard ist. Ohne ihn ist er Byte für Byte, was er war, und ein Plugin von
  vorher übergeht ihn
- `AudShellPortNames` benennt alle, `AudShellMidi.port` spielt einen

## Der Platz

- 1.024 Plätze ohne weitere Ausgänge, mit ihnen 256 für jeden, 16.384 bei 64. Die
  Hälfte bleibt für das, was eine Note beendet oder das Pedal hebt
- Aus der sortierten Liste wurde ein Heap: Eine Nachricht außer der Reihe
  verschiebt nicht mehr alles hinter ihr, und kein Block verschiebt den Rest
- Die Noten, die ein Editor hält, sind je Ausgang bekannt. Geht der Editor, enden
  sie dort, wo sie klingen
- Ein Host, dessen Liste voll ist, bekommt den Rest mit den nächsten Blöcken, in
  seiner Reihenfolge: Keine Note verliert ihr Ende
- `AudShellMidiStatus` zählt, was abgelehnt wurde, was zu spät kam und was vom
  zweiten Eingang verloren ging, höchstens zehnmal in der Sekunde

## Der zweite Eingang

- `"remoteInput"` gibt ihm seinen Namen. `Engine::pushRemote` nimmt seine Events
  auf dem Realtime-Thread, der Control-Thread reicht sie weiter, sobald er
  aufwacht, nicht in seiner Runde von 33 ms
- `AudShellRemoteMidi` trägt jede Nachricht mit der Sample-Position, an der sie
  ankam, ganze Blöcke auf einmal und nach der Zeit: Ein Host übergibt Controller vor
  Noten

## Nachweis

- Eine zufällige Folge von Nachrichten verlässt den Heap in der Reihenfolge der
  Liste, in Blöcken von 64 und von 1.000 Frames
- 64 Ausgänge nehmen je hundert Controller mit einer Zeit und lehnen keinen ab
- Die Tests mit Threads bestehen unter dem ThreadSanitizer, den
  `node scripts/test-native.js --tsan` jetzt startet

## Offene Punkte

- `AudShellMessage` ist versiegelt: Ein Editor, der über jede Art verzweigt,
  bekommt drei weitere
- Ein Editor fragt die Begrüßung, bevor er einen Ausgang nutzt. Eine Instanz einer
  älteren Version würde die Nachricht in ihrem Graphen spielen
