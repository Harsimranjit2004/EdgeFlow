#!/usr/bin/env python3
"""M14-A07 — developer website conformance: pages, links, accessibility, local-only
assets, code-sample labels, contrast and basic content requirements."""
from __future__ import annotations
import re, sys
from html.parser import HTMLParser
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
SITE = ROOT / "developer-website"
REQUIRED = ["index.html", "quickstart.html", "theory-architecture.html", "theory-abi-ownership.html",
            "theory-async-threading.html", "theory-model-identity.html", "theory-runtime-capability.html",
            "theory-errors-cancellation.html", "theory-streaming-observability.html", "react-native.html",
            "android-kotlin.html", "ios-swift.html", "c-abi.html", "cli.html", "examples.html",
            "package.html", "compatibility.html", "troubleshooting.html", "api-surface.html"]
fails: list[str] = []
def check(cond: bool, msg: str) -> None:
    if not cond: fails.append(msg)

class Collector(HTMLParser):
    def __init__(self):
        super().__init__(convert_charrefs=True)
        self.links: list[tuple[str, str]] = []
        self.tags: dict[str, int] = {}
        self.ids: set[str] = set()
        self.h1 = 0; self.h2 = 0; self.lang = None; self.has_skip = False
        self.has_main = False; self.has_nav_label = False; self.has_viewport = False
        self.has_title = False; self.in_title = False; self.text: list[str] = []
        self.pre = 0; self.sample = 0; self.sample_badges = 0; self.copy = 0
        self.devtags = 0; self.has_css = False; self.has_js = False
        self.ext = []
    def handle_starttag(self, tag, attrs):
        a = dict(attrs)
        self.tags[tag] = self.tags.get(tag, 0) + 1
        if "id" in a: self.ids.add(a["id"])
        if tag == "html": self.lang = a.get("lang")
        if tag == "title": self.has_title = True; self.in_title = True
        if tag == "meta" and a.get("name") == "viewport" and "width=device-width" in a.get("content", ""): self.has_viewport = True
        if tag == "a" and a.get("href", "").startswith("#main"): self.has_skip = True
        if tag == "main": self.has_main = True
        if tag == "nav" and a.get("aria-label"): self.has_nav_label = True
        if tag == "h1": self.h1 += 1
        if tag == "h2": self.h2 += 1
        if tag == "pre": self.pre += 1
        if tag == "div" and "sample" in a.get("class", "").split(): self.sample += 1
        if tag == "button" and "copy" in a.get("class", "").split(): self.copy += 1
        if "badge" in a.get("class", "").split(): self.sample_badges += 1
        if tag == "link" and a.get("rel") == "stylesheet": self.has_css = True; self.links.append(("href", a.get("href", "")))
        if tag == "script" and a.get("src"): self.has_js = True; self.links.append(("src", a.get("src", "")))
        for attr in ("href", "src", "action", "srcset"):
            if attr in a and tag not in ("a",) and tag != "link":
                self.links.append((attr, a[attr]))
            if attr in a and a[attr].startswith(("http://", "https://", "//")):
                if tag == "link" and a.get("rel") == "canonical":
                    continue
                if tag == "meta":
                    continue
                if tag == "a" and a[attr].startswith(("https://www.npmjs.com/package/@harsimranjit/edgeflow-sdk", "https://github.com/Harsimranjit2004/EdgeFlow")):
                    continue
                self.ext.append(f"<{tag} {attr}={a[attr]}>")
        if tag in ("iframe", "frame", "object", "embed"): self.devtags += 1
    def handle_endtag(self, tag):
        if tag == "title": self.in_title = False
    def handle_data(self, data):
        self.text.append(data)

check(SITE.is_dir(), "developer-website directory missing")
for rel in REQUIRED:
    p = SITE / rel
    check(p.is_file(), f"missing page {rel}")
for name in ("assets/site.css", "assets/site.js"):
    check((SITE / name).is_file(), f"missing asset {name}")

total_pre = 0
pages_ok = 0
for rel in REQUIRED:
    p = SITE / rel
    if not p.is_file(): continue
    html = p.read_text()
    c = Collector(); c.feed(html)
    text = " ".join(" ".join(c.text).split())
    check(c.lang == "en", f"{rel}: missing lang=en")
    check(c.has_viewport, f"{rel}: missing viewport meta")
    check(c.has_main, f"{rel}: missing main landmark")
    check(c.has_skip, f"{rel}: missing skip link")
    check(c.has_nav_label, f"{rel}: nav missing aria-label")
    check(c.has_title and len("".join(c.text).strip()) > 0, f"{rel}: missing title")
    check(c.h1 == 1, f"{rel}: expected exactly one h1, got {c.h1}")
    check(c.h2 >= 1, f"{rel}: expected at least one h2")
    check(c.has_css and c.has_js, f"{rel}: missing local CSS/JS")
    check(c.devtags == 0, f"{rel}: embedded frame/plugin")
    check(len(c.ext) == 0, f"{rel}: external runtime dependency {c.ext[:3]}")
    check(c.sample == c.pre and c.sample > 0 if c.pre else True, f"{rel}: {c.pre} pre blocks vs {c.sample} samples")
    if c.pre:
        check(c.sample_badges >= c.sample and c.copy == c.sample,
              f"{rel}: code samples need badge+copy ({c.sample_badges} badges, {c.copy} copy, {c.sample} samples)")
    total_pre += c.pre
    # Link resolution.
    for tag, target in c.links:
        if not target or target.startswith(("http:", "https:", "//", "mailto:", "data:")):
            check(False, f"{rel}: non-local asset {target}")
            continue
        path, _, frag = target.partition("#")
        dest = (p.parent / path).resolve() if path else p
        check(dest.is_file(), f"{rel}: broken local link {target}")
        if frag and dest.is_file() and dest.suffix == ".html":
            check(f'id="{frag}"' in dest.read_text(), f"{rel}: broken fragment {target}")
    for href in re.findall(r'<a[^>]+href="([^"]+)"', html):
        if href.startswith(("http:", "https:", "//")):
            if href.startswith(("https://www.npmjs.com/package/@harsimranjit/edgeflow-sdk", "https://github.com/Harsimranjit2004/EdgeFlow")):
                continue
            check(False, f"{rel}: external link {href}")
        elif href.endswith(".html"):
            check((SITE / href).is_file(), f"{rel}: broken page link {href}")
    required_terms = ["Verified", "edgeflow", "Host-verified SDK v2 pilot", "physical Android", "Expo custom development build", "M1–M10 language facade methods are gated"]
    for term in required_terms:
        check(term.lower() in text.lower(), f"{rel}: missing content term {term}")
    if c.pre and "badge verified" not in html and "badge proposed" not in html and "badge unverified" not in html:
        check(False, f"{rel}: code sample without verified/proposed/unverified label")
    pages_ok += 1

