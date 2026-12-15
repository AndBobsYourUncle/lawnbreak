#!/usr/bin/env python3
"""Builds lawnbreak.com's pages from website/pages/ into website/dist/, ready for the Tessryx sync.

  website/.venv/bin/python website/build.py        (once: python3 -m venv website/.venv && website/.venv/bin/pip install markdown)

Each page is Markdown (or HTML, for .html files) with front matter:

  ---
  title: Watering
  description: One sentence for search results and link previews.
  order: 2              (docs only: the order in the sidebar)
  layout: page          (home | page | docs | raw; docs/* defaults to docs, everything else to page)
  lede: Optional line under the title.
  ---

Images: ![alt](app/today-watering.png) points at docs/images/app/today-watering.png in this repo, which the sync
copies to Tessryx media. A line {{shot: text}} is a screenshot still to be chosen: the build warns and leaves it out.

Output:
  dist/pages/<slug>.json   one per page: {path, title, description, section, layout, lede, body, toc, updated}
  dist/manifest.json       {pages: [{slug, path}], images: [{file, slug}], nav: [...]}: what the sync reads
"""
import datetime, hashlib, html, json, os, re, shutil, sys
import markdown
import templates

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
PAGES = os.path.join(HERE, "pages")
DIST = os.path.join(HERE, "dist")
IMAGES = os.path.join(REPO, "docs", "images")
MEDIA = "https://nicks-org.tessryxusermedia.com/lawnbreak/site/"   # where the sync puts docs/images/*
GITHUB = "https://github.com/AndBobsYourUncle/lawnbreak"
FIRMWARE = os.path.join(HERE, "firmware")
FIRMWARE_VERSION = open(os.path.join(FIRMWARE, "VERSION")).read().strip()
FIRMWARE_DIR = "firmware/" + FIRMWARE_VERSION.replace("+", "-")        # under MEDIA; a new version gets a new folder
FIRMWARE_PARTS = [("bootloader.bin", 0x0), ("partition-table.bin", 0x8000), ("ota_data_initial.bin", 0xF000),
                  ("lawnbreak.bin", 0x20000)]

warnings = []


def front_matter(text, name):
    m = re.match(r"^---\n(.*?)\n---\n?", text, re.S)
    if not m:
        sys.exit(f"{name}: no front matter")
    meta = {}
    for line in m.group(1).splitlines():
        if line.strip():
            k, _, v = line.partition(":")
            meta[k.strip()] = v.strip()
    return meta, text[m.end():]


def slug_for(rel):
    """pages/docs/watering.md -> docs/watering; pages/index.md -> home; pages/build/index.md -> build"""
    s = os.path.splitext(rel)[0].replace(os.sep, "/")
    if s == "index":
        return "home"
    return s[:-6] if s.endswith("/index") else s


def path_for(slug):
    return "/" if slug == "home" else "/" + slug


used_images = {"og-card.jpg"}   # the share card: every page links to it from templates/head.html


def fix_images(body_html, name):
    def img(m):
        src = m.group(2)
        if re.match(r"https?://", src):
            return m.group(0)
        if not os.path.exists(os.path.join(IMAGES, src)):
            warnings.append(f"{name}: missing image docs/images/{src}")
        used_images.add(src)
        return f'{m.group(1)}{MEDIA}{src}"'
    return re.sub(r'(<img[^>]*?src=")([^"]+)"', img, body_html)


def shots(md, name):
    def drop(m):
        warnings.append(f"{name}: screenshot not chosen yet: {m.group(1).strip()}")
        return ""
    return re.sub(r"^\{\{shot:(.*?)\}\}\s*$", drop, md, flags=re.M)


# Links in repo docs that have a page on the site; anything else relative goes to GitHub.
SITE_LINKS = {
    "hardware/breadboard": "/build/breadboard",
    "hardware/module-kit": "/build/kit",
    "docs/compatibility.md": "/compatibility",
}


