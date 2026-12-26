# Das Wiki

Die Website wird mit [MkDocs](https://www.mkdocs.org) und
[Material for MkDocs](https://squidfunk.github.io/mkdocs-material) gebaut,
im Stil des 40C3-Styleguides. GitHub Pages veröffentlicht sie bei jedem Push
nach `main` (`.github/workflows/pages.yml`).

Die Texte bleiben dort, wo sie im Repository hingehören. Vor jedem Build
sammelt sie `wiki/mkdocs_hook.py` in `wiki/.build`. Dieser Ordner ist
generiert und wird nicht committet.

| Seite | liegt in |
| --- | --- |
| Start | `wiki/pages/index.md` |
| FlipDot-Module | `docs/MODULES.md` |
| Brose | `docs/BROSE.md` |
| 60-Pin-Stecker | `docs/PINOUT.md` |
| Unsere Platine | `README.md` |
| Bauen, flashen, erste Schritte | `firmware/README.md` |
| Anzeigemodi | `docs/MODES.md` |
| Protokoll | `docs/PROTOCOL.md` |
| Web UI | `webui/README.md` |
| Web Flasher | `wiki/pages/flasher.md` |

Die Site ist unter https://fdot.matze.art/ erreichbar (Custom Domain, die
Datei `wiki/static/CNAME` gehört zu jedem Build dazu).

Beim Sammeln werden Links zwischen den Seiten umgeschrieben und Bilder
mitgenommen. Links auf andere Repository-Dateien zeigen nach GitHub. So bleibt
ein Text auch auf GitHub lesbar.

## Schreiben

Texte direkt in ihren Dateien ändern. Eine neue Seite braucht drei Zeilen in
`PAGES` und einen Eintrag in `NAV` in `wiki/mkdocs_hook.py`.

Der Stil ist knapp und direkt: zuerst das, was Leser brauchen, dann Details.
Fortgeschrittenes oder reine Referenz kommt in einen geschlossenen
`???`-Block. Quellen als Fußnoten nennen. Keine Bilder aus fremden Webseiten
übernehmen. Eigene Zeichnungen gehören neben die Seite oder nach
`docs/images/`.

## Bauen

```sh
uv run --python 3.12 --with-requirements wiki/requirements.txt -- mkdocs serve
uv run --python 3.12 --with-requirements wiki/requirements.txt -- mkdocs build --strict
```

`serve` öffnet die Seite unter dem Pfad der veröffentlichten Site:
http://127.0.0.1:8000/. Bei Änderungen lädt sie neu.
`--strict` lässt den Build bei kaputten Links und Warnungen scheitern. So
läuft es auch im Pages-Workflow.

## Web Flasher

Die Seite `wiki/pages/flasher.md` nutzt [ESP Web Tools](https://esphome.github.io/esp-web-tools/).
Das npm-Paket ist nicht direkt im Browser lauffähig (die Importe in
`install-button.js` haben keine Endung), deshalb liegt dort ein gebündeltes
`install-button.js`. Für eine neue Version:

```sh
npm pack esp-web-tools@VERSION && tar xzf esp-web-tools-*.tgz
cd package && npm install --ignore-scripts
npx esbuild dist/install-button.js --bundle --format=iife --minify \
  --target=es2020 --legal-comments=inline --outfile=wiki/static/assets/esp-web-tools/install-button.js
cp LICENSE wiki/static/assets/esp-web-tools/
```

Die Firmware selbst liefert `firmware/tools/webflash_manifest.py`, lokal
nach `wiki/static/firmware/latest/` (wird nicht committet). Auf GitHub Pages
legt sie der Pages-Workflow dorthin.

## Layout

| Pfad | Inhalt |
| --- | --- |
| `mkdocs.yml` im Repository-Stamm | Site, Theme, Erweiterungen |
| `wiki/mkdocs_hook.py` | welche Datei welche Seite wird, Link-Umschreibung |
| `wiki/pages/index.md` | Startseite |
| `wiki/static/assets/css/40c3.css` | Farben, Schriften, Boxen |
| `wiki/static/assets/40c3/` | Schriften, Logo und Icon aus dem Styleguide (CC0) |
| `wiki/static/assets/esp-web-tools/` | ESP Web Tools für den Web Flasher (Apache-2.0), siehe unten |
| `wiki/static/CNAME` | die Domain der Site |
| `wiki/static/firmware/` | Firmware für den Web Flasher, lokal generiert, wird nicht committet |
| `wiki/overrides/` | die eine abweichende Material-Vorlage mit dem Stift-Button |
