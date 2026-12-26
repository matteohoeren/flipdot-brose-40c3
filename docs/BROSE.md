# Brose: was die Module besonders macht

Brose-Flipdots stammen aus Bussen und Bahnen. Sie sind robust, aber nicht
alle gleich. Es gibt sie mit 10 oder 15 mm großen Dots, in verschiedenen
Matrixgrößen und mit unterschiedlichen Treiberchips. Die Belegung des
60-Pin-Steckers ist bei den hier beschriebenen Modulen gleich.[^radow-basics]

Dieses Projekt benutzt **28 × 16 Dots**. Andere Module lassen sich mit dem
gleichen Prinzip ansteuern, brauchen aber gegebenenfalls andere Zeilentreiber
und eine angepasste Firmware.

## Der Treiber auf dem Modul

Auf der Rückseite sitzt ein großer Decoder-Driver, meist bezeichnet als
`FP2800A`, `BROSE 2840`, `ALCATEL 2840` oder `2840`. Die Bezeichnungen sind
nicht immer mit der elektrischen Funktion gleichzusetzen. Wichtig ist die
Familie: ein 1-aus-28-Treiber für die Spalten.

Fünf Adressleitungen wählen eine der 28 Spalten. Die Datenleitung `D` legt
fest, ob dieser Ausgang auf `VS` oder nach Masse geschaltet wird. Ein Enable
gibt den Stromstoß frei.[^fp2800-datasheet]

Die Zeilentreiber sitzen **nicht** auf dem Modul. Sie gehören zur
Steuerplatine und werden über den 60-Pin-Stecker zugeführt. Deshalb kann eine
Kette aus mehreren Modulen zwar mehrere Spaltentreiber haben, aber trotzdem
immer nur einen Dot gleichzeitig ansteuern: Die Zeilen sind gemeinsam.

## Moduladresse und Enable

Jedes Modul hat einen DIP-Schalter. Ein Komparator, üblicherweise ein
74HC688 oder 74HCT688, vergleicht diese Adresse mit den acht
Modulwahlleitungen `ADDR1` bis `ADDR8`. Nur bei Übereinstimmung wird der
Spaltentreiber freigegeben.[^flippie]

Die acht Adressen erlauben bis zu acht Module an einem gemeinsamen Bus. Die
DIP-Adresse muss zur Software passen. Wer mehrere Module verwendet, sollte
sie deshalb zuerst eindeutig beschriften.

## Spannungen und Logik

Der 60-Pin-Stecker führt getrennte Versorgungen:

| Verbindung | Aufgabe |
| --- | --- |
| `+24V` an Pin 42 und 43 | Logik-Pullups und die ursprüngliche 24-V-Ansteuerung |
| `VS` an Pin 44 | Spulenspannung, **strombegrenzt** |
| `+5V` an Pin 45 | Logikversorgung des FP2800A |
| `GND` | gemeinsame Masse |

`VS` und `+24V` sind nicht dasselbe. `VS` gehört strombegrenzt, weil Spule und
Treiber sonst beschädigt werden können. Für BROSE-Module werden üblicherweise
etwa 350 bis 400 mA genannt.[^flippie-current]

Die Adress-, Daten- und Enable-Leitungen sind im Original keine 3,3-V- oder
5-V-Logik. Sie arbeiten mit Pullups gegen `+24V` und Spannungsteilern auf den
Modulen. Ein Microcontroller darf sie nicht direkt ansteuern.[^radow-basics]

??? info "Elektrische Daten des FP2800A"
    Diese Werte stammen vom FP2800A und gelten nicht automatisch für jeden
    BROSE/Alcatel-Klon. Sie helfen aber als Orientierung.

    | Eigenschaft | Wert |
    | --- | --- |
    | Logikversorgung `VCC` | 4,5 bis 5,5 V |
    | Spulenspannung `VS` | Nennwert 26 V, maximal 27,5 V |
    | Ausgangsstrom | 350 mA typisch, 370 mA maximal |
    | Ausgangswahlzeit | maximal 50 µs |
    | Einschaltverzögerung | maximal 50 µs |
    | Ausschaltverzögerung | maximal 150 µs |

    Bei sehr kurzen Pulsen werden diese Verzögerungen relevant. Ein
    200-µs-Puls lässt kaum Zeit für zusätzliche Wartezeiten.[^fp2800-datasheet]

## Flippdauer und Bildaufbau

Eine Brose-Kette kann immer nur einen Dot gleichzeitig ansteuern. Die
elektrische Obergrenze für den Bildaufbau ist deshalb grob:

```text
Bildzeit = Zahl der zu ändernden Dots × (Pulsdauer + Ansteuerung)
```

Bei 500 µs pro Dot sind das rechnerisch 2000 Pulse pro Sekunde. Ein einzelnes
28 × 16 Modul mit allen 448 Dots braucht dann mindestens 224 ms, vier Module
mindestens 896 ms. Diese Zahlen sind keine garantierte Framerate: Sie
vernachlässigen Treiberzeiten und die mechanische Bewegung.

Wer ein großes Display schneller braucht, kann jedem Modul eine eigene
Ansteuerung mit eigenen Zeilentreibern geben. Das ist der eigentliche
Geschwindigkeitsvorteil, nicht eine höhere Spannung.

??? info "Weitere Module, LEDs und Originalcontroller"
    - Radow zeigt Module von 14 × 7 bis 28 × 28 Dots. Größere Module können
      einen zusätzlichen Stecker für weitere Zeilen haben.[^radow-basics]
    - Manche Module enthalten zusätzlich eine LED-Matrix mit eigenen
      Anschlüssen. Der 60-Pin-Flipdot-Anschluss bedeutet nicht automatisch,
      dass diese LEDs mit angesteuert werden.
    - Die Originalcontroller, zum Beispiel `VM-IIC`, sind ein eigenes Thema.
      LeoDJ hat den VM-IIC und sein RS422/I²C-Interface dokumentiert:
      [Brose_VM-IIC](https://github.com/LeoDJ/Brose_VM-IIC).

## Weiterlesen

- [FlipDot-Module: Prinzip und Physik](MODULES.md)
- [60-Pin-Stecker belegen](PINOUT.md)
- [Unsere Platine und ihre Stromversorgung](../README.md)
- Radow: [Flip-Dot Basics](https://radow.org/flip-dot-en.php). Ausführliche
  Bilder und Beschreibungen zu Modulen, Spulen und Matrix
- Fingers Wiki: [FlipDot](https://www.fingers-welt.de/wiki/index.php/FlipDot).
  Verschaltung, FP2800 und Brose-Interface
- 545ch4: [flippie](https://github.com/545ch4/flippie). Ein anderer
  ESP8266-Controller für Brose-Module

[^radow-basics]: Rainer Radow: [Flip-Dot Basics](https://radow.org/flip-dot-en.php), abgerufen am 25.12.2026.
[^fp2800-datasheet]: F-P Electronics: [FP2800A Decoder/Driver, Datenblatt](https://radow.org/doc/fp2800-datasheet.pdf), besonders Seite 2, abgerufen am 25.12.2026.
[^flippie]: 545ch4: [flippie, BROSE flip-dot](https://github.com/545ch4/flippie), Abschnitte zu FP2800A und 60-Pin-Stecker, abgerufen am 25.12.2026.
[^flippie-current]: Ebd. Die Strombegrenzung wird dort mit 350 bis 400 mA angegeben. Siehe auch Fingers Wiki: [FlipDot](https://www.fingers-welt.de/wiki/index.php/FlipDot).
