#!/usr/bin/env python3
"""Génère et contrôle le manuel statique, sans dépendance externe."""
import argparse
import html
import json
import re
import sys
from html.parser import HTMLParser
from pathlib import Path
from urllib.parse import quote, unquote, urlsplit

ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT / "source"
CAT = json.loads((SOURCE / "catalog.json").read_text(encoding="utf-8"))
REFS = json.loads((SOURCE / "references.json").read_text(encoding="utf-8"))
BY_ID = {ref["id"]: ref for ref in REFS}
PAGES = [page for group in CAT["groups"] for page in group["pages"]]
REPOS = {
    "ogre": ("OGRECave/ogre", "e05f7cbbad4bf5a2d3a8cb28927bdc78ab286ab5"),
    "next": ("OGRECave/ogre-next", "eabd215893a091d8e5ae5203aea1af4b8f9991a9"),
    "warp": ("glaby91/moteur3d", CAT["warpSha"]),
}


def esc(value):
    return html.escape(str(value), quote=True)


def ref_url(ref):
    if "url" in ref:
        return ref["url"]
    repo, sha = REPOS[ref["repo"]]
    start, end = ref["lines"]
    anchor = "#L" + str(start)
    if end != start:
        anchor += "-L" + str(end)
    return "https://github.com/" + repo + "/blob/" + sha + "/" + quote(ref["path"]) + anchor


def markers(fragment, printable=False):
    def replace(match):
        key = match.group(1)
        if key not in BY_ID:
            raise ValueError("Référence inconnue : " + key)
        ref = BY_ID[key]
        target = ref_url(ref) if printable else "sources.html#" + key
        return '<a class="ref" href="' + esc(target) + '" title="' + esc(ref["title"]) + '">[' + key + ']</a>'
    return re.sub(r"\[\[([A-Z][0-9]+)\]\]", replace, fragment)


class Inspect(HTMLParser):
    def __init__(self):
        super().__init__()
        self.ids, self.headings, self.words, self.links = [], [], [], []
        self.heading = None

    def handle_starttag(self, tag, attrs):
        attrs = dict(attrs)
        if "id" in attrs:
            self.ids.append(attrs["id"])
        if tag in ("h2", "h3") and "id" in attrs:
            self.heading = [tag, attrs["id"], ""]
        if tag == "a" and "href" in attrs:
            self.links.append(attrs["href"])

    def handle_endtag(self, tag):
        if self.heading and tag == self.heading[0]:
            self.headings.append(self.heading)
            self.heading = None

    def handle_data(self, data):
        self.words.append(data)
        if self.heading:
            self.heading[2] += data


def inspect(fragment):
    parser = Inspect()
    parser.feed(fragment)
    return parser


def source_list():
    parts = ['<p class="lead">Références consultées pour cette édition. Les liens de code pointent vers des commits précis.</p>']
    for prefix, title in [("G", "Documentation officielle"), ("O", "Sources OGRE"),
                          ("N", "Sources OGRE-Next"), ("W", "Sources WARP")]:
        parts.append('<h2 id="sources-' + prefix + '">' + title + '</h2><dl class="source-list">')
        for ref in REFS:
            if not ref["id"].startswith(prefix):
                continue
            location = ref.get("path", ref.get("url", ""))
            parts.append('<dt id="' + esc(ref["id"]) + '"><span class="source-id">' +
                         esc(ref["id"]) + '</span> <a href="' + esc(ref_url(ref)) + '">' +
                         esc(ref["title"]) + '</a></dt><dd>' + esc(ref["note"]) +
                         '<br><span class="source-path">' + esc(location) + '</span></dd>')
        parts.append('</dl>')
    return "\n".join(parts)


def sidebar(active):
    parts = ['<nav aria-label="Chapitres" class="chapter-nav">']
    for group in CAT["groups"]:
        parts.append('<div class="nav-group"><p class="nav-label">' + esc(group["title"]) + '</p><ul>')
        for name, title, _ in group["pages"]:
            current = ' aria-current="page"' if name == active else ''
            parts.append('<li><a href="' + name + '.html"' + current + '>' + esc(title) + '</a></li>')
        parts.append('</ul></div>')
    return "\n".join(parts) + '</nav>'


def toc(fragment):
    headings = inspect(fragment).headings
    if not headings:
        return ''
    return '<nav aria-label="Sur cette page" class="toc"><p>Sur cette page</p><ul>' + ''.join(
        '<li class="' + tag + '"><a href="#' + esc(anchor) + '">' + esc(label) + '</a></li>'
        for tag, anchor, label in headings if tag == "h2") + '</ul></nav>'


