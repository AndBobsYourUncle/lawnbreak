"""lawnbreak.com's page template: header, menus, footer and the four layouts. Used by build.py."""
import html, json, os, re

HERE = os.path.dirname(os.path.abspath(__file__))
T = os.path.join(HERE, "templates")
SITE = "https://lawnbreak.com"
CSS = open(os.path.join(T, "site.css"), encoding="utf-8").read()
# one stylesheet for every page, served by the lawnbreak/css/:file endpoint; the name changes with
# the contents, so browsers can keep it for a long time
CSS_PATH = "/css/site-" + __import__("hashlib").sha256(CSS.encode()).hexdigest()[:10] + ".css"
HEAD = open(os.path.join(T, "head.html"), encoding="utf-8").read()
MARK = open(os.path.join(T, "mark.html"), encoding="utf-8").read()

NAV = [("Features", "/features", "features"), ("Docs", "/docs", "docs"),
       ("Compatibility", "/compatibility", "compatibility"), ("Support", "/support", "support")]
CTA = ("Get Lawnbreak", "/build", "build")

FOOT = [
    ("Lawnbreak", [("Features", "/features"), ("Get Lawnbreak", "/build"), ("Compatibility", "/compatibility")]),
    ("Build", [("Build your own", "/build/your-own"), ("Breadboard guide", "/build/breadboard"), ("Module kit", "/build/kit"), ("Install the firmware", "/build/flash"),
               ("Build the app", "/build/app")]),
    ("Docs", [("Getting started", "/docs/getting-started"), ("Troubleshooting", "/docs/troubleshooting"),
              ("Home Assistant", "/docs/home-assistant")]),
    ("Project", [("GitHub", "https://github.com/AndBobsYourUncle/lawnbreak"), ("Support", "/support"),
                 ("Privacy", "/privacy")]),
]

MENU_ICON = '<svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round"><path d="M4 7h16M4 12h16M4 17h16"/></svg>'


def esc(s):
    return html.escape(s or "", quote=True)


def header(section):
    links = "".join(f'<a href="{u}"{" class=\"on\"" if s == section else ""}>{n}</a>' for n, u, s in NAV)
    cta = f'<a class="cta" href="{CTA[1]}">{CTA[0]}</a>'
    return (f'<header class="top"><div class="wrap"><a class="brand" href="/" aria-label="Lawnbreak home">{MARK}Lawnbreak</a>'
            f'<nav class="nav" aria-label="Main">{links}{cta}</nav>'
            f'<details class="menu"><summary aria-label="Menu">{MENU_ICON}Menu</summary><div class="sheet">'
            f'<a href="/">Home</a>{links}{cta}</div></details></div></header>')


# The site is hosted on Tessryx; the logo is in the workspace's media.
SERVED = ('<a class="served" href="https://tessryx.com" target="_blank" rel="noopener">'
          '<img src="https://nicks-org.tessryxusermedia.com/tessryx.svg" alt="" width="14" height="16">Served by Tessryx</a>')


def footer():
    cols = "".join(
        f'<div><h4>{t}</h4>' + "".join(f'<a href="{u}">{n}</a>' for n, u in links) + "</div>" for t, links in FOOT)
    return (f'<footer class="foot"><div class="wrap"><div class="about"><a class="brand" href="/">{MARK}Lawnbreak</a>'
            f'<p>Your sprinkler controller, on your own Wi-Fi. No account, no cloud, no subscription.</p></div>{cols}'
            f'<div class="legal"><p>© 2026 Nicholas Page. Lawnbreak isn\'t made by or affiliated with Rain Bird. Rain Bird, <span class="nw">ESP-Me3</span> '
            f'and LNK2 are trademarks of Rain Bird Corporation, used only to say what Lawnbreak works with.</p>{SERVED}</div></div></footer>')


