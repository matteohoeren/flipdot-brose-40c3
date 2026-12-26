# Firmware für flipdot-brose

ESP-IDF-5.5-Firmware für die flipdot-brose-Platine (ESP32-WROOM-32E-N4). Sie
steuert bis zu acht Brose-Flipdot-Module mit 28 × 16 Dots (oder eine
RS485-Kette aus mehreren Platinen) und einen Streifen adressierbarer LEDs.
Darauf läuft eine Display-Engine mit mehreren Modi, die über mehrere
Transporte erreichbar ist.

| Transport | Port | Was |
| --- | --- | --- |
| Weboberfläche + REST + WebSocket | 80 (TCP) | `http://flipdot-km.local/`, siehe `webui/` |
| Telnet | 23 (TCP) | zeilenbasierte Textbefehle, bis zu 4 Sitzungen |
| Altes Binärprotokoll | 3000 (TCP) | das alte Protokoll, läuft weiter mit `flipui/` |
| UDP-Text | 3333 | ein Befehl pro Datagramm, Antwort an den Absender |
| USB-Seriell | - | dieselben Befehle auf der Konsole |
| RS485 | - | mehrere Platinen in einer Kette |

Modi: `ticker` (Laufschrift), `canvas` (gemeinsame Zeichenfläche), `life` (Game
of Life mit fünf Regeln), `pong` (zwei Spieler oder gegen die CPU, mit
Optionen für Tempo, Schläger, CPU und die Punktzahl, bis zu der gespielt
wird), `schedule` (laufende und anstehende Vorträge aus der Congress-API)
und `clock` (eine Split-Flap-Uhr). Nach `idle_timeout` Sekunden ohne Eingabe
fällt die Anzeige auf `default_mode` zurück: aus `ticker`, `canvas` und aus
`pong`, solange niemand spielt. `life`, `schedule` und `clock` bleiben an.

Keine der Schnittstellen verlangt ein Passwort. Betreibe die Platine deshalb nur in einem Netz, dem du
vertraust.

!!! warning "Noch nicht auf echter Hardware geprüft"
    Diese Firmware wurde ohne Platine in der Hand geschrieben und kompiliert.
    Die Pinbelegung stammt aus dem Layout. RS485-Bus und Flip-Timing wurden
    nicht auf echter Hardware verifiziert.

## Bauen und Flashen

```sh
git submodule update --init          # Ringbuffer-Komponente
. ~/esp/esp-idf/export.sh            # ESP-IDF 5.5
idf.py build
idf.py -p /dev/tty.usbserial-* flash monitor
```

`idf.py build` baut bei jeder Änderung an einer Quelle der Weboberfläche
(`webui/`, braucht `pnpm`) auch diese und bettet das Ergebnis als
gzip-komprimiertes C-Array ein. `FLIPDOT_BUILD_WEBUI=OFF` bettet
`webui/dist/index.html` unverändert ein.

Die Konfiguration liegt in `sdkconfig.defaults` (`sdkconfig` wird generiert).

Ohne ESP-IDF geht es im Browser: der [Web Flasher](../wiki/pages/flasher.md)
auf der Website schreibt die aktuell veröffentlichte Firmware über USB.
`tools/webflash_manifest.py` stellt nach einem Build die Dateien dafür
zusammen.

Welche Modi in die Firmware kommen, ist ebenfalls eine Einstellung:
`idf.py menuconfig`, Menü *Flipdot display modes*, schaltet `life`, `pong`,
`schedule` und `clock` ab (standardmäßig sind alle an). Ohne `schedule` ist
die Firmware etwa 170 KB kleiner. Mehr dazu steht in den
[Anzeigemodi](../docs/MODES.md), unter anderem, wie ein Modus geschrieben
wird.

## Erster Start

1. Ohne WLAN-Zugangsdaten öffnet die Platine einen offenen Access Point, der
   nach ihrem Hostnamen benannt ist (Standard `flipdot-km`). Verbinde dich
   damit und öffne `http://192.168.4.1`, um das Netz einzustellen. Alternativ
   geht es über die USB-Konsole: `wifi ssid <name>`, `wifi pass <password>`,
   `wifi on`.
2. Die Anzeige zeigt eine Minute lang, wo du die Platine findest, dann startet
   der Standardmodus (Game of Life).
3. Alles Weitere steht in der Weboberfläche unter *Settings* (Einstellungen,
   das Zahnrad-Symbol) oder hinter `help` auf jedem Texttransport. LED-Anzahl
   und -Typ, das Anzeige-Setup und der Hostname gelten nach einem Neustart.

## Anzeige-Setup

