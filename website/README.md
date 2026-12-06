# lawnbreak.com

The website's source. Pages are written here as Markdown or HTML. `build.py` turns them into JSON in `dist/`, and
a Tessryx workflow copies that onto lawnbreak.com whenever `main` changes. Nothing on the live site is edited by hand.

```
pages/ + templates/ + docs/images/ + firmware/
        │
        │  build.py              (you run this; commit dist/ with your change)
        ▼
dist/manifest.json + dist/pages/*.json
        │
        │  git push to main  →  GitHub webhook  →  lawnbreak/site-sync on Tessryx
        ▼
Tessryx records (one per page) + media (images, firmware)  →  served at lawnbreak.com
```

## Making a change

```sh
python3 -m venv website/.venv && website/.venv/bin/pip install markdown   # once
website/.venv/bin/python website/build.py     # rebuild dist/
python3 website/preview.py                    # look at it: http://127.0.0.1:8140
```

Commit the edit **and** the rebuilt `dist/` together. The sync reads `dist/` from GitHub, so a change that isn't
rebuilt doesn't reach the site.

## What's here

| Path | What it is |
|---|---|
| `pages/` | One file per page. `pages/docs/*` are the docs; `index.html` is the home page. |
| `templates.py` | The page shell: head, header, footer, the docs sidebar, and the layouts (`home`, `page`, `docs`, `raw`). |
| `templates/` | `site.css` (the one stylesheet), `head.html` (fonts, icons, link previews), `mark.html` (the logo). |
| `build.py` | Builds `dist/`. Also tidies text (no lone last words, no line breaks inside short hyphenated words like Wi-Fi). |
| `preview.py` | A local server that shows `dist/` the way lawnbreak.com does. |
| `social/` | The share card shown when someone posts a lawnbreak.com link. Edit `og-card.html`, then `python3 website/social/render.py` writes `docs/images/og-card.jpg`. Keep its text large: previews show at about a third of full size. |
| `firmware/` | The module firmware the [Install the firmware](https://lawnbreak.com/build/flash) page installs, and its `VERSION`. |
| `dist/` | The build output the sync reads. Committed on purpose. |

Screenshots and other images live in the repo's `docs/images/`, so the README and the docs can use them too.

### Page front matter

```
---
title: Watering
description: One sentence for search results and link previews.
lede: Optional line under the title.
order: 2               docs only: position in the sidebar
layout: page           home | page | docs | raw (docs/* default to docs, the rest to page)
class: wide            extra classes on <main>; "wide" uses the full width
source: docs/compatibility.md       optional: pull the body from a Markdown file elsewhere in the repo
source_html: hardware/breadboard/guide.html   raw layout: serve a standalone HTML page, with the site's header and footer added
---
```

Images: `![alt](app/today-watering.png)` points at `docs/images/app/today-watering.png`.

## How the sync works

It runs on [Tessryx](https://tessryx.com), workspace `nicks-org`, where the site is served from.

1. **Push to `main`.** GitHub calls the webhook endpoint `lawnbreak/hooks/github`. It checks GitHub's signature
   (secret `lawnbreak-github-webhook`), ignores other branches, and starts the workflow `lawnbreak/site-sync` for
   that exact commit. It answers GitHub at once; the copying carries on in the background.
2. **Compare.** The sync reads `dist/manifest.json` at that commit. Every page, image and firmware file is listed
   with a fingerprint (a short hash of its contents). The sync compares these with the fingerprints from the last
   sync, kept in the record `lawnbreak/site/sync-state`, and copies only what changed.
3. **Copy, files first.** Images and firmware go up before any page, so a page never goes live pointing at a
   file that isn't there yet.
   - Pages go to records under `lawnbreak/site/pages/…`.
   - Images and firmware go to media under `lawnbreak/site/…`, straight from `raw.githubusercontent.com`.
   - Text files (`.json`) are uploaded as bytes, because Tessryx can't fetch GitHub's raw text files by URL.
4. **Keep going.** One run copies up to 10 pages or 8 files, then hands over to the next run in a chain (up to 30
   runs). A full re-copy of every page takes about 5 minutes. A push that changes no pages finishes in one quick run.
5. **Serve.** Endpoints (`lawnbreak/home`, `features`, `docs/*path`, `build/flash`, …) render each page from its
   record. The stylesheet is a record too, served by `lawnbreak/css/:file` as `text/css`. Its file name carries a hash
   of the contents, so a changed stylesheet gets a new address and browsers never use a stale one.

### Pushes that don't touch the site

GitHub can't send the webhook only for some folders, so every push to `main` starts a sync, including edits to
this README. The sync then compares fingerprints, finds nothing changed in `dist/`, and stops after one short run.
Nothing is copied and the live site doesn't change. This README isn't read by `build.py`, so editing it never
changes `dist/`.

### Things to know

- **A change to `site.css` re-copies every page,** because every page links to the stylesheet by its new name.
- **Image addresses carry a fingerprint** (`welcome.png?v=4a477e25`). The media host caches an image by its address
  for hours, so a changed image needs a new address. Replacing a screenshot re-copies every page that shows it.
- **Media file names can't contain underscores.** The build writes `ota_data_initial.bin` as `ota-data-initial.bin`.
- **New firmware:** replace the files in `firmware/`, update `VERSION`, rebuild. Each version gets its own folder
  in media, so a page still cached elsewhere never mixes versions.
- **A new top-level page** (not under `/docs/`) needs its own endpoint on Tessryx. New docs pages don't: `docs/*path`
  serves them all.
- **Watching a sync:** the workflow's runs on Tessryx show each run in the chain. A failed run stops the chain, and
  the next push retries everything that hasn't been copied yet.