# Structured data for search engines, on the home page only: the site, and the app it's about.
HOME_LD = json.dumps([
    {"@context": "https://schema.org", "@type": "WebSite", "name": "Lawnbreak", "url": SITE + "/"},
    {"@context": "https://schema.org", "@type": "SoftwareApplication", "name": "Lawnbreak",
     "description": "A local-first replacement for Rain Bird's LNK2 Wi-Fi module: control an ESP-Me3 sprinkler "
                    "controller from iPhone, iPad, Mac, Apple Watch, a browser or Home Assistant, with no account, "
                    "no cloud and no subscription.",
     "applicationCategory": "UtilitiesApplication", "operatingSystem": "iOS, iPadOS, macOS, watchOS",
     "url": SITE + "/", "isAccessibleForFree": True,
     "offers": {"@type": "Offer", "price": "0", "priceCurrency": "USD"},
     "author": {"@type": "Person", "name": "Nicholas Page", "url": "https://nickpage.tech"},
     "sameAs": ["https://github.com/AndBobsYourUncle/lawnbreak"]},
], separators=(",", ":")).replace("</", "<\\/")


def head(page):
    title = "Lawnbreak · Your sprinklers, off the leash" if page["path"] == "/" else f'{page["title"]} · Lawnbreak'
    url = SITE + page["path"]
    d = esc(page["description"])
    return (f'<meta charset="utf-8"><meta name="viewport" content="width=device-width, initial-scale=1, viewport-fit=cover">'
            f'<title>{esc(title)}</title><meta name="description" content="{d}"><link rel="canonical" href="{url}">'
            f'<meta property="og:url" content="{url}"><meta property="og:title" content="{esc(title)}">'
            f'<meta property="og:description" content="{d}"><meta name="twitter:title" content="{esc(title)}">'
            f'<meta name="twitter:description" content="{d}">{HEAD}'
            + (f'<script type="application/ld+json">{HOME_LD}</script>' if page["path"] == "/" else ''))


def page_head(page, crumbs=""):
    lede = f'<p class="lede">{esc(page["lede"])}</p>' if page.get("lede") else ""
    return f'<div class="page-head">{crumbs}<h1>{esc(page["title"])}</h1>{lede}</div>'


def crumbs_for(page):
    parts = page["path"].strip("/").split("/")
    if len(parts) < 2:
        return ""
    names = {"docs": "Docs", "build": "Get Lawnbreak"}
    return f'<p class="crumbs"><a href="/{parts[0]}">{names.get(parts[0], parts[0])}</a></p>'


def docs_side(page):
    groups, out = {}, []
    for d in page["nav"]:
        groups.setdefault(d.get("group") or "Docs", []).append(d)
    for g, items in groups.items():
        out.append(f"<h4>{esc(g)}</h4>")
        out += [f'<a href="{d["path"]}"{" class=\"on\"" if d["path"] == page["path"] else ""}>{esc(d["title"])}</a>'
                for d in items]
    return "".join(out)


def docs_layout(page):
    side = docs_side(page)
    overview = f'<a href="/docs"{" class=\"on\"" if page["path"] == "/docs" else ""}>Overview</a>'
    toc = ""
    if page.get("toc"):
        toc = '<aside class="toc"><h4>On this page</h4>' + "".join(
            f'<a href="#{t["id"]}">{esc(t["title"])}</a>' for t in page["toc"]) + "</aside>"
    pager = ""
    if page.get("prev") or page.get("next"):
        p, n = page.get("prev"), page.get("next")
        pager = '<nav class="pager">' + (
            f'<a class="prev" href="{p["path"]}"><small>Previous</small>{esc(p["title"])}</a>' if p else "<span></span>") + (
            f'<a class="next" href="{n["path"]}"><small>Next</small>{esc(n["title"])}</a>' if n else "") + "</nav>"
    pick = f'<details class="docpick"><summary>All docs</summary>{overview}{side}</details>'
    return (f'<div class="wrap docs"><nav class="side" aria-label="Docs">{overview}{side}</nav>'
            f'<main id="main" class="docmain">{pick}{page_head(page, crumbs_for(page))}<div class="prose">{page["body"]}</div>{pager}</main>{toc}</div>')