def from_repo(src):
    """A Markdown file from the repo, without its # title, with its relative links pointed at the site or GitHub."""
    full = os.path.join(REPO, src)
    text = open(full, encoding="utf-8").read()
    text = re.sub(r"\A# .*\n+", "", text)
    base = os.path.dirname(src)

    def link(m):
        target = m.group(2)
        if re.match(r"(https?:|mailto:|#|/)", target):
            return m.group(0)
        path, _, frag = target.partition("#")
        norm = os.path.normpath(os.path.join(base, path)).replace(os.sep, "/")
        if norm in SITE_LINKS:
            url = SITE_LINKS[norm]
        else:
            kind = "tree" if path.endswith("/") or os.path.isdir(os.path.join(REPO, norm)) else "blob"
            url = f"{GITHUB}/{kind}/main/{norm}"
        return f"{m.group(1)}({url}{'#' + frag if frag else ''})"
    return re.sub(r"(\[[^\]]*\])\(([^)]+)\)", link, text)


BLOCK = re.compile(r"(<(p|li|td|th|h[1-4]|figcaption|dd)\b[^>]*>)(.*?)(</\2>)", re.S)


HYPHENATED = re.compile(r"(?<![\w\-.])([A-Za-z0-9]{1,5}(?:-[A-Za-z0-9]{1,5})+)(?![\w\-])")


def no_hyphen_breaks(body):
    """Keep short hyphenated words (Wi-Fi, USB-C, ESP-Me3) on one line: a browser may break after any hyphen."""
    out, skip = [], 0
    for part in re.split(r"(<[^>]+>)", body):
        if part.startswith("<"):
            tag = re.match(r"</?(\w+)", part)
            if tag and tag.group(1).lower() in ("code", "pre", "script", "style", "svg"):
                skip += -1 if part.startswith("</") else (0 if part.endswith("/>") else 1)
            out.append(part)
        else:
            out.append(part if skip > 0 else HYPHENATED.sub(r'<span class="nw">\1</span>', part))
    return "".join(out)


def no_orphans(body):
    """Join each text block's last two words with a no-break space, so a short last word never sits alone."""
    def glue(m):
        inner = m.group(3)
        if re.search(r"<(ul|ol|p|div|table|pre)\b", inner):
            return m.group(0)
        parts = re.split(r"(<[^>]+>)", inner)
        tail = ""                                   # visible text after the gap we'd join
        for i in range(len(parts) - 1, -1, -1):
            if parts[i].startswith("<"):
                continue
            text = parts[i]
            gap = re.search(r"[ \t\n]+(?=[^ \t\n]*\Z)", text)   # the last run of breakable space
            if not gap or not (text[gap.end():] + tail).strip():
                tail = text + tail
                continue
            last = html.unescape(re.sub("<[^>]+>", "", text[gap.end():] + tail)).strip()
            before = html.unescape(re.sub("<[^>]+>", "", "".join(parts[:i]) + text[:gap.start()])).split()
            if re.search(r"\s", last) or len(last) > 14 or not before or len(before[-1]) + len(last) > 26:
                return m.group(0)
            parts[i] = text[:gap.start()] + "\u00a0" + text[gap.end():]
            return m.group(1) + "".join(parts) + m.group(4)
        return m.group(0)
    return BLOCK.sub(glue, body)


def bom_table(md, name):
    """{{bom: path/to/bom.csv}} -> a Markdown table of the parts, so the page can't drift from the repo's list."""
    import csv
    def table(m):
        rows = list(csv.reader(open(os.path.join(REPO, m.group(1).strip()), encoding="utf-8")))
        cell = lambda s: s.replace("|", "\\|")
        out = ["| Part | Qty | Where | Part number | Notes |", "|---|---|---|---|---|"]
        for r in rows[1:]:
            qty, refs, part, mpn, _src, notes = (r + [""] * 6)[:6]
            out.append("| " + " | ".join(cell(x) for x in (part, qty, refs, mpn, notes)) + " |")
        return "\n".join(out)
    return re.sub(r"^\{\{bom:(.*?)\}\}[ \t]*$", table, md, flags=re.M)


