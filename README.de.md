# aud_audio_plugin

[English](README.md) | Deutsch

[![CI](https://github.com/audaudio/aud_audio_plugin/actions/workflows/quick_check.yaml/badge.svg)](https://github.com/audaudio/aud_audio_plugin/actions/workflows/quick_check.yaml)

Formatneutraler Kern der Plugin-Shells der Audanika Audio Engine: Engine
über dem Headless Host, Plugin-Konfiguration, Presets, Zustand, MIDI und
Transport. Läuft auf macOS, iOS und Windows.

## Motivation

Eine Plugin-Shell verpackt die Engine in ein Plugin-Format. Alles, was
nicht vom Format abhängt — die Engine über dem Headless Host, die
Plugin-Konfiguration, Presets und Zustand, das MIDI und der Transport eines
Hosts, die Orte des Contents und der Build der Node-Pakete — müsste sonst
pro Shell neu geschrieben werden. Dieses Paket hält es einmal, damit jede
Shell den Graphen einer App gleich spielt und eine Shell nur noch das
Format beisteuert.

## Installation

Das Paket ist nicht auf pub.dev veröffentlicht; binde es über seine
Git-Tags ein:

```yaml
dependencies:
  aud_audio_plugin:
    git:
      url: git@github.com:audaudio/aud_audio_plugin.git
      tag_pattern: "{{version}}"
    version: ^0.1.0
```

## Verwendung

Der Dart-Teil ist das Shell-Protokoll zwischen einem Plugin und seinem
Editor: die Nachrichten (`AudShellMessage`) und ihre Rahmung
(`AudShellCodec`).

```dart
import 'dart:typed_data';

import 'package:aud_audio_plugin/aud_audio_plugin.dart';

Future<void> main() async {
  // The editor introduces itself; the message travels as one frame.
  const hello = AudShellHello(token: 'abc', instance: 0, pid: 4711);
  final frame = AudShellCodec.encode(hello);
  print(frame.length);

  // The plugin's end decodes the bytes, in whatever chunks they arrive.
  final chunks = [frame.sublist(0, 7), frame.sublist(7)];
  final messages = await Stream<Uint8List>.fromIterable(
    chunks,
  ).transform(AudShellCodec.decoder()).toList();
  print(messages);
}
```

Es gibt aus:

```text
70
[AudShellHello({type: hello, instance: 0, token: abc, pid: 4711, version: 7})]
```

Ein Editor ändert den Graphen seiner Plugin-Instanz mit den Aufrufen, die eine App
für ihren eigenen Graphen nutzt, sobald die Begrüßung Version 4 des Protokolls
nennt:

```dart
final graph = await AudRemoteGraph.open(AudShellGraph.link(messages, send));
```

- `AudShellTransport` nennt dem Editor Tempo, Beat und Sample-Position des
  Graphen, solange seine Ansicht offen ist, und die ganze Zeit einem Editor, der ohne
  Ansicht bleibt
- `AudShellMidi` spielt mit `at` an einer solchen Sample-Position und mit
  `hostOnly` nur am MIDI-Ausgang des Hosts
- Ein Plugin kann bis zu 255 MIDI-Ausgänge hinter „MIDI Out“ haben, `midiPorts`
  seiner Begrüßung: `AudShellPortNames` benennt sie, `AudShellMidi.port` spielt
  einen, den nur der Host hört
- `AudShellRemoteMidi` bringt, was an einem zweiten MIDI-Eingang des Plugins
  ankam, jede Nachricht mit ihrer Sample-Position; der Graph bekommt nichts davon
- `AudShellMidiStatus` zählt das MIDI, das keinen Platz fand oder zu spät kam
- Mehrere Quellen eines Editors dürfen einen solchen Ausgang spielen, etwa ein
  Arpeggiator und ein Keyboard: Mit `AudShellMidi.source`, 0 bis 63, geht ein Ton,
  den mehr als eine von ihnen spielt, einmal hinaus, mit dem ersten Note-on und dem
  letzten Note-off, jedes zu seiner Zeit. `AudShellPortRetrigger` sagt je Kanal, ob
  ein Note-on dazwischen ihn neu anschlägt, wie es ohne die Nachricht geschieht. Für
  einen Ausgang alles mit einer Quelle senden oder nichts, und nur, wenn
  `mergesSources` der Begrüßung wahr ist
- Mit `"editorLifetime": "instance"` in `plugin.json` bleibt der Editor ohne Ansicht
  (`editorStays` der Begrüßung); er beantwortet `AudShellHide` mit `AudShellHidden`
- Ein Plugin kann bis zu sechzehn Stereo-Eingänge haben (`inputs` in `plugin.json`),
  die Eingangsbusse des Graphen: Ein Rekorder, den der Editor anlegt, nimmt acht von
  ihnen in einer Aufnahme auf, alle vom selben Frame an. Ab Version 7 sagt die
  Begrüßung, wie viele es sind und welche der Host eingeschaltet hat (`audioInputs`,
  `audioInputsOn`), und `AudShellAudioInputs` meldet, wenn sich das ändert. Ein Eingang,
  der aus ist, ist Stille; einer, der an ist, muss keinen Ton führen
- `graph.sendMidi` spielt einen Knoten allein, ohne dass der Host oder ein anderer
  Knoten es hört: jeden seiner Event-Eingänge, an einer Sample-Position, unter einer
  Id, mit der `graph.cancel` es zurücknimmt; `graph.closeNotes` beendet, was an einem
  Eingang klingt. Was gehalten wird, endet mit der Verbindung des Editors, jede Note
  an ihrem Eingang, und was vorausgeschickt war, klingt nicht mehr
- Einen Knoten, den ein Editor nur für sich braucht, etwa einen Rekorder oder eine
  Vorschau, legt er mit `graph.createNode(..., isTemporary: true)` an: Kein Projekt
  enthält ihn, der Graph gilt seinetwegen nicht als geändert, und er geht mit der
  Verbindung des Editors, auch wenn das Fenster schließt, ohne dass der es erfährt
- `AudShellSettings` fasst 4 MB; Plugins vor Version 4 behalten 256 KB
- `AudSharedFolder.path` gibt einer App den Ordner, den ihre Plugins unter
  `shared:<path>` finden

## Grenzen

- Kein eigenes Plugin-Format: eine Shell wie ein VST3- oder AUv3-Wrapper
  setzt das Format auf diesen Kern
- Der C++-Kern baut nur auf macOS, iOS und Windows
- Das Dart-Paket enthält nur das Shell-Protokoll, nicht die Engine; die
  Engine erreicht man über den Build des C++-Kerns einer Shell

- Die Knoten hinter den Parametern, die ein Host zeigt, lassen sich anders
  verbinden, aber nicht entfernen
- Ein Graph, den ein Editor geändert hat, nimmt ein Preset ganz oder gar nicht. Er
  nimmt keines, wenn Knoten des Presets fehlen und andere da sind. Vorübergehende
  Knoten zählen dabei nicht, und kein Preset erreicht sie
- Die Zahl der Audio-Eingänge steht in `plugin.json` fest, denn ein Host zählt sie,
  bevor er einen Zustand lädt, und ihre Namen gibt ihnen die Shell. Ein Projekt, das
  mit weniger Eingängen gespeichert wurde, lädt, und seine Eingänge sind die ersten;
  eine ältere Version des Plugins mit weniger Eingängen lehnt den Graphen eines neueren
  Projekts ab, behält ihn und spielt ihren eigenen
- Die Zahl der MIDI-Ausgänge steht in `plugin.json` fest; ein Editor fragt die
  Begrüßung nach ihr, denn ein Plugin vor Version 5 des Protokolls würde eine
  Nachricht für einen Ausgang in seinem Graphen spielen
- 1.024 Nachrichten eines Editors warten auf ihre Zeit, oder 256 je weiterem
  Ausgang; die Hälfte der Plätze ist für das Ende von Noten
- Was in der Liste eines Hosts in einem Block keinen Platz hat, kommt mit dem
  nächsten, in seiner Reihenfolge
- Ein anderer Zustand des Projekts ersetzt den ganzen Graphen und mit ihm die
  vorübergehenden Knoten; der Zustand, der schon spielt, lässt sie stehen
- Änderungen dürfen ein Graph-Dokument auf 12 MB bringen; unter iOS wird eine
  Änderung, die einen Knoten anlegt oder einen Text setzt, abgelehnt, wenn weniger
  als `memoryReserveMB` Speicher frei ist
- Ein Projekt, dessen Graph nicht lädt, etwa weil eine Datei fehlt, spielt den
  Graphen des Plugins mit dem Preset und behält seinen eigenen; eine Änderung
  oder ein anderes Preset ersetzt ihn

## Dokumentation

- [Plugin-Konfiguration](doc/plugin-config.md): `plugin.json`, das
  Graph-Dokument, Presets und der Zustand einer Instanz
- [Guides](doc/guides/): Entwicklungs-, Code-, Test- und
  Dokumentationsleitfäden
- [Blog](doc/de/blog/): die Beiträge zu den Änderungen des Pakets

## Funktionsweise

- **C++-Kern (`src/`, Namespace `aud_plugin`).** Die Engine über dem
  Headless Host von `aud_audio_graph` mit ihrem Control-Thread, dem
  lock-freien Parameter-Ring, Presets, den Wartezeiten beim
  Offline-Rendering und den Diagnosen des Graphen mit dem Verbrauch des
  Sample-Caches im Log (`aud_plugin_engine`); `plugin.json`, das
  Graph-Dokument, die Presets und der Zustand einer Instanz
  (`aud_plugin_settings`, siehe [doc/plugin-config.md](doc/plugin-config.md));
  der Graph in den Händen eines Editors (`aud_plugin_graph`), das MIDI des Editors
  mit seinen Zeiten und Ausgängen (`aud_plugin_editor_midi`), die Namen der
  MIDI-Ausgänge (`aud_plugin_ports`) und was am zweiten MIDI-Eingang ankommt
  (`aud_plugin_remote`);
  das MIDI eines Hosts als UMP-Events (`aud_plugin_midi`) und sein Transport
  als der des Graphen (`aud_plugin_transport`); die Orte des Contents rund um
  das Bundle eines Plugins und das Log des Systems (`aud_plugin_bundle`); die
  Node-Pakete eines Builds (`aud_plugin_packages`). macOS, iOS und Windows.
- **Build (`scripts/plugin-build.js`).** Ein Node-Modul, das das Build-Tool
  einer Shell über die Package-Config lädt: die Quellen des Kerns, die
  Rezepte, die die Node-Pakete `aud_dsp_sampler`, `aud_dsp_effects`,
  `aud_audio_script` und `aud_audio_file`, den Rekorder eines Plugins mit
  Eingang, aus ihren Quellen kompilieren (build-001), die
  generierte Registrierung der Pakete, Flags und ein Compile-Cache, der von
  Quellen, Flags und Headern abhängt. Ein nativer Test linkt die Pakete
  aller Rezepte, sodass eine Quelle, die einem Rezept fehlt, hier auffällt.
- **Dart (`lib/`).** Die Nachrichten des Shell-Protokolls zwischen einem
  Plugin und seinem Editor (`AudShellMessage`) und ihre Rahmung
  (`AudShellCodec`).

Der Build einer Shell definiert `AUD_PLUGIN_LOG_SUBSYSTEM` (ihre Bundle-ID),
`AUD_PLUGIN_LOG_ENV` (die Variable, die die Log-Datei eines Tests nennt) und,
für den RealtimeSanitizer, `AUD_PLUGIN_RTSAN` (`src/aud_plugin_config.hpp`).

## Status

Vor 1.0 — die API und das Shell-Protokoll können sich zwischen
Minor-Versionen ändern.

## Mitwirken

Siehe [doc/guides/develop-guide.md](doc/guides/develop-guide.md). Baue und
teste das Paket mit:

```bash
dart pub get
node scripts/test-native.js
node --test "test/scripts/**/*.spec.js"
dart test
```

`test-native.js` baut und startet die nativen Unit-Tests von `test/native`
auf macOS und Windows, einer davon linkt die Node-Pakete aller Rezepte, und mit
`--tsan` unter ThreadSanitizer auf macOS;
`node --test` startet die von `scripts/plugin-build.js`, `dart test` die des
Shell-Protokolls und die nativen. Ein Paket mit einem neuen Rezept wird auch
Dev-Abhängigkeit, damit der native Test es findet.

## Lizenz

MIT — siehe [LICENSE](LICENSE).