def document(page):
    layout = page["layout"]
    if layout == "raw":
        return raw(page)
    if layout == "home":
        main = f'<main id="main" class="home">{page["body"]}</main>'
    elif layout == "docs":
        main = docs_layout(page)
    else:
        main = f'<main id="main" class="wrap {page.get("class", "")}">{page_head(page, crumbs_for(page))}<div class="prose">{page["body"]}</div></main>'
    return (f'<!DOCTYPE html><html lang="en"><head>{head(page)}<link rel="stylesheet" href="{CSS_PATH}"></head><body>'
            f'<a class="skip" href="#main">Skip to content</a>{header(page["section"])}{main}{footer()}</body></html>')


RAW_BAR = ('<style>'   # the site's header, its styles scoped to #lbbar so the guide's CSS and the site's can't clash
    '#lbbar{position:sticky;top:0;z-index:1000;font-family:"Instrument Sans",ui-sans-serif,system-ui,sans-serif;line-height:1.6}'
    '#lbbar .top{background:rgb(7 18 12 / .9);backdrop-filter:saturate(1.4) blur(14px);-webkit-backdrop-filter:saturate(1.4) blur(14px);border-bottom:1px solid #1a3123}'
    '#lbbar .wrap{width:100%;max-width:72rem;margin:0 auto;padding:0 20px;box-sizing:border-box;display:flex;align-items:center;gap:20px;height:64px}'
    '#lbbar a{border:0}'
    '#lbbar .brand{display:inline-flex;align-items:center;gap:9px;color:#eaf3ec;text-decoration:none;font:800 21px/1 "Bricolage Grotesque",ui-sans-serif,system-ui,sans-serif;letter-spacing:-.02em;margin-right:auto}'
    '#lbbar .brand svg{width:34px;height:34px;overflow:visible}'
    '#lbbar .nav{display:flex;align-items:center;gap:4px}'
    '#lbbar .nav a{color:#9fb8a9;text-decoration:none;font:600 15px/1 "Instrument Sans",ui-sans-serif,system-ui,sans-serif;padding:9px 12px;border-radius:999px}'
    '#lbbar .nav a:hover,#lbbar .nav a.on{color:#eaf3ec;background:#15291e}'
    '#lbbar .nav a.cta{margin-left:8px;background:#4cc38a;color:#04140b}#lbbar .nav a.cta:hover{background:#5fd39a}'
    '#lbbar .menu{display:none}'
    '@media (max-width:760px){#lbbar .nav{display:none}#lbbar .menu{display:block;position:relative}'
    '#lbbar .menu summary{list-style:none;cursor:pointer;display:flex;align-items:center;gap:8px;font:600 15px/1 "Instrument Sans",ui-sans-serif,system-ui,sans-serif;color:#eaf3ec;padding:10px 14px;border:1px solid #23402f;border-radius:999px}'
    '#lbbar .menu summary::-webkit-details-marker{display:none}#lbbar .menu summary svg{width:18px;height:18px}'
    '#lbbar .menu[open] .sheet{display:flex}'
    '#lbbar .sheet{display:none;position:absolute;right:0;top:calc(100% + 10px);min-width:230px;flex-direction:column;padding:8px;background:#0e1d15;border:1px solid #23402f;border-radius:14px;box-shadow:0 18px 48px #000a}'
    '#lbbar .sheet a{color:#eaf3ec;text-decoration:none;font:600 16px/1 "Instrument Sans",ui-sans-serif,system-ui,sans-serif;padding:13px 12px;border-radius:10px}'
    '#lbbar .sheet a.on,#lbbar .sheet a:hover{background:#15291e}'
    '#lbbar .sheet a.cta{background:#4cc38a;color:#04140b;text-align:center;margin-top:6px}}'
    'body{margin:0}h1,h2,h3,h4{text-wrap:balance}p,li,td{text-wrap:pretty}@media print{#lbbar{display:none}}</style>'
    '<div id="lbbar">@@HEADER@@</div>')


