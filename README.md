# Unsere Platine

Diese Platine steuert bis zu acht Brose-Module mit 28 × 16 Dots. Der ESP32
übernimmt Bild, Netzwerk und Ansteuerung. Ein zweiter Ausgang ist für einen
adressierbaren LED-Streifen vorgesehen.

Sie ist die SMD-Version des ursprünglichen flipdot-brose-Layouts. Schaltplan
und Layout liegen im Verzeichnis `pcb/`.

![Blockschaltbild der Platine](docs/images/pcb-block.svg)

## Was sie macht

1. Der ESP32 nimmt ein Bild entgegen und vergleicht es mit dem vorherigen.
2. Nur geänderte Dots werden angesteuert. Dabei wählt die Platine Modul,
   Spalte, Zeile und Stromrichtung.
3. Sechs 74HC595 halten diese Information. TBD62083- und TBD62783-Treiber
   setzen sie in die Zeilen-, Richtungs- und Adresssignale für die Modulmatrix um.
4. Für jeden Dot gibt der ESP32 einen kurzen Puls auf `OE_SEL`. Danach behält
   der Dot seine neue Lage und braucht keinen weiteren Strom.

## Versorgung

Die Platine braucht zwei getrennte Spannungen:

| Anschluss | Spannung | Verwendung |
| --- | --- | --- |
| J5, Pin 3 | 24 V DC, nominell | 24-V-Schiene und Spulenversorgung |
| J5, Pin 2 | 5 V DC | Modullogik, LED-Streifen, 3,3-V-Regler |
| J5, Pin 1 | `GND` | gemeinsame Masse |

J5 ist die fünfpolige Phoenix-Buchse:

| Pin | Signal |
| ---: | --- |
| 1 | `GND` |
| 2 | `5V_IN` |
| 3 | `24V_IN` |
| 4 | RS485 `A` |
| 5 | RS485 `B` |

Hinter den Sicherungen schützen Dioden vor Verpolung. Eine TVS-Diode begrenzt
Transienten auf der 24-V-Schiene. Der LM317 mit R21 (3,9 Ω) begrenzt den
Spulenstrom auf `VS` rechnerisch auf etwa 320 mA. Das ist der Strom, den ein
Modul während des Pulses sieht, nicht der Gesamtstrom der Platine.

Für die Sicherungshalter F4 und F5 sind vorgesehen:

- **F4:** 2,5 A für 5 V
- **F5:** 0,5 A für 24 V

Die Sicherungen selbst fehlen in der Stückliste, weil sie nicht über LCSC
bezogen werden.

!!! warning "Die Pulsdauer sichert nur die Firmware"
    Die Strombegrenzung schützt vor einem zu hohen Spulenstrom. Sie verhindert
    aber nicht, dass eine hängende Firmware einen Ausgang dauerhaft
    freischaltet. Beim ersten Test deshalb ein strombegrenztes Labornetzteil
    verwenden und die Spulen nicht unbeaufsichtigt bestromen.

## Grenzen dieser Version

- Die Platine ist auf **28 × 16 Dots** ausgelegt. Die Zeilen 17 bis 20 sind
  nicht angeschlossen. Module mit mehr Zeilen brauchen zusätzliche Treiber
  und eine angepasste Firmware.
- In einer Modulkette ist immer nur **ein Dot gleichzeitig** aktiv. Mehrere
  Module verlängern den Bildaufbau, erhöhen aber nicht die Geschwindigkeit
  pro Modul.
- Die Pulsdauer ist in der aktuellen Firmware auf höchstens 1 ms begrenzt.
- Laut vorhandener Doku wurden Pinbelegung, RS485-Bus und Flipp-Timing des
  aktuellen Firmware-Stands nicht auf echter Hardware geprüft. Das gilt
  unabhängig davon, ob einzelne Platinen bereits erfolgreich bestückt wurden.

## Bestellung bei JLCPCB

Die Platine ist für JLCPCB und Bauteile aus dem LCSC-Sortiment ausgelegt.
Jede LCSC-Nummer steht auch als Eigenschaft `LCSC` im Schaltplan.

Für eine Bestellung lädst du bei JLCPCB hoch:

- die [Gerber-Dateien](pcb/gerber.zip),
- die [Stückliste](pcb/fab/flipdot-brose-bom.csv),
- die [Platzierungsdatei](pcb/fab/flipdot-brose-all-pos.csv).

Die Koordinaten der Platzierungsdatei beziehen sich auf den Bohr- und
Platzierungs-Ursprung. Die Befestigungslöcher H1 und H2 sind nicht
enthalten. Beide Dateien wurden mit KiCad aus dem aktuellen Schaltplan
und Layout erzeugt.

Die Stiftleiste J4 hat keine LCSC-Nummer und muss separat beschafft werden.
Die Sicherungen für F4 und F5 werden ebenfalls nicht über LCSC bezogen.

!!! warning "Noch vor der Bestellung beachten"
    - Die Sicherungshalter F4 und F5 sind nicht kompatibel und müssen noch im
      Platinen-Design ersetzt werden.
    - Die Fertigungsdaten stammen aus einer nightly-Version von KiCad. Sie
      werden bald aus einer aktuellen stabilen Version neu exportiert.

