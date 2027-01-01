<!--
@license
Copyright (c) Audanika. All Rights Reserved.

Use of this source code is governed by terms that can be
found in the LICENSE file in the root of this package.
-->

# Sechzehn Audio-Eingänge für ein Plugin

## Motivation

- Ein Plugin mit einem Audio-Eingang kann aufnehmen, was ein Host schickt. Mit
  einem Stereo-Eingang nimmt es eines nach dem anderen auf
- Mehrere Mikrofone eines Instruments oder mehrere Instrumente, die zusammen
  spielen, gehören in eine Aufnahme, die für alle am selben Frame beginnt
- In einem Host schaltet der Benutzer die Eingänge eines Plugins an und aus. Der
  Editor des Plugins wusste nicht, welche an sind, und konnte nicht sagen, warum
  einer still ist

## Strategie

- `inputs` in `plugin.json` zählt bis sechzehn. Die Zahl steht fest, denn ein Host
  zählt die Eingänge, bevor er einen Zustand lädt
- Eingang n des Plugins ist der Eingangsbus n - 1 seines Graphen. Dazwischen ist
  nichts, das sie vertauschen könnte
- Der Kern setzt Stille ein, wo ein Host nichts bringt, damit der Graph weiter alle
  seine Eingänge bekommt oder keinen
- Ein Projekt, das mit weniger Eingängen gespeichert wurde, muss sich öffnen lassen
- Der Editor erfährt, was der Host eingeschaltet hat, und nicht mehr. Ob Ton
  ankommt, zeigt der Pegel eines Eingangs und keine Vermutung des Plugins

## Der Render-Aufruf

```cpp
EngineBlock block;
block.inputs = channels;  // Eingang b hat channels[2 * b] und channels[2 * b + 1]
block.numInputs = 16;
```

- Ein leerer Kanal ist Stille, ebenso jeder Eingang ab `numInputs`
- `numInputs` ist von sich aus 1, eine Shell mit einem Eingang bleibt also, wie sie
  ist
- Ein Puffer mit Nullen dient allen stillen Eingängen. Er bekommt seine Größe mit dem
  Graphen; `render` belegt keinen Speicher

## Projekte mit weniger Eingängen

- Das Dokument eines Plugins darf weniger Eingänge nennen, als das Plugin hat, und
  zwar die ersten. Das Dokument in einem Zustand darf es auch
- Ein Host stellt oft den Zustand wieder her, der schon spielt, etwa wenn der
  Benutzer etwas anderes rückgängig macht. Die Engine vergleicht die beiden Dokumente
  und lässt den Graphen dann in Ruhe. Eines mit einem Eingang und dasselbe mit
  sechzehn unterscheiden sich im Text, deshalb werden die Eingänge vor dem Vergleich
  ergänzt. Ohne das hätte jedes Rückgängig abgeschnitten, was klingt

## Was der Editor erfährt

- Das Protokoll steht bei Version 7. Die Begrüßung sagt, wie viele Eingänge es gibt
  und welche an sind: `AudShellWelcome.audioInputs` und `audioInputsOn`
- `AudShellAudioInputs` folgt einmal hinter der Begrüßung, damit keine Änderung
  dazwischen verloren geht, und danach, wenn sich etwas geändert hat, höchstens
  zehnmal in der Sekunde. Sechzehn Schalter nacheinander sind ein oder zwei
  Nachrichten
- Die Shell gibt der Sitzung eine atomare Zahl mit einem Bit je Eingang
  (`GraphSession::watchInputs`), und nur für einen Editor der Version 7. Ein älterer
  beendet seine Verbindung bei einer Nachricht, die er nicht kennt

## Aktualisierte Abhängigkeiten

- `aud_audio_graph` lädt ein Dokument mit weniger Eingängen, als der Graph hat
- Seit dessen Version 1.7.1 spielt ein verspätetes Ereignis vor einem ohne Zeit. Ein
  Test hier erwartete die andere Reihenfolge und wurde geändert

## Ergebnis

- Neue native Tests: jeder der sechzehn Eingänge an seinem Bus, Stille für das, was
  fehlt, ein Projekt mit einem Eingang, zweimal wiederhergestellt, die Nachricht und
  ihr Takt, ein Rekorder an den Eingängen 3, 5 und 16
- Alle nativen Tests bestehen, auch unter ThreadSanitizer

## Offene Punkte

- Ein Projekt, das mit sechzehn Eingängen gespeichert wurde, öffnet sich nicht in
  einer älteren Version des Plugins mit einem: Die spielt ihren eigenen Graphen und
  behält den gespeicherten
- Die Namen der Eingänge gehören der Shell; ein Editor kann sie nicht ändern
- Unter Windows ist davon noch nichts gelaufen
