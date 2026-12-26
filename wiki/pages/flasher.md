Die Firmware ohne Installation direkt aus dem Browser auf die Platine
schreiben. Dazu braucht es ein USB-Kabel und einen Browser mit Web Serial:
Chrome, Edge, Opera oder Firefox auf dem Desktop.

## Installieren oder aktualisieren

<div class="c3-flash">
  <p>Aktuelle Version: <span id="fw-version">wird geladen …</span></p>
  <div class="c3-flash-choice">
    <h3>Komplett installieren</h3>
    <p>Bootloader, Partitionstabelle und Firmware. Für eine neue Platine, und
      wenn nach einem Update etwas nicht mehr läuft. Die Abfrage, ob der
      Flash vorher gelöscht wird, bejaht dann: Damit sind auch alte WLAN-
      und Einstellungsdaten weg.</p>
    <esp-web-install-button manifest="../firmware/latest/manifest.json">
      <button slot="activate">Verbinden und installieren</button>
      <span slot="unsupported">Dieser Browser kann nicht über USB flashen.
        Nimm Chrome, Edge, Opera oder Firefox auf dem Desktop.</span>
      <span slot="not-allowed">Das Flashen geht nur über HTTPS.</span>
    </esp-web-install-button>
  </div>
  <div class="c3-flash-choice">
    <h3>Aktualisieren</h3>
    <p>Nur die Firmware. WLAN, Modul- und Anzeige-Einstellungen bleiben
      erhalten. Nur verwenden, wenn Bootloader und Partitionstabelle seit
      der installierten Version nicht geändert wurden.</p>
    <esp-web-install-button manifest="../firmware/latest/manifest-update.json">
      <button slot="activate">Verbinden und aktualisieren</button>
      <span slot="unsupported">Dieser Browser kann nicht über USB flashen.
        Nimm Chrome, Edge, Opera oder Firefox auf dem Desktop.</span>
      <span slot="not-allowed">Das Flashen geht nur über HTTPS.</span>
    </esp-web-install-button>
  </div>
</div>

<script type="module" src="../assets/esp-web-tools/install-button.js"></script>
<script>
  fetch("../firmware/latest/manifest.json")
    .then((r) => r.json())
    .then((m) => { document.getElementById("fw-version").textContent = m.version; })
    .catch(() => {
      document.getElementById("fw-version").textContent =
        "(lokal nicht vorhanden: firmware/tools/webflash_manifest.py ausführen)";
    });
</script>

## So läuft es ab

1. Platine per USB verbinden. Zum Flashen reicht das, die 24 V für die
   Module brauchen es dafür nicht.
2. Einen der beiden Knöpfe drücken und den Port wählen. Der CH340 der Platine
   heißt `usbserial` oder `wchusbserial` (macOS), `CH340` (Windows) oder
   `ttyUSB0` (Linux).
3. *Install* bestätigen und warten, bis der Fortschritt bei 100 % ist. Die
   Platine startet danach neu.
4. Weiter bei [Erster Start](firmware.md#erster-start): WLAN einrichten
   über den Access Point der Platine.

!!! tip "Kein Programm darf den Port belegt haben"
    Schließe `idf.py monitor`, Arduino IDE und andere serielle Programme,
    bevor du dich verbindest. Sonst erscheint der Port nicht in der Liste
    oder das Flashen bricht ab.

!!! warning "Noch nicht auf echter Hardware geprüft"
    Die Firmware ist ohne Platine in der Hand entstanden. Prüfe nach dem
    Flashen Pinbelegung und Flipp-Timing zuerst mit strombegrenztem
    Netzteil, siehe [Bauen, flashen, erste Schritte](firmware.md).

## Wenn es hakt

**Der Port fehlt in der Liste.**
: Anderes Programm am Port schließen, Kabel prüfen (manche laden nur) und
den Stecker einmal ziehen. Auf Windows hilft ein aktueller CH340-Treiber.

**Der Flash startet nicht oder bricht ab.**
: Die Platine von Hand in den Bootloader bringen: `BOOT` gedrückt halten,
kurz `RESET` drücken, `BOOT` loslassen. Dann erneut verbinden.

**Die Platine tut nach dem Flashen nichts.**
: Komplett installieren und dabei das Löschen des Flashs bestätigen.

## Ohne Browser

Die Dateien liegen unter `firmware/latest/` auf dieser Website. Mit
[esptool](https://github.com/espressif/esptool) geht dasselbe von der
Kommandozeile:

```sh
pip install esptool
cd /tmp && mkdir -p fd && cd fd
for f in bootloader.bin partition-table.bin flipdot.bin; do
  curl -O https://fdot.matze.art/firmware/latest/$f
done
esptool.py --chip esp32 write_flash 0x1000 bootloader.bin \
  0x8000 partition-table.bin 0x20000 flipdot.bin
```

Wer selbst baut, bekommt die Dateien mit `idf.py build` und einen
Web-Flasher-Ordner mit `python tools/webflash_manifest.py build ZIEL` im
Verzeichnis `firmware/`.

??? info "Wie der Flasher aufgebaut ist"
    Die Knöpfe sind [ESP Web Tools](https://esphome.github.io/esp-web-tools/)
    (Apache-2.0, in `wiki/static/assets/esp-web-tools/` selbst gehostet).
    Das Skript `firmware/tools/webflash_manifest.py` sammelt nach dem Build
    die Dateien und schreibt die beiden Manifests. Bei jedem Push nach
    `main` baut GitHub Actions die Firmware und legt sie unter
    `firmware/<version>/` und `firmware/latest/` auf die Website ab.