??? info "Stückliste"
    Alle Bauteile mit LCSC-Bestellnummer, in der Reihenfolge der
    Fertigungsstückliste. THT bedeutet durchkontaktiert, alle anderen sind
    SMD.

    | Anzahl | Bauteil | Referenzen | LCSC |
    | ---: | --- | --- | --- |
    | 18 | Kondensator 1 µ, 0603 | C4–C13, C15–C22 | [C15849](https://www.lcsc.com/product-detail/C15849.html) |
    | 1 | Kondensator 100 µ/6,3 V, 1206 | C14 | [C15008](https://www.lcsc.com/product-detail/C15008.html) |
    | 1 | Kondensator 1 n, 0603 | C23 | [C1588](https://www.lcsc.com/product-detail/C1588.html) |
    | 2 | Kondensator 100 n, 0402 | C24, C25 | [C1525](https://www.lcsc.com/product-detail/C1525.html) |
    | 2 | Elko 470 µ/50 V, radial Ø 10 mm, RM 5 mm (THT) | C101, C102 | [C3312](https://www.lcsc.com/product-detail/C3312.html) |
    | 2 | Polymer-Elko 470 µ/16 V, radial Ø 6,3 mm, RM 2,5 mm (THT) | C103, C104 | [C51934162](https://www.lcsc.com/product-detail/C51934162.html) |
    | 1 | TVS-Diode 1.5KE33A (24 V), DO-27 (THT) | D1 | [C43317314](https://www.lcsc.com/product-detail/C43317314.html) |
    | 2 | Schottky-Diode SS34, SMA | D2, D3 | [C8678](https://www.lcsc.com/product-detail/C8678.html) |
    | 1 | TVS-Dioden-Array PSM712-LF-T7 für RS-485, SOT-23 | D4 | [C32677](https://www.lcsc.com/product-detail/C32677.html) |
    | 2 | Sicherungshalter für 5 × 20 mm, Littelfuse 520 (THT) | F4, F5 | [C142924](https://www.lcsc.com/product-detail/C142924.html) |
    | 1 | IDC-Pfostenverbinder 2 × 30, RM 2,54 mm, mit Verriegelung (THT) | J1 | [C2881773](https://www.lcsc.com/product-detail/C2881773.html) |
    | 1 | JST-XH-Buchse, 3-polig, 90° (THT) | J2 | [C163036](https://www.lcsc.com/product-detail/C163036.html) |
    | 1 | USB-C-Buchse TYPE-C-31-M-12 | J3 | [C165948](https://www.lcsc.com/product-detail/C165948.html) |
    | 1 | Stiftleiste 2 × 5, RM 2,54 mm (THT) | J4 | keine LCSC-Nummer |
    | 1 | Phoenix-Contact-Buchse MC 1,5, 5-polig, RM 3,81 mm (THT) | J5 | [C3579871](https://www.lcsc.com/product-detail/C3579871.html) |
    | 1 | N-Kanal-MOSFET AO3400A, SOT-23 | Q1 | [C20917](https://www.lcsc.com/product-detail/C20917.html) |
    | 14 | Widerstand 10 kΩ, 0603 | R1–R10, R17, R18, R20, R22 | [C25804](https://www.lcsc.com/product-detail/C25804.html) |
    | 1 | Widerstand 330 Ω, 0603 | R11 | [C23138](https://www.lcsc.com/product-detail/C23138.html) |
    | 1 | Widerstand 1 kΩ, 0603 | R14 | [C21190](https://www.lcsc.com/product-detail/C21190.html) |
    | 3 | Widerstand 0 Ω (Brücke), 0603 | R15, R16, R19 | [C21189](https://www.lcsc.com/product-detail/C21189.html) |
    | 1 | Widerstand 3,9 Ω, 1 W, 2512 | R21 | [C39356](https://www.lcsc.com/product-detail/C39356.html) |
    | 1 | Widerstand 100 kΩ, 0603 | R23 | [C25803](https://www.lcsc.com/product-detail/C25803.html) |
    | 2 | Widerstand 5,1 kΩ, 0402 | R24, R25 | [C25905](https://www.lcsc.com/product-detail/C25905.html) |
    | 2 | Taster TS-1187A-B-A-B (Boot, Reset) | SW1, SW2 | [C318884](https://www.lcsc.com/product-detail/C318884.html) |
    | 1 | RS-485-Transceiver SP3485, SOIC-8 | U1 | [C8963](https://www.lcsc.com/product-detail/C8963.html) |
    | 1 | Linearregler AMS1117-3.3, SOT-223 | U2 | [C6186](https://www.lcsc.com/product-detail/C6186.html) |
    | 1 | ESP32-Modul ESP32-WROOM-32E-N4 | U3 | [C701341](https://www.lcsc.com/product-detail/C701341.html) |
    | 1 | Linearregler LM317, TO-252 | U4 | [C3015165](https://www.lcsc.com/product-detail/C3015165.html) |
    | 4 | Darlington-Treiber-Array TBD62083A, SOIC-18W | U5, U7, U10, U11 | [C556257](https://www.lcsc.com/product-detail/C556257.html) |
    | 6 | Schieberegister 74HC595, SOIC-16 | U6, U8, U9, U12, U14, U16 | [C5947](https://www.lcsc.com/product-detail/C5947.html) |
    | 2 | High-Side-Treiber TBD62783A, SOIC-18W | U13, U15 | [C556260](https://www.lcsc.com/product-detail/C556260.html) |
    | 1 | USB-Serial-Converter CH340N (WCH), SOIC-8 | U17 | [C2977777](https://www.lcsc.com/product-detail/C2977777.html) |
    | 1 | USB-ESD-Schutz USBLC6-2SC6 (ST), SOT-23-6 | U18 | [C7519](https://www.lcsc.com/product-detail/C7519.html) |

## Weitere Unterlagen

- [FlipDot-Module: Prinzip und Physik](docs/MODULES.md)
- [Brose-Module](docs/BROSE.md)
- [60-Pin-Stecker](docs/PINOUT.md)
- [Schaltplan](pcb/flipdot-brose.kicad_sch) und [PCB-Layout](pcb/flipdot-brose.kicad_pcb)
