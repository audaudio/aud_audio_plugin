<!--
@license
Copyright (c) Audanika. All Rights Reserved.

Use of this source code is governed by terms that can be
found in the LICENSE file in the root of this package.
-->

# Die Node-Pakete aller Rezepte linken

## Motivation

- Ein Plugin kompiliert seine Node-Pakete nach den Rezepten in
  `scripts/plugin-build.js`, nicht mit den Build-Hooks der Pakete. Beide Listen
  von Quellen müssen übereinstimmen, und nichts hat das geprüft
- `aud_dsp_effects` 1.1 brachte einen Chorus. Sein moduliertes Delay liegt in
  zwei neuen Dateien, `FunctionTable.cpp` und `ModulatedDelay.cpp`; der Hook
  nennt sie, das Rezept nannte sie nicht
- Ein Plugin mit den Effekten ließ sich deshalb nicht linken: Acht Symbole von
  `ModulatedDelay` waren offen. Die Tests des Pakets selbst waren grün, denn sie
  nehmen den Hook

## Strategie

- Das Rezept so ergänzen, dass es zu jeder Version des Pakets passt
- Prüfen, was eine Shell tut: die Pakete aller Rezepte kompilieren und linken
- Diesen Test mit `dart test` ausführen, damit jeder Commit und jede neue
  Version einer Abhängigkeit durch ihn geht

## Das Rezept

- Das Rezept von `aud_dsp_effects` nimmt jede C++-Datei der mitgelieferten
  Ordner `dunne_audio_kit` und `freeverb` statt einer Liste von Namen
- Versionen vor 1.1 haben die beiden Dateien nicht; sie bauen wie zuvor
- Quellen, Includes und Flags sind sonst gleich

## Der Test

- `test/native/aud_plugin_packages_test.cpp` ist ein Programm mit dem Graphen
  und den Paketen aller Rezepte, kompiliert mit den Flags des jeweiligen Rezepts.
  Fehlt eine Quelle, bleibt ein Symbol offen, und der Test linkt nicht
- Danach registriert er die Pakete bei einem Graphen und sucht einen Knoten von
  jedem
- Mit dem alten Rezept scheiterte er an den acht Symbolen von `ModulatedDelay`
- Der Test nimmt die Rezepte aus `plugin-build.js`: Ein neues Rezept gehört ohne
  weitere Zeile dazu
- Der erste Lauf kompiliert den Sampler und QuickJS und dauert auf Apple Silicon
  etwa 20 Sekunden, spätere nehmen die Objekte aus dem Cache

## Ausgeführt von dart test

- `test/scripts/test_native_test.dart` startet `scripts/test-native.js` auf macOS
  und Windows. Vorher liefen die nativen Tests nur von Hand
- `aud_dsp_sampler`, `aud_dsp_effects` und `aud_audio_script` sind jetzt
  Dev-Abhängigkeiten, denn der Test braucht ihre Quellen. Ein Paket mit einem
  neuen Rezept kommt dazu; ohne das nennt der Test das Paket, das ihm fehlt
- Wer dieses Paket nutzt, bekommt sie nicht

## Offene Punkte

- Unter Windows lief der Test noch nicht
- Die Specs von `plugin-build.js` laufen weiter nur mit `node --test`
