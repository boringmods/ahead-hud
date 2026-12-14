#!/bin/sh
# Pre-publish check: nothing private, nothing from closed projects, no secrets. Exit 0 = clean.
# Patterns are built from pieces so this script does not match itself.
here=$(cd "$(dirname "$0")" && pwd); cd "$here"
L='Luc''as'; P1='Poly''Form'; S1='st1''ng'; N1='NBT''-AAD'; H1='har''den'; B1='bl''_lic'
PAT="$L|$P1|$S1|$N1|$H1|$B1|licen[cs]e.?code|licen[cs]e.?key|bl_lic|activat|anti.?crack|bl_player|bl_agent|bl_bridge|bl_cluster|bl-config|bl-firebase|bl-meta|bl-xpost|bl-allsocials|bl-fanout|BEGIN [A-Z ]*PRIVATE KEY|api[_-]?key|secret[_-]?key|password|passwd|AKIA[0-9A-Z]{16}|ghp_[0-9A-Za-z]{20,}|sk_live|xox[bp]-|docs/(AHEAD|IDRIVE|BL-|CLUSTER)|driver-app/|idrive/"
# 14 Dec: the in-car drawing layer (the car's own display bus, its calls and handles) stays private: never publish it again
H2='HUD''Terminal'; PAT="$PAT|$H2|backend_most|id6-most|cl_navd|cl_hud\\.|MOST''SubSystem|FBlock|NBT EVO"
fail=0
hits=$(grep -rniE "$PAT" --exclude=scrub.sh --exclude-dir=out --exclude-dir=.git . | grep -v '^./LICENSE:' || true)
# 'licen' anywhere except the licence/notice words in LICENSE, NOTICE, README's Licence section and the MIT headers
lic=$(grep -rniE 'licen' --exclude=scrub.sh --exclude-dir=out . | grep -viE '^./(LICENSE|NOTICE):|MIT licen|licence: MIT|LICENSE|^./README.md:.*(## Licence|Licence|licence)|its LICENSE|licence \(|licence\.' || true)
# UK-style number plates (two letters, two digits, three letters) and similar
plates=$(grep -rnE '\b[A-Z]{2}[0-9]{2} ?[A-Z]{3}\b' --exclude=scrub.sh --exclude-dir=out --include='*.c' --include='*.h' --include='*.js' --include='*.py' --include='*.md' --include='*.sh' . || true)
[ -n "$hits" ] && { echo "== forbidden words:"; echo "$hits"; fail=1; }
[ -n "$lic" ] && { echo "== 'licen' outside the licence texts:"; echo "$lic"; fail=1; }
[ -n "$plates" ] && { echo "== plate-like strings:"; echo "$plates"; fail=1; }
# binary files: only the rendered PNGs
bins=$(find . -type f ! -path './out/*' ! -path './.git/*' ! -name '*.png' -exec grep -lI . {} + 2>/dev/null | wc -l); all=$(find . -type f ! -path './out/*' ! -path './.git/*' ! -name '*.png' | wc -l)
[ "$bins" != "$all" ] && { echo "== unexpected binary files"; fail=1; }
[ $fail = 0 ] && echo "SCRUB CLEAN ($(find . -type f ! -path './out/*' ! -path './.git/*' | wc -l) files)" || echo "SCRUB FAILED"
exit $fail
