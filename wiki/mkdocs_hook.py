"""Assemble the wiki out of the Markdown files that live in the repository.

The documentation stays where it is (``README.md``, ``firmware/README.md``,
``docs/``).  Before every build this hook copies those files into
``wiki/.build``, which MkDocs then renders:

* links between the documents become links between the wiki pages,
* links to other files in the repository (sources, gerbers, ...) point to
  GitHub, so the wiki never ships the whole repository,
* images are copied next to the pages,
* the leading level one heading is dropped. The navigation supplies the title.

Run it with ``mkdocs build`` or ``mkdocs serve``. Nothing in ``wiki/.build``
is meant to be edited or committed.  Files there are only rewritten when
their content changes, because ``mkdocs serve`` watches the folder.
"""

from __future__ import annotations

import json
import posixpath
import re
import shutil
from pathlib import Path
from urllib.parse import unquote, urlsplit

ROOT = Path(__file__).resolve().parent.parent
WIKI = ROOT / "wiki"
BUILD = WIKI / ".build"

# (file in the repository, page in the wiki, title).  The home page is
# written in ``wiki/pages`` and has no source file.
PAGES = [
    (None, "index.md", None),
    ("docs/MODULES.md", "modules.md", "FlipDot-Module"),
    ("docs/BROSE.md", "brose.md", "Brose"),
    ("docs/PINOUT.md", "pinout.md", "60-Pin-Stecker"),
    ("README.md", "hardware.md", "Unsere Platine"),
    ("firmware/README.md", "firmware.md", "Bauen, flashen, erste Schritte"),
    ("wiki/pages/flasher.md", "flasher.md", "Web Flasher"),
    ("docs/MODES.md", "modes.md", "Anzeigemodi"),
    ("docs/PROTOCOL.md", "protocol.md", "Protokoll"),
    ("webui/README.md", "webui.md", "Web UI"),
]

NAV = [
    "index.md",
    {
        "Hardware": [
            {"FlipDot-Module": ["modules.md", "brose.md", "pinout.md"]},
            "hardware.md",
        ]
    },
    {"Firmware": ["firmware.md", "flasher.md", "modes.md"]},
    {"Ansteuerung": ["protocol.md", "webui.md"]},
]

# Branch that links into the repository point to.
BRANCH = "main"

IMAGE_SUFFIXES = {".png", ".svg", ".jpg", ".jpeg", ".gif", ".webp"}

# Inline code or a Markdown link, in a line that is not a code fence.
_TOKEN = re.compile(r"(?P<code>`+)[^`\n]*(?P=code)|\]\((?P<url>[^)\s]+)\)")
_H1 = re.compile(r"\A[ \t]*# [^\n]*\n+")
_FRONT_MATTER = re.compile(r"\A---\n.*?\n---\n", re.DOTALL)


def _source_path(file_name: str | None) -> Path:
    """Where a page is written: its file in the repository, or the home page."""
    if file_name is None:
        return WIKI / "pages" / "index.md"
    return ROOT / file_name


def _fences(line: str, state: dict) -> bool:
    """Track fenced code blocks; True if ``line`` is inside one."""
    stripped = line.lstrip()
    if state.get("mark"):
        if stripped.startswith(state["mark"]):
            state["mark"] = None
        return True
    match = re.match(r"(`{3,}|~{3,})", stripped)
    if match:
        state["mark"] = match[1]
        return True
    return False