Ein Brose-Modul hat 28 × 16 Dots. Es gibt zwei Topologien, eingestellt in der
Weboberfläche oder mit `panels` / `chain`. Sie gelten nach einem Neustart:

| Topologie | Bedeutung | Anzeige |
| --- | --- | --- |
| Modulkette | diese Platine adressiert 1 bis 8 Module auf ihrem Panel-Bus | `28 * panels` px |
| RS485-Kette | 1 bis 8 Platinen mit je einem Modul, diese Platine an Position `addr` | `28 * boards` px |

Platine 1 einer RS485-Kette ist der Master und führt die Modi und die
Weboberfläche aus. Jede weitere Platine zeigt nur ihren Ausschnitt (siehe
`main/layout.h`).

Welche Nachrichten Firmware und Clients austauschen, steht im
[Protokoll](../docs/PROTOCOL.md), einschließlich des alten Binärprotokolls auf
Port 3000, das das frühere `flipui`-Tool nutzt.

??? info "Schriften und Layouts je nach Anzeigebreite"
    Die Schriften folgen Rainer Radows wwFlip-Konzept
    ([radow.org/flipdot](https://radow.org/flipdot/wwflip-font-1.php)):
    Schriften sind Sprungtabellen pro ASCII-Zeichen, fehlende Zeichen werden
    übersprungen, der Abstand zwischen den Zeichen wird nicht gespeichert,
    und mit einer 7-Dot-Schrift passen zwei Zeilen auf ein 16-Dot-Modul.
    `tools/gen_font.py` rastert Jersey 10 und Jersey 15 aus dem 40C3-Styleguide
    nach `main/gfx/fonts.h`: `flip7`, `flip16` und die Festbreiten-Ziffernsätze
    `digits6` und `digits10` (mit `:` und `-`).

    Jeder Modus wählt sein Layout nach der Breite der virtuellen Anzeige.
    Dieselbe Firmware läuft so auf einem Modul oder auf acht, in einer
    Modulkette oder als Master einer RS485-Kette:

    | Modus | 1 Modul | 2 Module | 3 bis 5 Module | 6 bis 8 Module |
    | --- | --- | --- | --- | --- |
    | `ticker` | 7-Dot-Schrift | 7-Dot-Schrift | 16-Dot-Schrift | 16-Dot-Schrift |
    | `schedule` | eine laufende Zeile | zwei Zeilen: wann/wo über dem Titel | gleich | gleich |
    | `clock` | `HH:MM`, kleine Ziffern | `HH:MM`, große Ziffern, AM/PM im 12-h-Modus | gleich | `HH:MM:SS` |
    | `pong` | kleine Punktzahl, Tempos an das schmale Feld angepasst | gleich | große Punktzahl | gleich |

Die Uhr (`clock`) braucht die Zeit aus dem Netz (SNTP) und zeigt bis dahin
`--:--`. Die Zeitzone setzt `timezone` (Weboberfläche oder Shell, ein
POSIX-TZ-String).

## RS485-Kette

```
chain <boards> [addr]           auf jeder Platine: Größe der Kette und Position dieser Platine
reboot
```

Adressen werden von links gezählt, Platine 1 ist der Master. Verdrahtung:
A an A, B an B und Masse, 120-Ohm-Abschluss an beiden Enden. Der Bus läuft mit
115200 Baud. Ein Ausschnitt braucht etwa 6 ms pro Platine.

## Quellcode-Layout

Dieser Überblick ist nur für die Arbeit am Code interessant.

??? info "Ordner und Dateien"
    ```
    main/
      board.h            Pinbelegung, synchron mit pcb/flipdot-brose.kicad_pcb halten
      layout.h           wie Module und Platinen die virtuelle Anzeige bilden
      engine/            die Display-Engine (das Panel gehört zu genau einem Task). mode.h ist
                         die Schnittstelle, die jeder Modus implementiert
      modes/             ein Ordner pro Modus. Im Ordner schedule liegen außerdem
                         der Fahrplan-Abruf und ein kleiner Streaming-JSON-Reader
      net/               http (REST, WebSocket, Weboberfläche), Telnet, UDP, Konsole, Legacy
      chain/             RS485-Master-/Slave-Protokoll
      gfx/               Pixelschriften (generiert von tools/gen_font.py) und die Textengine
      drivers/ controllers/ buffers/ util/   Panel- und LED-Hardwareebene
    tools/
      gen_font.py        erzeugt main/gfx/fonts.h neu aus den TTFs in tools/fonts/
      embed.py           macht aus webui/dist/index.html ein C-Array (Build-Schritt)
    ```
