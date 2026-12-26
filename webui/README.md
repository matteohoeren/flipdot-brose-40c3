# Web UI

Das Web UI besteht aus einer einzigen HTML-Datei. `pnpm build` erzeugt
`dist/index.html` mit JavaScript, CSS und Schriften. Die Firmware bettet diese
Datei in den ESP32-Flash ein. Die Seite spricht WebSocket `/ws` für Zustand und Binärframes
und REST `/api/*` für Status, Einstellungen, Fahrplan, WLAN und das erste Bild.
Die Formate stehen im [Protokoll](../docs/PROTOCOL.md).

## Starten und bauen

```sh
pnpm install
pnpm dev        # Entwicklungsserver mit HMR. Zielgerät bei Bedarf in vite.config.ts eintragen
pnpm build      # Typprüfung und Build nach dist/index.html
```

Die Ausgabe ist etwa 260 KB groß, davon entfallen rund 175 KB auf die drei
eingebetteten WOFF2-Schriften.

## Ohne Platine ausprobieren

```sh
pnpm build && pnpm mock     # http://localhost:8099
```

`mock/device.cjs` ersetzt die Firmware: Es liefert die gebaute Seite aus,
spricht WebSocket und REST und lässt alle sechs Modi auf einem simulierten
Panel laufen. Dafür liest es die generierte `firmware/main/gfx/fonts.h` und
zeigt dieselben Jersey-10- und Jersey-15-Pixelfonts wie die Anzeige.

Der Mock übernimmt auch die Layoutregeln: Schriften und zweizeilige Layouts
nach Displaybreite, skalierte Pong-Geschwindigkeit und die Split-Flap-Uhr mit
POSIX-Zeitzone. Frames werden wie in der Firmware gesendet, einer pro Bild,
solange blockiert, wie die Dots zum Flippen bräuchten. Topologie, Hostname und
LED-Einstellungen setzt sein `reboot`-Befehl um.

## Seite bedienen

- **Modi:** Die Anzeige folgt dem Reiter und umgekehrt. Ein Wechsel über
  Telnet oder ein zweites Gerät bewegt den Reiter mit.
- **Pong:** Seite übernehmen und ▲/▼ gedrückt halten, oder Tasten nutzen.
  `W`/`S` und `↑`/`↓` steuern jeweils die übernommene Seite. „2 players on
  this keyboard“ gibt `W`/`S` dem linken und `↑`/`↓` rechten Spieler. Für zwei
  Personen übernimmt jedes Gerät eine Seite. Ein Tastendruck ohne übernommene
  Seite steigt links ein. Ballgeschwindigkeit, Schlägerlänge, CPU-Stärke und
  Siegpunkte stehen im Modus-Panel.
- **Uhr:** 12/24 h, Drehrichtung und Klappgeschwindigkeit stehen im
  Modus-Panel, die Zeitzone in den Einstellungen.
- **Einstellungen:** Das Zahnrad öffnet ein Overlay über der Seite. Vorschau
  und Modus-Panel bleiben an ihrem Platz. Displayaufbau (Modulkette oder
  RS485-Kette), LED-Anzahl und Typ, Hostname und Zeitzone gelten nach einem
  Neustart. Das Overlay bietet ihn an, wenn nötig.

??? info "Quellcode-Layout"
    ```text
    src/
      App.tsx            Seitenlayout, Statuspolling, Modus- und Reiter-Sync, Einstellungen
      store.ts, useStore.ts   kleiner externer Store und Hook
      socket.ts          WebSocket mit Reconnect/Backoff, send(), Log-Routing
      api.ts             REST-Helfer
      types.ts           Protokolltypen und Frame-Bithelfer
      DisplayPreview.tsx Canvas-Renderer: ein Rahmen pro Modul, ein Frame und Label pro
                         Board einer RS485-Kette, Zeilenumbruch, Zeicheneingabe
      panel.ts           virtuelles Flipdot-Panel: Dots in Reihenfolge und Geschwindigkeit
                         zum neuen Frame kippen
      TopBar.tsx, ModeSwitcher.tsx, QrBox.tsx, qr.ts (eigener QR-Encoder), icons.tsx
      panels/            Ticker (auch Canvas + Box), Life, Pong, Clock, Schedule
                         (Modus-Panel und Fahrplan), Terminal,
                         Settings (Overlay: Display, LEDs, Zeitzone, Fahrplanquelle,
                         Gerät, WLAN), DisplaySetup, Leds
      styles.css         normales CSS, Custom Properties, 40C3-Palette
    public/fonts/        selbst gehostete Schriften, über url() in styles.css eingebettet
    ```

## Schriften

- **Jersey 10**: Copyright 2024 The Jersey Project Authors, SIL Open Font
  License 1.1 (`jersey-10_License.txt`)
- **Hack**: Copyright 2018 Source Foundry Authors, MIT-Lizenz / abgeleitet
  von Bitstream Vera (`Hack-License.txt`)

Beide stammen unverändert aus dem 40C3-Styleguide.
