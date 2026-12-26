# 60-Pin-Stecker

Die hier beschriebenen Brose-Module haben einen 2 × 30-poligen Stecker im
2,54-mm-Raster. Er führt 20 Zeilen fürs Setzen, 20 Zeilen fürs Zurücksetzen,
die Spaltenadressierung, die Modulwahl und die Versorgung. Die Zählung unten
folgt der üblichen Odd/Even-Buchse. Pin 1 ist auf der Platine markiert.[^fingers-pinout][^radow-pinout]

> **Vor dem Kabelbau durchmessen.** Es gibt Brose-Module mit abweichender
> Bestückung und zusätzlichen Anschlüssen. Diese Tabelle gilt für die
> 60-Pin-Schnittstelle, wie sie auch von Radow, Fingers Wiki und dem
> flippie-Projekt beschrieben wird. Sie ist keine für jeden Modultyp
> gleichermaßen bestätigte Belegung.[^flippie-pinout][^heise-pinout]

## Übersicht

| Pins | Funktion |
| --- | --- |
| 1–20 | Zeilen 1–20, **Setzen** |
| 21–40 | Zeilen 1–20, **Zurücksetzen** |
| 41 | `GND` |
| 42, 43 | `+24V` |
| 44 | `VS`, strombegrenzte Spulenspannung |
| 45 | `+5V` für den FP2800A |
| 46 | nicht belegt, in diesem Projekt mit `GND` verbunden |
| 47 | Spaltendaten `D` |
| 48–52 | Spaltenadresse `A0`, `A1`, `A2`, `B0`, `B1` |
| 53–60 | Modulwahl 1 bis 8, low-aktiv |

## Pin für Pin

| Pin | Signal | Bedeutung |
| ---: | --- | --- |
| 1 | `ROW1-SET` | Zeile 1 setzen |
| 2 | `ROW2-SET` | Zeile 2 setzen |
| 3 | `ROW3-SET` | Zeile 3 setzen |
| 4 | `ROW4-SET` | Zeile 4 setzen |
| 5 | `ROW5-SET` | Zeile 5 setzen |
| 6 | `ROW6-SET` | Zeile 6 setzen |
| 7 | `ROW7-SET` | Zeile 7 setzen |
| 8 | `ROW8-SET` | Zeile 8 setzen |
| 9 | `ROW9-SET` | Zeile 9 setzen |
| 10 | `ROW10-SET` | Zeile 10 setzen |
| 11 | `ROW11-SET` | Zeile 11 setzen |
| 12 | `ROW12-SET` | Zeile 12 setzen |
| 13 | `ROW13-SET` | Zeile 13 setzen |
| 14 | `ROW14-SET` | Zeile 14 setzen |
| 15 | `ROW15-SET` | Zeile 15 setzen |
| 16 | `ROW16-SET` | Zeile 16 setzen |
| 17 | `ROW17-SET` | Zeile 17 setzen, bei 28 × 16 nicht verbunden |
| 18 | `ROW18-SET` | Zeile 18 setzen, bei 28 × 16 nicht verbunden |
| 19 | `ROW19-SET` | Zeile 19 setzen, bei 28 × 16 nicht verbunden |
| 20 | `ROW20-SET` | Reserve/Zeile 20, je nach Modul |
| 21 | `ROW1-RESET` | Zeile 1 zurücksetzen |
| 22 | `ROW2-RESET` | Zeile 2 zurücksetzen |
| 23 | `ROW3-RESET` | Zeile 3 zurücksetzen |
| 24 | `ROW4-RESET` | Zeile 4 zurücksetzen |
| 25 | `ROW5-RESET` | Zeile 5 zurücksetzen |
| 26 | `ROW6-RESET` | Zeile 6 zurücksetzen |
| 27 | `ROW7-RESET` | Zeile 7 zurücksetzen |
| 28 | `ROW8-RESET` | Zeile 8 zurücksetzen |
| 29 | `ROW9-RESET` | Zeile 9 zurücksetzen |
| 30 | `ROW10-RESET` | Zeile 10 zurücksetzen |
| 31 | `ROW11-RESET` | Zeile 11 zurücksetzen |
| 32 | `ROW12-RESET` | Zeile 12 zurücksetzen |
| 33 | `ROW13-RESET` | Zeile 13 zurücksetzen |
| 34 | `ROW14-RESET` | Zeile 14 zurücksetzen |
| 35 | `ROW15-RESET` | Zeile 15 zurücksetzen |
| 36 | `ROW16-RESET` | Zeile 16 zurücksetzen |
| 37 | `ROW17-RESET` | Zeile 17 zurücksetzen, bei 28 × 16 nicht verbunden |
| 38 | `ROW18-RESET` | Zeile 18 zurücksetzen, bei 28 × 16 nicht verbunden |
| 39 | `ROW19-RESET` | Zeile 19 zurücksetzen, bei 28 × 16 nicht verbunden |
| 40 | `ROW20-RESET` | Reserve/Zeile 20, je nach Modul |
| 41 | `GND` | Masse |
| 42 | `+24V` | 24-V-Schiene |
| 43 | `+24V` | 24-V-Schiene |
| 44 | `VS` | Spulenspannung, strombegrenzt |
| 45 | `+5V` | Logikversorgung FP2800A |
| 46 | – | nicht belegt, dieses Projekt verbindet ihn mit `GND` |
| 47 | `D` | Spaltendaten: Richtung des Spaltenausgangs |
| 48 | `A0` | Spaltenadresse Bit 0 |
| 49 | `A1` | Spaltenadresse Bit 1 |
| 50 | `A2` | Spaltenadresse Bit 2 |
| 51 | `B0` | Spaltenadresse Bit 3 |
| 52 | `B1` | Spaltenadresse Bit 4 |
| 53 | `ADDR1` | Modul 1 wählen, low-aktiv |
| 54 | `ADDR2` | Modul 2 wählen, low-aktiv |
| 55 | `ADDR3` | Modul 3 wählen, low-aktiv |
| 56 | `ADDR4` | Modul 4 wählen, low-aktiv |
| 57 | `ADDR5` | Modul 5 wählen, low-aktiv |
| 58 | `ADDR6` | Modul 6 wählen, low-aktiv |
| 59 | `ADDR7` | Modul 7 wählen, low-aktiv |
| 60 | `ADDR8` | Modul 8 wählen, low-aktiv |

