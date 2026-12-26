---
title: Start
hide:
  - title
  - navigation
  - toc
---

<div class="c3-hero" markdown>

<span class="c3-hero-kicker">Open Hardware · ESP32 · Brose 28 × 16 Flipdots</span>

# FLIPDOTS

Wie Flipdot-Displays funktionieren und wie unsere Open-Hardware-Steuerungsplatine diese ansteuert.

[Mehr über die Displays erfahren](modules.md){ .md-button .md-button--primary }
[Platine bestellen](hardware.md#bestellung-bei-jlcpcb){ .md-button }
[Firmware flashen](firmware.md){ .md-button }

</div>

## Start

<div class="grid cards c3-cards" markdown>

- [**FlipDot Hardware**](modules.md)

    Magnet, Spule, Matrix und Flippuls: Technische Details über Flipdots im Allgemeinen.

- [**60-Pin-Stecker**](pinout.md)

    Steckerbelegung der BROSE Displays.

- [**Unsere Platine**](hardware.md)

    … und worauf Mensch achten sollte.

- [**Firmware flashen**](firmware.md)

    Die ersten Dinge anzeigen + Doku der Modi

- [**Anzeige ansteuern**](protocol.md)

    Doku über die verschiedenen Protokolle (REST, WS, Telnet, UDP …).

</div>


## Erste Schritte in Kurzform

1. [Platine bestellen](hardware.md#bestellung-bei-jlcpcb) und die Versorgung anschließen: 24 V an
   J5.3, 5 V an J5.2, Masse an J5.1.
2. [Firmware flashen](firmware.md): am einfachsten im Browser über den
   [Web Flasher](flasher.md).
3. Moduladresse und [60-Pin-Belegung](pinout.md) prüfen, dann erst das Modul
   anschließen.
4. [Web UI oder Textbefehle](protocol.md) verwenden, um ein Bild auszugeben.

!!! warning "Noch nicht alles auf Hardware geprüft"
    Die vorhandene Doku beschreibt den aktuellen Firmware-Stand als ohne Board
    entstanden. Pinbelegung, RS485 und Flipp-Timing müssen deshalb weiterhin
    auf echter Hardware kontrolliert werden.

## Danke

Das Projekt baut auf der Arbeit von anderen auf:

- **[Julian Schick](https://github.com/julianschick)**: das ursprüngliche
  THT-Layout und das `flipui`-Tool.
- **[jaseg](https://github.com/jaseg)**: der
  [flipdot-brose](https://github.com/jaseg/flipdot-brose)-Rework auf SMD,
  die Grundlage unserer Platine.

## Quellen und Bilder

Die Sachverhalte zu Brose-Modulen stammen aus Datenblättern und
öffentlich zugänglichen Reverse-Engineering-Projekten. Sie stehen als
Fußnoten auf den jeweiligen Seiten. Die technischen Zeichnungen auf den
Hardwareseiten sind selbst erstellt. Bilder von fremden Webseiten werden
nicht übernommen. Logo und Schriften stammen aus dem 40C3-Styleguide.

## Mehr

- [Brose-Module: FP2800A, Moduladresse, 24-V-Logik](brose.md)
- [Anzeigemodi und ihre Optionen](modes.md)
- [Firmware im Browser flashen](flasher.md)
- [Web UI ohne Platine ausprobieren](webui.md)