def render(md):
    conv = markdown.Markdown(extensions=["tables", "attr_list", "md_in_html", "toc", "fenced_code", "sane_lists"],
                             extension_configs={"toc": {"permalink": False, "toc_depth": "2"}})
    body = conv.convert(md)
    toc = [{"id": t["id"], "title": html.unescape(re.sub("<[^>]+>", "", t["name"]))} for t in conv.toc_tokens]
    # tables: on a phone each row becomes a card, so each cell after the first carries its column's name
    def table(m):
        t = m.group(0)
        heads = [re.sub("<[^>]+>", "", h).strip() for h in re.findall(r"<th[^>]*>(.*?)</th>", t, re.S)]
        def row(r):
            i = [0]
            def cell(c):
                k = i[0]; i[0] += 1
                label = html.escape(heads[k], quote=True) if k < len(heads) else ""
                return f'<td data-label="{label}"' if k else "<td"
            return re.sub(r"<td(?=[\s>])", cell, r.group(0))
        t = re.sub(r"<tr>.*?</tr>", row, t, flags=re.S)
        cls = "table" + (" two" if len(heads) == 2 else "")
        return f'<div class="{cls}">{t}</div>'
    body = re.sub(r"<table>.*?</table>", table, body, flags=re.S)
    # > **Tip:** ... blockquotes become callouts
    body = re.sub(r"<blockquote>\s*<p><strong>(Tip|Note|Safety|Careful):?</strong>:?",
                  lambda m: f'<blockquote class="callout {m.group(1).lower()}"><p><strong>{m.group(1)}:</strong>', body)
    # links out of the site open the GitHub repo etc. in place; mark them so the page can style them
    body = re.sub(r'<a href="(https?://(?!lawnbreak\.com)[^"]+)"', r'<a class="out" href="\1"', body)
    return body, toc


APP_STORE_URL = "https://apps.apple.com/app/id6843084256"
# Apple's official "Download on the App Store" badge (developer.apple.com, unmodified artwork), inline so pages load nothing from Apple
APP_STORE = (f'<a class="app-store" href="{APP_STORE_URL}" aria-label="Download on the App Store">'
             + open(os.path.join(os.path.dirname(os.path.abspath(__file__)), "templates", "app-store-badge.svg"), encoding="utf-8").read().strip()
             .replace("<svg ", '<svg aria-hidden="true" focusable="false" ', 1) + "</a>")


