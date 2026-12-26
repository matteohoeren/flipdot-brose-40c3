# Flipdot-Steuerprotokoll

Auf dem ESP32 läuft eine Display-Engine, die über mehrere Transportwege
erreichbar ist. Alle führen zur selben Engine: Ein Telnet-Nutzer, ein
Browser und ein UDP-Datagramm sehen denselben Zustand.

| Transportweg | Port | Format | Für |
| --- | --- | --- | --- |
| HTTP | 80 | REST + WebSocket + statisches Web UI | Smartphone, Browser |
| Telnet | 23 | Text, zeilenbasiert (`CRLF`), bis zu 4 Sitzungen | Terminal |
| Altes Binärprotokoll | 3000 | binär, bis zu 3 Sitzungen | altes `flipui`-Tool |
| UDP | 3333 | ein Textbefehl pro Datagramm | `netcat`-Einzeiler |
| USB seriell | – | Text, zeilenbasiert | Konsole |

Zum Steuern gibt es drei Wege: die [REST-API](#rest-api), den
[WebSocket](#websocket-ws) und die [Textbefehle](#textbefehle), zum
Beispiel über Telnet, UDP oder USB-Konsole. Was die einzelnen Modi tun,
steht in [`MODES.md`](MODES.md).

!!! warning "Kein Zugriffsschutz"
    Kein Transportweg ist abgesichert. Wer den Port erreicht, kann alles
    ändern, auch die WLAN-Zugangsdaten.

## Frameformat

Das virtuelle Display besteht aus Brose-Modulen mit 28 × 16 Dots. Wie viele
es sind, ergibt sich aus dem Displayaufbau:

| Topologie | Aufbau | Breite |
| --- | --- | --- |
| `module` | 1 bis 8 Module am Panel-Bus einer Platine | `28 * panels` |
| `rs485` | ein Modul pro Platine, 1 bis 8 Platinen am RS485-Bus | `28 * boards` |

Platine 1 einer RS485-Kette, also die linkeste, ist der Master. Sie führt
die Modi und das Web UI aus und gibt jeder anderen Platine ihren
Bildausschnitt (56 Bytes). Die beiden Topologien schließen sich gegenseitig
aus. Sie zu kombinieren ist für später geplant.

Ein Frame ist das ganze virtuelle Display, spaltenweise gepackt, LSB zuerst:

```
byte  = index / 8
bit   = index % 8      (Bit 0 = niederwertigstes Bit)
index = x * height + y
size  = width * height / 8 Bytes
```

Mit vier Modulen ist ein Frame 224 Bytes groß. In einer RS485-Kette bekommt
jede Platine den `56 * panels` Bytes großen Bildausschnitt, der ihre
eigenen Module abdeckt.

## REST-API

Alles ist JSON in UTF-8. `GET /api/status`:

```json
{
  "version": "0.0.1",
  "uptime": 1234,
  "mode": "life",
  "modes": ["ticker", "canvas", "life", "pong", "schedule", "clock"],
  "hostname": "flipdot-km",
  "ip": "10.0.0.5",
  "free_heap": 150000,
  "fps": 12,
  "wifi": { "ssid": "camp", "enabled": true, "connected": true, "rssi": -60 },
  "nodes": [{ "addr": 1, "online": true }],
  "clients": 3,
  "display": { "topology": "module", "panels": 4, "boards": 1, "board": 1,
               "width": 112, "height": 16, "panel_w": 28,
               "transition": "ltr", "flip_speed": 2000 },
  "time_synced": true,
  "led": {"r": 0, "g": 255, "b": 0, "fade": "linear-slow", "count": 36, "type": "ws2812"}
}
```

`led.count` und `led.type` beschreiben den LED-Streifen, mit dem die
Firmware gestartet wurde (`ws2812 | ws2811 | sk6812w`).

### Einstellungen

`GET /api/settings` liefert dasselbe Objekt, das `PUT /api/settings`
entgegennimmt. Unbekannte Felder werden ignoriert:

```json
{
  "hostname": "flipdot-km",
  "default_mode": "life",
  "flip_speed": 2000,
  "transition": "ltr",
  "idle_timeout": 300,
  "topology": "module",
  "panels": 4,
  "chain": { "addr": 1, "count": 1 },
  "schedule": { "url": "...", "token": "...", "lookahead": 60 },
  "led_type": "ws2812",
  "led_count": 36,
  "timezone": "CET-1CEST,M3.5.0,M10.5.0/3",
  "secrets": false,
  "reboot_needed": false
}
```

- `default_mode`: `ticker | canvas | life | pong | schedule | clock`
- `transition`: `ltr | rtl | random | down | up`
- `led_type`: `ws2812 | ws2811 | sk6812w`, `led_count`: 1 bis 300. Der
  LED-Streifen wird beim Start eingerichtet, beides greift deshalb erst nach
  einem Neustart.
- `timezone`: eine POSIX-TZ-Zeichenkette für die Uhr und alles, was Ortszeit
  anzeigt. Greift sofort.
- `topology`: `module` (eine Platine, `panels` steht für 1 bis 8 Module an
  ihrem Bus) oder `rs485` (eine Kette aus `chain.count` Platinen mit je
  einem Modul, diese Platine an Position `chain.addr`, 1 = ganz links =
  Master)
- `reboot_needed` (nur lesbar): Gespeicherter Displayaufbau, Hostname oder
  LED-Einrichtung weicht von der laufenden Konfiguration ab.
- `schedule.url` und `schedule.token` werden nur mit `?secrets=1`
  zurückgegeben (`GET /api/settings?secrets=1`). Bei `PUT` behält ein
  fehlendes Feld `url` oder `token` den gespeicherten Wert, `""` löscht ihn.
- Änderungen an `hostname`, `topology`, `panels`, `chain`, `led_type` und
  `led_count` brauchen einen Neustart.

### Routen

| Route | Methode | Body / Ergebnis |
| --- | --- | --- |
| `/api/mode` | POST | `{"mode": "life"}` |
| `/api/cmd` | POST | `{"line": "life random"}`, Antwort `{"text": "..."}` |
| `/api/frame` | GET | Frame als rohe Bytes (`width * 16 / 8`) |
| `/api/canvas/frame` | PUT | Frame als rohe Bytes, wechselt in den Canvas-Modus |
| `/api/schedule` | GET | `{"state": "idle|busy|ok|error", "error": "", "fetched_at": 0, "events": [{"name": "", "room": "", "start": "2026-12-27T11:00", "end": "2026-12-27T12:00", "now": false}]}`. Lädt neu, wenn die Daten fehlen oder älter als 10 Minuten sind |
| `/api/schedule/refresh` | POST | erzwingt einen Abruf und liefert den Body von `/api/schedule` |
| `/api/networks` | GET | `[{"ssid": "", "rssi": -50, "auth": true}]` |
| `/api/wifi` | POST | `{"ssid": "", "password": ""}` speichert die Zugangsdaten und baut die WLAN-Verbindung neu auf |

Fehler kommen als `{"error": "..."}` mit einem 4xx-Status. Der Body einer
Anfrage ist auf 8192 Bytes begrenzt.

`PUT /api/settings` liefert die gespeicherten Einstellungen und dazu
`"saved": true|false`. `false` bedeutet, dass der Flash nicht geschrieben
werden konnte. Flippgeschwindigkeit, Übergang und Zeitzone greifen sofort.

Im Access-Point-Modus beantwortet die Platine die üblichen Anfragen eines
Captive Portals (`/generate_204`, `/hotspot-detect.html`, `/canonical.html`,
`/connecttest.txt` und `/ncsi.txt`) mit einer Weiterleitung auf ihre eigene
Seite. Jeder andere unbekannte Pfad liefert `404`.

### Fahrplan-API

Für `chain`, `hostname` und die Fahrplan-URL gilt das oben Gesagte. Die
Fahrplan-API braucht ein Bearer-Token aus dem Hub-Benutzerprofil
(„API token“). Es wird als `Authorization: Bearer <token>` gesendet. Die
Standard-URL ist `https://api.events.ccc.de/congress/2026`. Die Firmware
fragt bei dieser API (Version 2) `/rooms/`, `/events/?current=true` und
`/events/?upcoming=true&startBefore=...` ab und braucht dafür eine
synchronisierte Uhr (SNTP).

## WebSocket `/ws`

Textframes sind JSON, Binärframes enthalten einen rohen Frame im oben
beschriebenen Format. Der Server sendet zuerst `hello`, dann einen
Binärframe, und hält den Client ab dann auf dem Laufenden.

Vom Server zum Client:

```json
{"t": "hello", "w": 112, "h": 16, "nodes": 1, "board": 1, "boards": 1,
 "panels_per_node": 4, "panel_w": 28, "version": "0.0.1",
 "modes": ["ticker", "canvas", "life", "pong", "schedule", "clock"]}
{"t": "state", "mode": "life", "gen": 12, "pop": 340, "fps": 9,
  "life": {"running": true, "rule": "conway", "speed": 10, "wrap": true},
  "pong": {"ball": [55.5, 8.2],
           "left": {"y": 6, "score": 2, "dir": 0, "player": "web", "joined": true},
           "right": {"y": 9, "score": 1, "dir": -1, "player": "cpu", "joined": false},
           "serving": true,
           "options": {"speed": "normal", "paddle": "normal", "score": 7, "cpu": "normal", "paused": false}},
  "clock": {"hours12": false, "delay": 40, "direction": "up", "synced": true},
  "nodes": [{"addr": 1, "online": true}], "clients": 2}
{"t": "reply", "id": 7, "text": "mode: life\n"}
{"t": "log", "text": "..."}
```

`state` kommt etwa 5-mal pro Sekunde. `life`, `pong` und `clock` sind
`null`, wenn der Modus nicht aktiv ist. `state.mode` nennt immer den Modus,
der auf dem Panel aktiv ist, nie einen ausstehenden.

`hello.w` ist die Breite des Frames: beim Master das ganze virtuelle
Display, bei einem Slave der Bildausschnitt der eigenen Platine. `nodes`
ist die Zahl der Platinen, die der Frame abdeckt. `panels_per_node` gibt
an, wie viele Module mit 28 px jede davon hat (für die Lücken in der
Vorschau). `modes` führt die Modi auf, mit denen diese Firmware gebaut
wurde, in der Reihenfolge, in der das Gerät sie auflistet. Dieselbe Liste
steht in `/api/status`. Ein Modus, der nicht darin vorkommt, antwortet
`unknown mode`.

Binärframes werden gesendet, unmittelbar bevor der Controller die Dots für
ein neues Bild flippt. So kann ein Client synchron zum echten Panel
animieren (`display.transition`, `display.flip_speed`). Frames können
übersprungen werden, wenn ein Client beschäftigt ist. Der neueste Frame
wird aber immer gesendet, und `/api/frame` liefert immer das aktuelle Bild.
`pong.ball` ist in Pixeln angegeben (Float), bei den Schlägern ist `y` das
oberste Pixel. `player` ist `"web"` (jemand hat die Seite übernommen),
`"cpu"` oder `null`. `pong.options.score` ist die Punktzahl, bis zu der
ein Spiel geht (0 = endlos). `clock.delay` sind die Millisekunden zwischen
zwei Karten der Split-Flap-Ziffern. `clock.synced` sagt, ob das Gerät die
Uhrzeit hat. Falls nicht, zeigt es `--:--`.

Von Client zum Server:

```json
{"t": "mode", "mode": "life"}
{"t": "text", "text": "hello congress"}
{"t": "draw", "pts": [[3, 4, 1], [3, 5, 1]]}
{"t": "canvas", "action": "clear | fill | invert | random"}
{"t": "life", "action": "pause | play | random | clear"}
{"t": "life", "rule": "conway | highlife | daynight | seeds | maze"}
{"t": "life", "speed": 10}
{"t": "life", "wrap": true}
{"t": "life", "tap": [x, y]}
{"t": "pong", "join": "left | right"}
{"t": "pong", "dir": {"side": "left", "dir": 1}}
{"t": "pong", "leave": "left"}
{"t": "pong", "action": "reset | pause | resume"}
{"t": "pong", "options": {"speed": "slow | normal | fast"}}
{"t": "pong", "options": {"paddle": "short | normal | long"}}
{"t": "pong", "options": {"cpu": "easy | normal | hard"}}
{"t": "pong", "options": {"score": 7}}
{"t": "clock", "options": {"hours12": true}}
{"t": "clock", "options": {"delay": 60}}
{"t": "clock", "options": {"direction": "up | down"}}
{"t": "led", "r": 0, "g": 255, "b": 0}
{"t": "led", "fade": "linear-medium"}
{"t": "cmd", "id": 7, "line": "life random"}
```

`draw` wechselt in den Canvas-Modus und setzt Pixel (`v` ist 1 oder 0).
Die Pong-Richtung ist `-1` (auf), `0` (Stopp) oder `1` (ab). Eine Seite
ohne Spieler steuert die CPU, Einzelspieler funktioniert also ohne
Übernehmen. Eine Verbindung darf beide Seiten übernehmen (zwei Spieler an
einer Tastatur). Ihre Schläger werden frei, sobald der Socket geschlossen
wird. Pong- und Uhr-Optionen werden nicht gespeichert, sie werden mit dem
Gerät zurückgesetzt. In einer Nachricht dürfen mehrere Optionsschlüssel
stehen.

## Textbefehle

Die Groß- und Kleinschreibung spielt keine Rolle, ein Befehl pro Zeile.
Antworten sind einfacher Text.

```
help
status
mode                       zeigt den aktuellen Modus
mode ticker|canvas|life|pong|schedule|clock   (Aliase: draw=canvas, game=life, fahrplan=schedule)
text <message>             Ticker-Modus mit dieser Meldung
draw <x> <y> <0|1>         Pixel setzen (1) oder zurücksetzen (0), wechselt in den Canvas-Modus
draw clear|fill|invert|random
pen up|down                Stift aufsetzen oder anheben: bei aufgesetztem Stift zeichnet jede Bewegung eine Linie
move <dx> <dy>             bewegt den Cursor (auf das Panel begrenzt) und zeigt einen blinkenden Cursor
cursor <x> <y>
life pause|play|clear|random
life rule conway|highlife|daynight|seeds|maze
life speed <1-30>
life wrap on|off
pong join left|right           braucht eine Verbindung, wird über UDP ignoriert
pong up|down|stop [left|right]   bewegt den übernommenen Schläger oder den angegebenen
                                (für einmalige Transportwege wie UDP)
pong leave [left|right]
pong reset
pong speed slow|normal|fast
pong paddle short|normal|long
pong cpu easy|normal|hard
pong score <0-99>          Punkte bis zum Sieg, 0 = endlos
pong pause|resume
clock 12h|24h
clock delay <10-250>       Millisekunden pro Karte der Split-Flap-Ziffern
clock up|down              Drehrichtung der Klappen
fahrplan                   zeigt den Ladestatus (laufende und nächste Vorträge)
fahrplan refresh           jetzt neu laden
fahrplan url <url>         eine andere Fahrplan-API (Alias: schedule)
fahrplan token <token>     API-Token (Alias: schedule)
fahrplan lookahead <5-240> Minuten im Voraus, die geladen werden
panels <1-8>               diese Platine steuert n Module an ihrem Panel-Bus
chain <boards 1-8> [addr]  RS485-Kette, Platine 1 ist der Master (Neustart nötig)
chain off                  zurück zur Modulkette
chain status
led <r> <g> <b>            je 0-255, alle LEDs
led fade immediate|linear-slow|linear-medium|linear-quick|slide-slow|slide-medium|slide-quick
led type ws2812|ws2811|sk6812w   led count <1-300>   (Neustart nötig)
speed <pixels per second>
transition ltr|rtl|random|down|up
default <mode>
hostname <name>            mDNS- und DHCP-Name (Neustart nötig)
timezone [POSIX TZ]        zeigt oder setzt die Zeitzone, greift sofort
wifi                       Status
wifi ssid <ssid>
wifi pass <password>       leer oder 8 bis 63 Zeichen
wifi on|off                off bleibt über Neustarts hinweg erhalten
reboot
whoami
```

`?` ist dasselbe wie `help`. `text` wird auch als `ticker` akzeptiert.
Über Telnet schließen `exit` oder `quit` die Verbindung. Zeilen sind auf
300 Zeichen begrenzt.

Was ein Befehl dauerhaft ändert:
Flippgeschwindigkeit, Übergang, Standardmodus, Zeitzone, Displayaufbau,
Hostname, LED-Einrichtung und die Fahrplan-Quelle werden im Flash
gespeichert. Die Pong- und Uhr-Optionen werden nicht gespeichert.

## Schriftarten und Layouts

Die Firmware folgt Rainer Radows wwFlip-Schriftstrategie
([radow.org/flipdot](https://radow.org/flipdot/wwflip-font-1.php)): Eine
Schrift ist eine Sprungtabelle mit Offset und Breite je ASCII-Zeichen.
Zeichen, die eine Schrift nicht enthält, werden übersprungen. Die leere
Spalte zwischen zwei Zeichen kommt erst beim Zeichnen dazu.
`firmware/tools/gen_font.py` erzeugt `main/gfx/fonts.h` aus den Schriften
des 40C3 (OFL):

| Schrift | Höhe | Verwendung |
| --- | --- | --- |
| `flip7` | 7 Dots | Jersey 10: Zwei Zeilen passen auf ein 16-Dot-Modul |
| `flip16` | 16 Dots | Jersey 15: Füllt ein Modul |
| `digits6`, `digits10` | 6 / 10 Dots | Ziffern fester Breite, dazu `:` und `-`, für Uhr und Pong-Punktestand |

Welche Schrift ein Modus verwendet, hängt von der Breite des virtuellen
Displays ab. So bekommt jeder Aufbau von einem bis zu acht Modulen oder
einer RS485-Kette ein sinnvolles Bild:

| Modus | 1 Modul (28 px) | 2 Module (56 px) | 3–5 Module | 6–8 Module (ab 168 px) |
| --- | --- | --- | --- | --- |
| ticker | `flip7`, eine Zeile | `flip7` | `flip16` | `flip16` |
| schedule | eine laufende Zeile `NOW 11:00 Room: Title` | zwei Zeilen in `flip7`: Zeit und Ort über dem Titel. Eine Zeile, die passt, bleibt zentriert stehen, eine längere läuft durch | gleich | gleich |
| clock | `HH:MM` in `digits6` | `HH:MM` in `digits10`, `AM`/`PM` im 12-h-Modus | gleich | `HH:MM:SS` in `digits10` |
| pong | Punktestand in `digits6`, Geschwindigkeiten so herabgesetzt, dass der Ball etwa gleich lange zum Durchqueren braucht | | Punktestand in `digits10` | |
| life, canvas | das Feld ist das ganze Display | | | |

## RS485-Kette

Eine Platine ist der Master und rendert das virtuelle Display. Jede andere
ist ein Slave und zeigt ihren Bildausschnitt (ein Modul mit 28 × 16 Dots).
Alle Platinen laufen mit derselben Firmware. Topologie und Position sind
Einstellungen, Platine 1 ist der Master.

```
0xA5 0x5A | type | addr | len | payload | crc16 (2 Bytes, poly 0xA001, init 0xFFFF)
```

| type | payload | Antwort |
| --- | --- | --- |
| `0x01` FRAME | `56 * panels` Bytes, der Bildausschnitt der Platine (heute 56) | ACK |
| `0x02` CLEAR | – | ACK |
| `0x03` FILL | – | ACK |
| `0x04` PING | – | PONG |
| `0x05` PONG | – | – |
| `0x81` ACK | – | – |
| `0x82` NACK | – | – |

`addr` ist 1 bis 8 für eine einzelne Platine und 0 für Broadcast (keine
Antwort). Ein FRAME trägt die `56 * panels` Bytes einer Platine (heute 56,
je ein Modul). Die CRC umfasst `type`, `addr`, `len` und den Payload. Sie
wird mit dem niederwertigen Byte zuerst gesendet.

Zeitverhalten auf der Seite des Masters:

| Situation | Verhalten |
| --- | --- |
| Warten auf eine Antwort | 30 ms pro Platine und Frame |
| Eine Platine antwortet nicht | ihr Bildausschnitt wird 2 Sekunden lang übersprungen, damit sie nicht jeden Frame aufhält |
| Mehr als 3 Sekunden keine Änderung | alle Slaves werden alle 5 Sekunden gepingt |

Ein Slave antwortet auf jedes FRAME, CLEAR, FILL und PING mit ACK oder
PONG, bevor er die Daten anzeigt.

??? info "Altes binäres Protokoll (TCP 3000)"

    Das ist das Protokoll des alten `flipui`-Tools, so wie es
    `firmware/main/commandinterpreter.cpp` implementiert. Bytes statt Text.
    Es spricht immer nur die Module der eigenen Platine an. Das Ergebnis
    erscheint im Canvas-Modus.

    Antworten der Platine:

    | Byte | Bedeutung |
    | --- | --- |
    | `0x80` | ACK |
    | `0x83` | ungültiger Befehl |
    | `0x85` | Panel-Zustand unbekannt |
    | `0x86` | Adresse außerhalb des gültigen Bereichs |
    | `0x87` | Pufferüberlauf |

    Frames haben 2 Bytes pro Spalte, Bit 0 = oberste Zeile, sonst wie oben
    gepackt. Sie sind `28 * modules` Spalten breit.

    | Senden | Bedeutung | Antwort |
    | --- | --- | --- |
    | `0x90 L B0..B(L-1)` | Frame anzeigen | ACK |
    | `0x91` | alles löschen | ACK |
    | `0x92` | alles setzen | ACK |
    | `0x94 V X Y ...` | Pixel schreiben, `V X Y` wiederholen (`V` = 0 oder 1) bis `0x82` | ein Byte pro Pixel |
    | `0x95 D0 D1 M0 M1` | scrollt eine Spalte nach links. `D0` und `D1` sind die neue äußerst rechte Spalte (Zeilen 0–7 und 8–15). `M0` und `M1` werden angenommen, aber ignoriert: Alle Zeilen wandern | ACK |
    | `0xA0 R G B` dann `0x84` oder `0x82` | alle LEDs auf eine Farbe. `0x84` bedeutet, dass ein weiteres `R G B` folgt, `0x82` ist das Ende | ACK pro Farbe |
    | `0xA1 (A R G B) ... 0x82` | einzelne LEDs, Bit 7 von `A` muss 0 sein | ein Byte pro LED: ACK oder `0x86` |
    | `0xB0` | Frame lesen | Frame-Bytes oder `0x85` |
    | `0xB1 X Y` dann `0x84` oder `0x82` | Pixel lesen | pro Pixel `0x00`, `0x01`, `0x86` oder `0x85` |
    | `0xC0` | alle LEDs lesen | 3 Bytes pro LED, R G B |
    | `0xD0 M` | Anzeigemodus: 0 = jeder Dot wird neu angesteuert, 1 = nur Änderungen | ACK oder `0x86` |
    | `0xD1 LO HI` | Flippgeschwindigkeit in px/s, 100 bis 5000, wird gespeichert | ACK, außerhalb des Bereichs `0x86` |
    | `0xD2 M` | LED-Fade: 1 sofort, 2–4 linear von langsam bis schnell, 5–7 slide von langsam bis schnell | ACK oder `0x86` |
    | `0xD3 M` | Übergang: 1 ltr, 2 rtl, 3 random, 4 down, 5 up, wird gespeichert | ACK oder `0x86` |
    | `0xE0` | Anzeigemodus lesen | `0x00` oder `0x01` |
    | `0xE1` | Flippgeschwindigkeit lesen | `LO HI` |
    | `0xE2` | LED-Fade lesen | Modus-Byte |
    | `0xE3` | Übergang lesen | Index 1 bis 5 |
    | `0x81` | whoami | `0x70 0x07` |
    | `0xE5` | Debug: gibt Heap- und Task-Werte auf der USB-Konsole aus | ACK |

    Alles andere beantwortet die Platine mit `0x83`. `0x82` ist das
    Stopp-Byte, `0x84` setzt die Folge fort.
