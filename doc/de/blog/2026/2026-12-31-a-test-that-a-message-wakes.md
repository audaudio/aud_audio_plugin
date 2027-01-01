<!--
@license
Copyright (c) Audanika. All Rights Reserved.

Use of this source code is governed by terms that can be
found in the LICENSE file in the root of this package.
-->
# Ein Test, den die Nachricht weckt

## Motivation

- Was am zweiten Eingang ankommt, muss den Editor sofort erreichen. Ein nativer
  Test misst das: Die Mitte von 21 Noten muss unter 8 ms bleiben
- Unter Windows schlug der Test jedes Mal fehl, obwohl die Engine schnell war.
  Er sah alle 100 µs nach, ob die Note da ist, und mit dem Zeitgeber, den
  Windows einem Prozess von sich aus gibt, dauert ein so kurzer Schlaf rund
  16 ms
- Ein Test, der dort immer fehlschlägt, verdeckt den Tag, an dem er recht hat

## Strategie

- Der Test wartet auf die Nachricht selbst, nicht auf einen Zeitpunkt. Der
  Zeitgeber des Systems spielt also keine Rolle mehr
- Der Zeitgeber bleibt, wie er ist. Ein feinerer, den der Test einstellt, würde
  eine Engine messen, die kein Host so ausführt
- Beschädigte Kopien der Engine zeigen, dass der Test weiter bemerkt, wofür er
  da ist

## Der Test

- Das ferne Ende der Sitzung in `aud_plugin_graph_test.cpp` meldet jede
  Nachricht an eine Bedingungsvariable; `Editor::await` wartet dort auf eine
  Anzahl von Nachrichten, höchstens zwei Sekunden
- Die Pause von 3 ms zwischen zwei Noten ist weg. Sie endete im selben Takt des
  Zeitgebers wie die Leerlaufwartezeit des Kontroll-Threads von 10 ms. Unter
  Windows schien deshalb auch eine Note, die niemanden weckte, sofort anzukommen
- Jetzt folgt jede Note direkt auf die vorige, wenn der Kontroll-Thread gerade
  erst eingeschlafen ist. Eine, die ihn nicht weckt, wartet die ganze
  Leerlaufzeit ab
- Die Grenze liegt weiter bei 8 ms, und die Engine ist unverändert

## Ergebnis

Gemessen unter Windows 11 mit dem normalen Zeitgeber, die Mitte von 21 Noten:

| Engine | Mitte | Test |
| --- | --- | --- |
| wie sie ist | 0,012 ms | besteht |
| der zweite Eingang weckt den Kontroll-Thread nicht | 15,8 ms | schlägt fehl |
| der zweite Eingang wartet auf die Runde der Benachrichtigungen | 47 ms | schlägt fehl |

- Alle 170 nativen Tests bestehen unter Windows

## Offene Punkte

- Auf einem Mac ist der neue Test noch nicht gelaufen
- „stays in the project when it does not load“ kann fehlschlagen, wenn mehrere
  Testläufe gleichzeitig laufen: Er benutzt immer denselben temporären Ordner.
  Ein einzelner Lauf ist nicht betroffen