# Website-level content requirements.
index = (SITE / "index.html").read_text()
for term in ("search", "feature-grid", "quickstart.html", "compatibility.html", "Unverified"):
    check(term.lower() in index.lower(), f"index missing {term}")
for lang, terms in {
    "react-native.html": ["Expo Go", "development build", "capabilityReport", "closed"],
    "android-kotlin.html": ["Executor", "JNI", "AAR", "Unverified", "minSdk"],
    "ios-swift.html": ["XCFramework", "DispatchQueue", "Unverified", "CEdgeFlow"],
    "package.html": ["@harsimranjit/edgeflow-sdk", "MIT", "Published on npm", "github.io/EdgeFlow"],
    "c-abi.html": ["151", "C11", "ef_engine_create", "struct_size"],
    "cli.html": ["edgeflow.cli.v1", "exit", "authenticity", "unverified"],
    "theory-streaming-observability.html": ["GAP", "payload_token", "disabled by default", "bounded"],
    "theory-model-identity.html": ["manifest_digest", "latest", "trust"],
    "theory-runtime-capability.html": ["UNKNOWN", "stale", "supported"],
    "theory-errors-cancellation.html": ["BUSY", "UNTRUSTED", "timeout"],
}.items():
    body = (SITE / lang).read_text().lower()
    for term in terms:
        check(term.lower() in body, f"{lang}: missing required content {term}")

# CSS contrast check (dark + light theme tokens).
css = (SITE / "assets/site.css").read_text()
def hex_to_rgb(h):
    h = h.lstrip("#"); return tuple(int(h[i:i+2], 16) / 255.0 for i in (0, 2, 4))
def lum(rgb):
    vals = [(c / 12.92 if c <= 0.03928 else ((c + 0.055) / 1.055) ** 2.4) for c in rgb]
    return 0.2126 * vals[0] + 0.7152 * vals[1] + 0.0722 * vals[2]
def ratio(a, b):
    la, lb = lum(hex_to_rgb(a)), lum(hex_to_rgb(b))
    hi, lo = max(la, lb), min(la, lb)
    return (hi + 0.05) / (lo + 0.05)
blocks = {"dark": re.search(r":root\s*\{([^}]*)\}", css, re.S), "light": re.search(r'\[data-theme="light"\]\s*\{([^}]*)\}', css, re.S)}
for theme, block in blocks.items():
    check(block is not None, f"CSS {theme} token block missing")
    if not block: continue
    vars_ = dict(re.findall(r"--([a-z0-9-]+):\s*(#[0-9a-fA-F]{6})", block.group(1)))
    for fg, bg in (("ink", "bg"), ("muted", "bg"), ("accent", "bg"), ("muted", "surface")):
        check(fg in vars_ and bg in vars_, f"CSS {theme} missing {fg}/{bg}")
        if fg in vars_ and bg in vars_:
            r = ratio(vars_[fg], vars_[bg])
            check(r >= 4.5, f"CSS {theme} contrast {fg}/{bg} = {r:.2f} < 4.5")
check("http://" not in css and "https://" not in css and "@import" not in css, "CSS external import")
js = (SITE / "assets/site.js").read_text()
check("fetch(" not in js and "XMLHttpRequest" not in js and "http://" not in js and "https://" not in js,
      "JS external runtime dependency")
check("aria-current" in index and "tabindex=\"-1\"" in index, "accessibility focus markers")
check(total_pre >= 15, f"expected rich code examples, found {total_pre}")
for extra in ("sitemap.xml", "robots.txt", ".nojekyll"):
    check((SITE / extra).is_file(), f"missing site artifact {extra}")
sitemap = (SITE / "sitemap.xml").read_text()
for rel in REQUIRED:
    check(f"https://harsimranjit2004.github.io/EdgeFlow/{rel}" in sitemap, f"sitemap missing {rel}")
check("https://harsimranjit2004.github.io/EdgeFlow/" in (SITE / "package.html").read_text() or "github.io/EdgeFlow" in (SITE / "package.html").read_text(), "package discovery canonical URL")

if fails:
    for f in fails: print(f"WEBSITE FAILURE: {f}")
    print(f"M14 website: FAIL ({len(fails)} failures)")
    sys.exit(1)
print(f"M14 website OK: {pages_ok} pages, {total_pre} labeled code samples, local assets/links, "
      f"accessible landmarks, dark/light contrast >= 4.5, no external dependencies")