RAW_FOOT_CSS = ('<style>#lbfoot{margin-top:64px;font-family:"Instrument Sans",ui-sans-serif,system-ui,sans-serif;line-height:1.6}'
    '#lbfoot .foot{border-top:1px solid #1a3123;background:#050d09}'
    '#lbfoot .wrap{max-width:72rem;margin:0 auto;padding:48px 20px 28px;display:grid;grid-template-columns:1.4fr repeat(4,1fr);gap:32px;box-sizing:border-box}'
    '#lbfoot h4{margin:0 0 12px;font:500 11px/1 "JetBrains Mono",ui-monospace,monospace;letter-spacing:.12em;text-transform:uppercase;color:#7d988a}'
    '#lbfoot a{display:block;padding:4px 0;color:#9fb8a9;text-decoration:none;font-size:15px;border:0}'
    '#lbfoot a:hover{color:#eaf3ec}'
    '#lbfoot .brand{display:inline-flex;align-items:center;gap:9px;color:#eaf3ec;font:800 21px/1 "Bricolage Grotesque",ui-sans-serif,system-ui,sans-serif;letter-spacing:-.02em}'
    '#lbfoot .brand svg{width:34px;height:34px;overflow:visible}'
    '#lbfoot p{margin:12px 0 0;color:#7d988a;font-size:14.4px;max-width:288px;text-wrap:balance}'
    '#lbfoot .legal{grid-column:1/-1;display:flex;flex-wrap:wrap;align-items:center;justify-content:space-between;gap:12px 24px;margin-top:20px;padding-top:20px;border-top:1px solid #1a3123}'
    '#lbfoot .legal p{margin:0;flex:1 1 30rem;font-size:12.8px;max-width:none;text-wrap:pretty}'
    '#lbfoot a.served{display:inline-flex;align-items:center;gap:8px;padding:0;font-size:12.8px;color:#7d988a;white-space:nowrap}'
    '#lbfoot a.served:hover{color:#eaf3ec}'
    '#lbfoot a.served img{width:14px;height:auto}'
    '#lbfoot .nw{white-space:nowrap}'
    '@media (max-width:860px){#lbfoot .wrap{grid-template-columns:1fr 1fr}#lbfoot .about{grid-column:1/-1}}'
    '@media print{#lbfoot{display:none}}</style>')


def raw(page):
    doc = page["body"]
    mark = MARK.replace("var(--sprout)", "#4cc38a").replace("var(--mist)", "#eaf3ec")
    bar = RAW_BAR.replace("@@HEADER@@", header(page["section"]).replace(MARK, mark))
    fonts = "".join(re.findall(r'<link rel="(?:preconnect|stylesheet)" href="https://fonts\.[^>]*>', HEAD))   # the bar and footer's fonts
    extra = (f'<link rel="canonical" href="{SITE}{page["path"]}"><meta name="description" content="{esc(page["description"])}">'
             + fonts)
    doc = re.sub(r"<title>.*?</title>", f"<title>{esc(page['title'])} · Lawnbreak</title>", doc, count=1, flags=re.S)
    doc = re.sub(r"(<title>)", extra + r"\1", doc, count=1)
    if re.search(r"<body[^>]*>", doc):
        doc = re.sub(r"(<body[^>]*>)", r"\1" + bar.replace("\\", "\\\\"), doc, count=1)
    else:   # a document without an explicit <body>: the bar goes after </style> of its head
        i = doc.find("</style>")
        i = i + len("</style>") if i >= 0 else 0
        doc = doc[:i] + bar + doc[i:]
    # the site's footer, with its own styles scoped to #lbfoot so the guide's CSS and the site's can't clash
    foot = '<div id="lbfoot">' + RAW_FOOT_CSS + footer().replace(MARK, mark) + "</div>"
    if "</body>" in doc:
        doc = doc.replace("</body>", foot + "</body>", 1)
    else:
        doc += foot
    return doc