def main():
    if os.path.exists(DIST):
        shutil.rmtree(DIST)
    os.makedirs(os.path.join(DIST, "pages"))
    pages, docs = [], []
    today = datetime.date.today().isoformat()
    for root, _, files in os.walk(PAGES):
        for f in sorted(files):
            if not f.endswith((".md", ".html")):
                continue
            full = os.path.join(root, f)
            rel = os.path.relpath(full, PAGES)
            meta, text = front_matter(open(full, encoding="utf-8").read(), rel)
            if meta.get("source_html"):     # a whole HTML document from the repo, served as it is
                text = open(os.path.join(REPO, meta["source_html"]), encoding="utf-8").read()
            if meta.get("source"):          # the page's text comes from a file elsewhere in the repo
                text = from_repo(meta["source"]) + text
            slug = slug_for(rel)
            section = slug.split("/")[0] if slug != "home" else "home"
            layout = meta.get("layout") or ("docs" if section == "docs" and slug != "docs" else "page")
            if f.endswith(".md"):
                body, toc = render(bom_table(shots(text, rel), rel))
            else:
                body, toc = text, []
            body = re.sub(r"(<p>)?\{\{app-store\}\}(</p>)?", APP_STORE, body)   # Apple's badge, linked to the listing
            if layout != "raw":
                body = fix_images(body, rel)
            for word in ("TODO", "XXX"):
                if word in body:
                    warnings.append(f"{rel}: contains {word}")
            page = {"path": path_for(slug), "title": meta.get("title", ""), "description": meta.get("description", ""),
                    "section": section, "layout": layout, "lede": meta.get("lede", ""), "body": body,
                    "toc": toc if layout == "docs" else [], "updated": meta.get("updated", ""),
                    "class": meta.get("class", "")}
            pages.append((slug, page, meta))
            if section == "docs" and slug != "docs":
                docs.append({"path": page["path"], "title": page["title"], "description": page["description"],
                             "order": float(meta.get("order", 99)), "group": meta.get("group", "")})
    docs.sort(key=lambda d: d["order"])
    nav = [{k: d[k] for k in ("path", "title", "description", "group")} for d in docs]
    # previous / next links for docs pages
    order = [d["path"] for d in docs]
    groups = {}
    for d in nav:
        groups.setdefault(d["group"] or "Docs", []).append(d)
    index_html = "".join(
        f'<h2>{html.escape(g)}</h2><div class="doc-cards">' + "".join(
            f'<a class="doc-card" href="{d["path"]}"><h3>{html.escape(d["title"])}</h3><p>{html.escape(d["description"])}</p></a>'
            for d in items) + "</div>"
        for g, items in groups.items())
    for slug, page, _ in pages:
        page["body"] = page["body"].replace("<p>{{docs-index}}</p>", index_html)
        if page["layout"] == "docs" and page["path"] in order:
            i = order.index(page["path"])
            page["prev"] = nav[i - 1] if i > 0 else None
            page["next"] = nav[i + 1] if i + 1 < len(nav) else None
        page["nav"] = nav if page["section"] == "docs" else []
        name = slug.replace("/", "__")
        page["body"] = (page["body"].replace("{{firmware_version}}", FIRMWARE_VERSION)
                        .replace("{{firmware_manifest}}", MEDIA + FIRMWARE_DIR + "/manifest.json"))
        page["body"] = no_orphans(page["body"])
        page["body"] = no_hyphen_breaks(page["body"])
        page["html"] = templates.document(page)
        out = {k: page[k] for k in ("path", "title", "description", "section", "layout", "html")}
        json.dump(out, open(os.path.join(DIST, "pages", name + ".json"), "w", encoding="utf-8"), ensure_ascii=False)
    # the stylesheet travels as one more page record; lawnbreak/site-css serves it as text/css
    json.dump({"path": templates.CSS_PATH, "title": "Stylesheet", "description": "", "section": "", "layout": "css",
               "html": templates.CSS}, open(os.path.join(DIST, "pages", "css.json"), "w", encoding="utf-8"),
              ensure_ascii=False)
    # the sitemap travels the same way; lawnbreak/site-sitemap serves it at /sitemap.xml
    urls = sorted(p["path"] for s, p, _ in pages if s != "not-found")
    sitemap = ('<?xml version="1.0" encoding="UTF-8"?>\n<urlset xmlns="http://www.sitemaps.org/schemas/sitemap/0.9">\n'
               + "".join(f"<url><loc>{templates.SITE}{u}</loc></url>\n" for u in urls) + "</urlset>\n")
    json.dump({"path": "/sitemap.xml", "title": "Sitemap", "description": "", "section": "", "layout": "raw",
               "html": sitemap}, open(os.path.join(DIST, "pages", "sitemap.json"), "w", encoding="utf-8"))
    pages_out = ([(s.replace("/", "__"), p["path"]) for s, p, _ in pages]
                 + [("css", templates.CSS_PATH), ("sitemap", "/sitemap.xml")])
    images = []
    for src in sorted(used_images):
        if os.path.exists(os.path.join(IMAGES, src)):
            images.append({"file": "docs/images/" + src, "slug": "lawnbreak/site/" + src})
    # the browser installer (ESP Web Tools) reads this manifest; the parts sit beside it on the media host
    os.makedirs(os.path.join(DIST, "firmware"))
    json.dump({"name": "Lawnbreak module", "version": FIRMWARE_VERSION, "new_install_prompt_erase": True,
               "builds": [{"chipFamily": "ESP32-S3", "parts": [{"path": f.replace("_", "-"), "offset": o} for f, o in FIRMWARE_PARTS]}]},
              open(os.path.join(DIST, "firmware", "manifest.json"), "w"), indent=1)
    images.append({"file": "website/dist/firmware/manifest.json", "slug": "lawnbreak/site/" + FIRMWARE_DIR + "/manifest.json"})
    images += [{"file": "website/firmware/" + f, "slug": "lawnbreak/site/" + FIRMWARE_DIR + "/" + f.replace("_", "-")} for f, _ in FIRMWARE_PARTS]   # media names allow no underscores
    # fingerprints, so the sync copies only what changed since it last ran
    def sha(path):
        return hashlib.sha256(open(os.path.join(REPO, path), "rb").read()).hexdigest()[:16]
    for i in images:
        i["sha"] = sha(i["file"])
    page_list = [{"slug": s, "path": p, "sha": sha(f"website/dist/pages/{s}.json")} for s, p in pages_out]
    manifest = {"built": today, "pages": page_list, "images": images}
    json.dump(manifest, open(os.path.join(DIST, "manifest.json"), "w"), indent=1)
    print(f"{len(pages)} pages, {len(images)} images -> website/dist/")
    for w in warnings:
        print("  warning:", w)


if __name__ == "__main__":
    main()