## Was beim Anschließen wichtig ist

- **`+24V` und `VS` nicht vertauschen.** `VS` gehört strombegrenzt. Ein
  Direkter Kurzschluss mit der 24-V-Schiene kann Spule oder FP2800A zerstören.
- **Logik nicht direkt anschließen.** `D`, `A0` bis `B1` und `ADDR1` bis
  `ADDR8` sind über die Modulbeschaltung auf 24-V-Pegel ausgelegt. Der
  ESP32 darf sie nur über passende Treiber ansteuern.
- **Set und Reset sind verschiedene Zeilen.** Sie gehören zur Richtung des
  Stromflusses und nicht zu einem High-/Low-Pegel allein.
- **Moduladresse prüfen.** Die DIP-Adresse muss zur Software passen. Bei
  mehreren Modulen darf keine Adresse doppelt sein.
- **Erst stromlos messen, dann stromgebend testen.** Pin 1, Masse und die
  Versorgung vor dem ersten Einschalten durchmessen.

## Abweichungen bei diesem Projekt

Unsere Platine belegt nur die Zeilen 1 bis 16. Die Pins 17 bis 20 und 37 bis
40 bleiben frei. Für Module mit 19 oder mehr Zeilen müssen Zeilentreiber und
Firmware erweitert werden.

Pin 46 ist in den verwendeten Quellen nicht belegt. Unsere Platine verbindet
ihn mit Masse. Das ist kein Signal für die Flipdot-Ansteuerung.

Die Spaltenadresse wird bei unserer Firmware nicht als rohe 5-Bit-Zahl
ausgegeben. Die Spalten 1 bis 28 werden wegen der Lücken zwischen den
Treiberbausteinen als `1–7`, `9–15`, `17–23` und `25–31` codiert. Das ist eine
Besonderheit der Ansteuerung, keine andere physikalische Steckerbelegung.
Sie steht im Firmware-Quellcode unter `firmware/main/`.

[^fingers-pinout]: Fingers Wiki: [FlipDot, Interface der Brose-Panels und Pinout](https://www.fingers-welt.de/wiki/index.php/FlipDot), abgerufen am 25.12.2026.
[^radow-pinout]: Rainer Radow: [Brose Flip-Dotmodule, 60-poliger Stecker](https://radow.org/flip-dot-en.php), abgerufen am 25.12.2026.
[^flippie-pinout]: 545ch4: [flippie, BROSE 60-pin connector](https://github.com/545ch4/flippie), abgerufen am 25.12.2026.
[^heise-pinout]: Heise: [Flipdot-Display mit Arduino steuern](https://heise.de/ratgeber/Der-Flipdot-Hack-3527908.html?view=print), ermittelte Steckerbelegung, abgerufen am 25.12.2026.
