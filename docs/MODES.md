# Anzeigemodi

Auf der Platine läuft genau ein *Display-Modus*. Web UI, Telnet, UDP, USB und
das alte TCP-Protokoll führen alle in dieselbe Engine. Ein Modus verhält sich
deshalb gleich, egal wo er gesteuert wird. Die Formate stehen im
[Protokoll](PROTOCOL.md).

| Modus | Funktion | Braucht |
| --- | --- | --- |
| [`ticker`](#ticker) | Laufschrift, wiederholt sich | nichts |
| [`canvas`](#canvas) | gemeinsame Zeichnung für alle | nichts |
| [`life`](#life) | Game of Life mit fünf Regeln | nichts |
| [`pong`](#pong) | zwei Schläger, gegen einen Menschen oder die CPU | nichts |
| [`schedule`](#schedule) | laufende und kommende Vorträge | WLAN, Zeit, API-Token |
| [`clock`](#clock) | Split-Flap-Uhr | WLAN für die Zeit |

```sh
mode life          # per Telnet, USB oder UDP. Im Web UI gibt es den Moduswechsel
default life       # hierher fällt die Anzeige zurück
```

`default` wird gespeichert, Werkseinstellung ist `life`. Nach `idle_timeout`
Sekunden ohne Eingabe kehrt die Anzeige dorthin zurück. Voreingestellt sind
300 Sekunden, die Startmeldung bleibt 60 Sekunden. Nur `ticker`, `canvas` und
ein `pong` ohne Spieler werden unterbrochen. `life`, `schedule` und `clock`
bleiben bis zum nächsten Moduswechsel.

## Was alle Modi gemeinsam haben

- **Das ganze virtuelle Display ist die Zeichenfläche.** Ein Modul hat
  28 × 16 Dots. Bei mehreren Modulen oder einer RS485-Kette passen die Modi
  ihr Layout der Gesamtbreite an.
- **Flippgeschwindigkeit und Übergang gehören zur Anzeige, nicht zum Modus.**
  `speed` legt fest, wie viele Dots pro Sekunde flippen dürfen (100 bis 5000,
  Standard 2000). `transition` legt die Reihenfolge fest: `ltr`, `rtl`,
  `random`, `down` oder `up`. Beide Einstellungen werden gespeichert.
- **Es ist immer nur ein Modus aktiv.** Der Wechsel passiert sofort. Zustände
  wie das Canvas-Bild oder der Pong-Score bleiben bis zum Neustart erhalten,
  auch wenn der Modus im Hintergrund ist.

## Ticker

Zeigt eine Meldung von rechts nach links, pixelweise, mit zwei Sekunden Pause
am Ende. Bis zu 160 Zeichen sind möglich. Zeichen ohne Glyph in der Schrift
werden übersprungen.

```sh
text hello congress
```

Die Meldung wird nicht gespeichert. `mode ticker` ohne neuen Text zeigt
`FLIPDOT`. Auch nach einem Wechsel in einen anderen Modus gilt wieder dieser
Standardtext.

## Canvas

Eine gemeinsame Zeichnung, auf der jede Verbindung zeichnen kann. Ein
Zeichenbefehl aus einem anderen Modus wechselt automatisch ins Canvas.

```sh
draw 3 4 1               Pixel setzen
draw clear|fill|invert|random
pen down                 Cursorbewegung zeichnet eine Linie
move 4 0                 Cursor bewegen, begrenzt auf das Display
cursor 10 7              Cursor positionieren
```

Nach der letzten Bewegung blinkt der Cursor zehn Sekunden lang. Das alte
binäre Protokoll auf Port 3000 und damit das frühere `flipui` zeichnet in
dieselbe Fläche.

## Life

Conways Game of Life auf dem ganzen Display. Das Feld ist nur 16 Dots hoch,
deshalb werden die Ränder standardmäßig zusammengefaltet. Ohne Wrap sterben
Muster am Rand.

```sh
life random|clear        neu beginnen
life pause|play
life rule conway|highlife|daynight|seeds|maze
life speed 10            Generationen pro Sekunde, 1 bis 30
life wrap on|off
```

| Regel | Geburt bei | Überleben bei |
| --- | --- | --- |
| `conway` | 3 | 2, 3 |
| `highlife` | 3, 6 | 2, 3 |
| `daynight` | 3, 6, 7, 8 | 3, 4, 6, 7, 8 |
| `seeds` | 2 | keine |
| `maze` | 3 | 1, 2, 3, 4, 5 |

Das Feld startet zufällig. Nach 45 unveränderten Generationen oder beim
Aussterben wird es neu gefüllt. Über das Web UI kann ein einzelner Dot
gesetzt oder gelöscht werden (`life tap`), etwa für einen Gleiter.

## Pong

Zwei Schläger und ein Ball auf dem ganzen Display. Jede Seite wird von der
Verbindung gesteuert, die sie übernommen hat. Ohne Spieler übernimmt die CPU.
So funktioniert das Spiel allein, zu zweit oder ganz ohne Zuschauer.

```sh
pong join left|right     Seite übernehmen. Eine Verbindung darf beide halten
pong up|down|stop        eigenen Schläger bewegen, optional mit left|right
pong leave
pong speed slow|normal|fast      Ballgeschwindigkeit
pong paddle short|normal|long    3, 4 oder 6 Dots
pong cpu easy|normal|hard
pong score 7             Punkte bis zum Sieg, 0 = endlos
pong reset               neues Spiel
pong pause|resume
```

Das Spiel beginnt mit einem Aufschlag. Wer die Punktzahl zuerst erreicht,
gewinnt. Danach stehen beide Seiten wieder bei 0. Die Optionen werden nicht
gespeichert und verschwinden nach einem Neustart.

## Schedule

Zeigt laufende und kommende Vorträge aus der Fahrplan-API. Standardquelle ist
`https://api.events.ccc.de/congress/2026`. Dafür sind ein Bearer-Token aus dem
Hub („API token“ im Benutzerprofil) und eine synchronisierte Uhr nötig.

```sh
fahrplan                     Status: laufende und nächste Vorträge
fahrplan refresh             jetzt neu laden
fahrplan url <url>           andere Fahrplan-API, Alias: schedule
fahrplan token <token>
fahrplan lookahead 45        Minuten im Voraus, 5 bis 240
```

Laufende Vorträge kommen zuerst, danach die kommenden, bis zu zehn im
Wechsel. Jeder bleibt so lange stehen, bis seine Zeilen durchgelaufen sind.
Passt ein Vortrag vollständig ins Bild, bleibt er sechs Sekunden. URL, Token
und Lookahead werden gespeichert.

## Clock

Eine Split-Flap-Uhr: Jede Ziffer klappt durch die Karten zwischen altem und
neuem Wert. Alle Ziffern, die sich ändern, drehen gemeinsam, eine neue Minute wird so zu einem
kurzen Flackern, eine neue Stunde dauert etwas länger.

```sh
clock 12h|24h
clock delay 40           Millisekunden pro Karte, 10 bis 250
clock up|down            Drehrichtung der Klappen
timezone CET-1CEST,M3.5.0,M10.5.0/3
```

Die Zeit kommt per SNTP aus dem Netz. `timezone` setzt die Zone als
POSIX-TZ-Zeichenkette und wird gespeichert, Standard ist Mitteleuropäische
Zeit. Bis die Zeit synchronisiert ist, zeigt die Uhr `--:--`. Die Optionen
der Uhr selbst werden nicht gespeichert.

## Layout je Displaybreite

Jeder Modus wählt sein Layout nach der Breite des virtuellen Displays. So
läuft dieselbe Firmware auf einem Modul, auf acht Modulen oder als Master
einer RS485-Kette.

| Modus | 1 Modul | 2 Module | 3–5 Module | 6–8 Module |
| --- | --- | --- | --- | --- |
| ticker | 7-Dot-Font | 7-Dot-Font | 16-Dot-Font | 16-Dot-Font |
| schedule | eine laufende Zeile: `NOW 11:00 Room: Title` | zwei Zeilen, Zeit und Ort über dem Titel | gleich | gleich |
| clock | `HH:MM`, kleine Ziffern | `HH:MM`, große Ziffern, `AM`/`PM` bei 12 h | gleich | `HH:MM:SS` |
| pong | kleine Punkteanzeige, Geschwindigkeiten an das schmale Feld angepasst | | große Punkteanzeige | |
| life, canvas | das Feld ist das ganze Display | | | |

Die Schriften erzeugt `firmware/tools/gen_font.py` aus den 40C3-Schriften.
Mehr dazu bei [Schriftarten und Layouts](PROTOCOL.md).

??? info "Modi beim Bauen auswählen"
    Standardmäßig sind alle sechs Modi enthalten. Unter `idf.py menuconfig`,
    Eintrag *Flipdot display modes*, lassen sich `life`, `pong`, `schedule`
    und `clock` einzeln abschalten. Ein abgeschalteter Modus wird nicht
    mitkompiliert:

    - Seine Befehle antworten `ERR: unknown command, try 'help'`, `mode`
      antwortet `ERR: unknown mode`.
    - Er fehlt in `help`, in `/api/status` und in der WebSocket-Begrüßung
      `hello`. Das Web UI zeigt dann keinen eigenen Reiter.
    - Ein gespeicherter Standardmodus fällt auf `life` zurück, oder auf
      `ticker`, wenn `life` ebenfalls fehlt.

    `ticker` und `canvas` sind immer enthalten: Die Startmeldung ist ein
    Ticker, und Zeichnen landet immer im Canvas.

    | Abgeschaltet | Ersparnis |
    | --- | --- |
    | `schedule` | etwa 170 KB Flash. TLS-Stack und HTTP-Client entfallen mit |
    | `life`, `clock` | je einige KB |

??? info "Eigenen Modus schreiben"
    Ein Modus ist ein Ordner unter `firmware/main/modes/`, benannt nach dem
    Modus. `firmware/main/modes/example/` ist ein kleines, vollständiges
    Beispiel: Ein Dot springt über das Display, dazu gibt es einen Befehl,
    eine WebSocket-Nachricht und einen Status. Es ist standardmäßig
    abgeschaltet.

    ```text
    modes/starfield/
      mode.cpp      der Modus, endet mit REGISTER_MODE(StarfieldMode, starfield, 70)
      Kconfig       optional: macht den Modus beim Bauen abschaltbar
    ```

    Ein Ordner mit `Kconfig` wird nur gebaut, wenn seine Option aktiv ist.
    Sie heißt `FLIPDOT_MODE_STARFIELD`, abgeleitet aus dem Ordnernamen. Ohne
    `Kconfig` wird der Ordner immer gebaut. CMake sammelt die Ordner selbst
    ein. Außen muss nichts geändert werden. Der Name erscheint automatisch in
    `mode`, `default`, `help` und im Web UI. Einem unbekannten Modus gibt das
    Web UI einen Reiter mit Namen und Terminal. Ein eigenes Panel ist eine
    Datei unter `webui/src/panels/`.

    ### Die Klasse

    Ein Modus erbt von `fd::Mode` (`engine/mode.h`). Er läuft nur in der
    Engine-Task und braucht deshalb keine Locks:

    ```cpp
    class StarfieldMode : public Mode {
    public:
        explicit StarfieldMode(int width) : width_(width) {}

        // wird aktiver Modus; `previous` ist der vorher angezeigte Modus
        void enter(int64_t now, ModeId previous) override;
        // malt den ganzen Frame und liefert die Wartezeit bis zum nächsten
        // Aufruf in Mikrosekunden
        int tick(int64_t now, Frame& out) override;
        // ein Befehl dieses Modus ist eingetroffen (Event::Mode)
        void handle(const Event& e, int64_t now) override;
        // true, wenn das Idle-Timeout an den Standardmodus zurückgeben darf
        bool yields() const override { return true; }
    };

    REGISTER_MODE(StarfieldMode, starfield, 70)
    ```

    `Frame` ist das virtuelle Display, ein Bit pro Dot, spaltenweise.
    `REGISTER_MODE` bekommt die Klasse, den Ordnernamen und die Position in
    den Listen der Schnittstellen: `ticker` 10, `canvas` 20, `life` 30,
    `pong` 40, `schedule` 50, `clock` 60. Weitere Zeichenketten sind Aliase,
    etwa `"game"` für `life`. Der Name wird in allen Schnittstellen und in den
    gespeicherten Einstellungen verwendet und darf höchstens 11 Zeichen haben.

    ### Befehle und Status

    Befehle erreichen den Modus als `Event` vom Typ `Event::Mode`. `e.a` ist
    die Modus-ID, `e.b` eine vom Modus definierte Aktion, `e.c` und `e.d`
    enthalten Argumente, `e.session` sagt, wer gefragt hat. Das Ereignis
    kommt auch an, wenn der Modus nicht aktiv ist.

    | Methode | Aufgerufen für | In den vorhandenen Modi |
    | --- | --- | --- |
    | `textCommands()`, `help()` | das erste Wort einer Textzeile | `life`, `pong`, `clock`, `text`, `draw`, `fahrplan` |
    | `command(args, from)` | eine Zeile, die mit einem dieser Wörter beginnt (`args[0]` ist das Wort) | die Textbefehle |
    | `websocketTypes()` | das `"t"` einer WebSocket-Nachricht | `life`, `pong`, `clock`, `text`, `draw`, `canvas` |
    | `websocket(json, from)` | eine Nachricht mit einem dieser Typen | die WebSocket-Nachrichten |
    | `writeStatus()` | von der Engine, bei jedem Frame | das, was `statusJson()` zeigt |
    | `statusJson(state, ...)` | der `"state"`-Push, während der Modus läuft | `life`, `pong`, `clock` |
    | `registerRest(server)` | einmal beim Start des HTTP-Servers | `/api/schedule` |
    | `sessionEnded(session)` | eine Verbindung mit Befehlen ist beendet | gibt übernommene Pong-Schläger frei |

    `command()` baut ein Event, legt es mit `engine.post(e)` in die Warteschlange
    und liefert die Antwort. `engine.setMode(id())` wechselt zum Modus. Wer
    einen Status hat, setzt `hasStatus()` auf true. Dann wird sein Anteil an
    der Statusmeldung gesendet, in einem anderen Modus als `null`.