def shell(name, title, fragment):
    nav = sidebar(name)
    return '''<!doctype html>
<html lang="fr">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<meta name="color-scheme" content="light dark">
<title>''' + esc(title) + ''' · Manuel WARP</title>
<link rel="icon" href="assets/warp.svg" type="image/svg+xml">
<link rel="stylesheet" href="assets/site.css">
<script defer src="assets/search-index.js"></script>
<script defer src="assets/site.js"></script>
</head>
<body>
<a class="skip" href="#main">Aller au contenu</a>
<header class="topbar">
  <a class="brand" href="index.html"><img src="assets/warp.svg" alt="" width="34" height="34"><span>WARP <small>Manuel</small></span></a>
  <span class="version">''' + esc(CAT["version"]) + '''</span>
  <nav aria-label="Navigation principale" class="top-links">
    <a href="index.html">Manuel</a><a href="ogre-overview.html">Étude OGRE</a><a href="sources.html">Sources</a>
  </nav>
  <div class="search-wrap">
    <label class="sr-only" for="search">Rechercher dans le manuel</label>
    <input id="search" type="search" placeholder="Rechercher…  Ctrl K" autocomplete="off" aria-controls="search-results">
    <div id="search-results" class="search-results" hidden aria-live="polite"></div>
  </div>
  <button id="theme" type="button" class="theme-button" aria-label="Changer le thème">Thème</button>
</header>
<div class="layout">
  <aside class="sidebar"><details class="mobile-nav"><summary>Chapitres</summary>''' + nav + '''</details>
  <div class="desktop-nav">''' + nav + '''</div></aside>
  <main id="main" class="article"><div class="eyebrow">Manuel WARP <span> / </span> ''' + esc(title) + '''</div>
  <h1>''' + esc(title) + '</h1>\n' + fragment + '''
  <footer class="article-footer">Référence étudiée · ''' + esc(CAT["version"]) + ''' · <a href="sources.html">Sources</a> · <a href="etude-ogre.html">Étude imprimable</a></footer>
  </main>
  <aside class="rightbar">''' + toc(fragment) + '''</aside>
</div>
</body>
</html>
'''


def printable():
    names = ["ogre-overview", "ogre-code", "ogre-optics", "decisions"]
    titles = {name: title for name, title, _ in PAGES}
    used = set()
    out = ['''<!doctype html><html lang="fr"><head><meta charset="utf-8">
    <meta name="viewport" content="width=device-width, initial-scale=1">
    <title>Étude OGRE pour WARP</title><link rel="stylesheet" href="assets/site.css"></head>
    <body class="print-study"><main class="study">
    <p class="eyebrow">Manuel WARP · Étude technique</p>
    <h1>OGRE et les pistes pour WARP</h1>
    <p class="lead">Référence ''' + esc(CAT["version"]) + ' · ' + esc(CAT["date"]) + '''</p>
    <p class="screen-only"><a href="index.html">Retour au manuel</a> · Utiliser la fonction Imprimer du navigateur pour enregistrer en PDF.</p>''']
    for name in names:
        body = (SOURCE / "pages" / (name + ".html")).read_text(encoding="utf-8")
        used.update(re.findall(r"\[\[([A-Z][0-9]+)\]\]", body))
        out.append('<section class="study-section"><h2 class="study-title">' + esc(titles[name]) +
                   '</h2>' + markers(body, printable=True) + '</section>')
    out.append('<section class="study-section"><h2 class="study-title">Références</h2><dl class="source-list">')
    for ref in REFS:
        if ref["id"] in used:
            out.append('<dt><span class="source-id">[' + esc(ref["id"]) + ']</span> <a href="' +
                       esc(ref_url(ref)) + '">' + esc(ref["title"]) + '</a></dt><dd>' +
                       esc(ref["note"]) + '<br><span class="source-path">' +
                       esc(ref.get("path", ref.get("url", ""))) + '</span></dd>')
    out.append('</dl></section>')
    out.append('</main></body></html>\n')
    return "\n".join(out)


def outputs():
    if len(BY_ID) != len(REFS):
        raise ValueError("Identifiants de références dupliqués")
    result, search = {}, []
    for name, title, description in PAGES:
        fragment = source_list() if name == "sources" else (SOURCE / "pages" / (name + ".html")).read_text(encoding="utf-8")
        fragment = markers(fragment)
        fragment = fragment.replace("<table>", '<div class="table-wrap"><table>').replace("</table>", "</table></div>")
        result[name + ".html"] = shell(name, title, fragment)
        words = " ".join(inspect(fragment).words)
        search.append({"title": title, "description": description, "href": name + ".html",
                       "text": re.sub(r"\s+", " ", words).strip()})
    result["assets/search-index.js"] = "window.WARP_SEARCH = " + json.dumps(search, ensure_ascii=False, separators=(",", ":")) + ";\n"
    result["etude-ogre.html"] = printable()
    return result


def validate(generated):
    parsed = {name: inspect(data) for name, data in generated.items() if name.endswith(".html")}
    errors = []
    for name, page in parsed.items():
        if len(page.ids) != len(set(page.ids)):
            errors.append(name + " contient des identifiants dupliqués")
        for link in page.links:
            target = urlsplit(link)
            if target.scheme or target.netloc:
                continue
            dest = unquote(target.path) or name
            if dest not in parsed:
                if not (ROOT / dest).is_file():
                    errors.append(name + " : fichier absent " + dest)
            elif target.fragment and unquote(target.fragment) not in parsed[dest].ids:
                errors.append(name + " : ancre absente " + link)
    if errors:
        raise ValueError("\n".join(errors))


def main():
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("--check", action="store_true", help="Vérifier les fichiers générés sans les modifier")
    args = cli.parse_args()
    generated = outputs()
    validate(generated)
    stale = []
    for name, data in generated.items():
        path = ROOT / name
        if args.check:
            if not path.exists() or path.read_text(encoding="utf-8") != data:
                stale.append(name)
        else:
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(data, encoding="utf-8")
    if stale:
        print("Fichiers à régénérer : " + ", ".join(stale), file=sys.stderr)
        return 1
    print(("Vérification" if args.check else "Génération") + " réussie pour " + str(len(generated)) + " fichiers.")
    return 0


if __name__ == "__main__":
    try:
        sys.exit(main())
    except (ValueError, OSError) as exc:
        print(exc, file=sys.stderr)
        sys.exit(1)
