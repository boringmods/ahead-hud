"""readme2html.py - README.md -> docs/developers.html (one self-contained page, light/dark). Part of ahead-hud, MIT licence.
Usage: python3 -I tools/readme2html.py README.md docs/developers.html   (needs the python markdown package)"""
import markdown, re, sys
src, dst = sys.argv[1], sys.argv[2]
md = open(src).read()
md = md.replace('](docs/img/', '](img/')
body = markdown.markdown(md, extensions=['tables', 'fenced_code'])
body = re.sub(r'<code>docs/img/', '<code>img/', body)
title = 'Put Ahead on your car\'s HUD / cluster - developer guide'
css = """
:root{--bg:#ffffff;--fg:#1b1d22;--muted:#5b6270;--line:#e3e6eb;--code:#f4f5f7;--accent:#e2531f;--link:#1f63d6}
@media (prefers-color-scheme:dark){:root{--bg:#0e1014;--fg:#e7e9ee;--muted:#9aa1ad;--line:#262a33;--code:#171a21;--accent:#ff7a45;--link:#7fb0ff}}
*{box-sizing:border-box}
body{margin:0;background:var(--bg);color:var(--fg);font:16px/1.6 -apple-system,BlinkMacSystemFont,"Segoe UI",Roboto,Helvetica,Arial,sans-serif}
main{max-width:920px;margin:0 auto;padding:40px 22px 80px}
h1{font-size:2rem;line-height:1.2;margin:0 0 .6em;letter-spacing:-.01em}
h1::after{content:"";display:block;width:56px;height:4px;background:var(--accent);border-radius:2px;margin-top:14px}
h2{font-size:1.35rem;margin:2.2em 0 .6em;padding-top:.4em;border-top:1px solid var(--line)}
p,li{color:var(--fg)} li{margin:.25em 0}
a{color:var(--link);text-decoration:none} a:hover{text-decoration:underline}
img{max-width:100%;height:auto;border-radius:8px;border:1px solid var(--line);display:block;margin:12px 0 4px;background:#000}
p em{color:var(--muted);font-size:.92em}
code{font:13.5px/1.5 ui-monospace,SFMono-Regular,Menlo,Consolas,monospace;background:var(--code);padding:.1em .35em;border-radius:4px}
pre{background:var(--code);border:1px solid var(--line);border-radius:8px;padding:14px 16px;overflow-x:auto}
pre code{background:none;padding:0;font-size:13px}
table{border-collapse:collapse;width:100%;margin:12px 0;font-size:.93em;display:block;overflow-x:auto}
th,td{border:1px solid var(--line);padding:7px 10px;text-align:left;vertical-align:top}
th{background:var(--code)}
strong{font-weight:650}
footer{margin-top:48px;color:var(--muted);font-size:.85em;border-top:1px solid var(--line);padding-top:14px}
"""
html = f"""<!DOCTYPE html>
<html lang="en"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<meta name="color-scheme" content="light dark"><title>{title}</title><style>{css}</style></head>
<body><main>
{body}
<footer>ahead-hud - developer guide. Generated from README.md; open it from the project's docs/ folder so the pictures load.</footer>
</main></body></html>
"""
# links to repo files (not http, not anchors, not img/) are relative to the project root: one level up from docs/
html = re.sub(r'href="(?!https?:|#|img/|\.\./)([^"]+)"', r'href="../\1"', html)
open(dst, 'w').write(html)