def _rewrite(
    text: str,
    page: str,
    page_of: dict[Path, str],
    targets: set[str],
    page_dir: Path,
    repo_url: str,
) -> str:
    """Rewrite the relative links of one document."""

    def replace(match: re.Match) -> str:
        url = match["url"]
        if url.startswith("\\"):
            return match[0]
        parts = urlsplit(url)
        if parts.scheme or parts.netloc:
            return match[0]
        path = unquote(parts.path)
        if not path:
            return match[0]

        absolute = (page_dir / path).resolve()
        tail = ("?" + parts.query if parts.query else "") + (
            "#" + parts.fragment if parts.fragment else ""
        )
        if absolute in page_of:
            new = posixpath.relpath(page_of[absolute], posixpath.dirname(page))
        elif (BUILD / path).exists() or path in targets:
            # a generated page or a static file, written next to the pages
            # (wiki/pages) or already in the build. The target list covers
            # pages that are written after this one, like index.md first.
            return match[0]
        elif absolute.suffix.lower() in IMAGE_SUFFIXES and absolute.is_file():
            # Images are the only files besides the pages that go to the site.
            new = f"assets/images/{page[:-3]}_{absolute.name}"
            _sync(absolute, BUILD / new)
        else:
            # Not looked up on disk: the file may be left out of the
            # checkout (CI has no build folders). The link goes to GitHub
            # either way, so a local build and CI render the same page.
            kind = "tree" if absolute.is_dir() else "blob"
            new = f"{repo_url}/{kind}/{BRANCH}/{posixpath.normpath(path)}"
        return f"]({new}{tail})"

    state: dict = {}
    lines = []
    for line in text.split("\n"):
        if _fences(line, state):
            lines.append(line)
        else:
            lines.append(_TOKEN.sub(lambda m: m[0] if m["code"] else replace(m), line))
    return "\n".join(lines)


def _sync(source: Path, target: Path) -> None:
    """Copy ``source`` onto ``target`` without touching files that are already
    up to date.  ``mkdocs serve`` watches the build folder and rebuilds on
    every change, so rewriting unchanged files would never let it settle."""
    if target.is_file() and target.read_bytes() == source.read_bytes():
        return
    target.parent.mkdir(parents=True, exist_ok=True)
    shutil.copyfile(source, target)


def _sync_text(target: Path, text: str) -> None:
    if target.is_file() and target.read_text(encoding="utf-8") == text:
        return
    target.parent.mkdir(parents=True, exist_ok=True)
    target.write_text(text, encoding="utf-8")


def on_config(config):
    BUILD.mkdir(parents=True, exist_ok=True)
    for source in sorted(
        path for path in (WIKI / "static").rglob("*") if path.is_file()
    ):
        _sync(source, BUILD / source.relative_to(WIKI / "static"))

    repo_url = (config.get("repo_url") or "").rstrip("/")
    page_of = {
        _source_path(file_name).resolve(): target for file_name, target, _ in PAGES
    }
    page_targets = {target for _file, target, _title in PAGES}
    watched = set()

    for file_name, target, title in PAGES:
        source = _source_path(file_name)
        original = source.read_text(encoding="utf-8")
        home = _FRONT_MATTER.match(original)
        body = _H1.sub("", original[home.end() :] if home else original)
        body = _rewrite(body, target, page_of, page_targets, source.parent, repo_url)

        front_matter = [
            f"{key}: {json.dumps(value)}"
            for key, value in (("source", file_name), ("title", title))
            if value
        ]
        head = "---\n" + "\n".join(front_matter) + "\n---\n\n" if front_matter else ""
        if home:
            head = home[0] + "\n" + head
        _sync_text(BUILD / target, head + body)

        if file_name:
            # Watch the source file, never its parent directory. The README
            # lives in the repository root. Watching that would include the
            # generated wiki/.build and site folders and cause rebuild loops.
            watched.add(str(source))

    # The images belong to the documentation, but are not pages themselves.
    if (ROOT / "docs" / "images").is_dir():
        watched.add(str(ROOT / "docs" / "images"))

    # Pages and images that are no longer collected (deleted, or dropped from
    # PAGES) would linger on the site.
    wanted = {target for _file, target, _title in PAGES} | {
        path.relative_to(BUILD).as_posix()
        for path in (BUILD / "assets/images").glob("*")
    }
    for stale in list(BUILD.glob("*.md")) + list((BUILD / "assets/images").glob("*")):
        if stale.relative_to(BUILD).as_posix() not in wanted:
            stale.unlink()

    # MkDocs checked ``docs_dir`` before this hook (wiki/pages holds the home
    # page). The assembled tree is what gets rendered.
    config.docs_dir = str(BUILD)
    config.nav = NAV
    config.watch = list(config.watch) + sorted(watched - set(config.watch))
    return config


def on_serve(server, config, builder):
    """Keep live reload on the sources, not on the generated pages.

    ``serve`` watches ``config.docs_dir`` after the first build. That is
    ``wiki/.build`` by then, and every rebuild rewrites it, which would start
    a rebuild loop. Only the source files and images are watched instead.
    """
    server.unwatch(str(BUILD))
    return server
