#!/bin/sh
# Build + test ahead-hud on a host (Linux / macOS, cc + python3; node and OpenSSL optional). Needs nothing outside this folder.
#   sh build.sh            build everything into out/, run every test
set -eu
here=$(cd "$(dirname "$0")" && pwd); cd "$here"; S=src; O=out
CC=${CC:-cc}; F="-std=c99 -Wall -Wextra -Werror -O2"
mkdir -p $O
echo "== build"
$CC $F -o $O/nav_test $S/test/nav_test.c $S/core/cl_nav.c
$CC $F -o $O/ahead_view $S/example/ahead_view.c $S/core/cl_nav.c $S/core/cl_demo.c
SSL=0
if printf '#include <openssl/hmac.h>\nint main(void){return 0;}\n' | $CC -x c -o /dev/null - -lcrypto 2>/dev/null; then
  $CC $F -DWITH_OPENSSL -o $O/ahead_hud_recv $S/receiver/ahead_hud_recv.c -lcrypto; SSL=1
else $CC $F -o $O/ahead_hud_recv $S/receiver/ahead_hud_recv.c; echo "(no OpenSSL: receiver built without AUTH)"; fi

echo "== parser test"; $O/nav_test
if command -v node >/dev/null 2>&1; then echo "== phone/car agreement"; node tools/agree.js $O/nav_test; else echo "(no node: agreement test skipped)"; fi

echo "== end to end: phone -> receiver -> files -> viewer"
D=$(mktemp -d); PORT=${PORT:-$((20000 + $$ % 20000))}
$O/ahead_hud_recv --port $PORT --dir "$D" --open --once 2>/dev/null & R=$!
$O/ahead_view --dir "$D" --for 6 > $O/e2e-views.txt 2>$O/e2e-log.txt & H=$!
sleep 0.5
python3 -I tools/fakephone.py 127.0.0.1 $PORT > $O/e2e-phone.txt
wait $R; wait $H
grep -q "BLA1 OK hud" $O/e2e-phone.txt || { echo "FAIL: receiver did not take the HUD lines"; exit 1; }
test -s "$D/ahead_hud_nav.txt" || { echo "FAIL: no nav file"; exit 1; }
grep -q "Station Road" $O/e2e-views.txt || { cat $O/e2e-views.txt; echo "FAIL: the viewer did not show the street"; exit 1; }
echo "end to end: OK ($(wc -l < $O/e2e-views.txt) views)"

if [ $SSL = 1 ]; then
  echo "== AUTH (challenge-response with a pairing token)"
  TOK=$(python3 -I -c "import os;print(os.urandom(32).hex())"); echo "p-test $TOK" > "$D/tokens"
  $O/ahead_hud_recv --port $((PORT + 1)) --dir "$D" --tokens "$D/tokens" --once 2>/dev/null & R=$!; sleep 0.3
  python3 -I tools/fakephone.py 127.0.0.1 $((PORT + 1)) p-test $TOK auth-test > $O/auth.txt; wait $R
  grep -q "^AUTH-TEST OK" $O/auth.txt || { cat $O/auth.txt; echo "FAIL: auth"; exit 1; }
  echo "AUTH: OK (wrong mac refused, HUD refused before auth, right mac taken)"
  if python3 -c "import cryptography" 2>/dev/null; then
    echo "== APAIR (the phone pairs itself on the head unit's own Wi-Fi)"
    $O/ahead_hud_recv --port $((PORT + 2)) --dir "$D" --tokens "$D/tokens2" --apair-net 127.0.0.0/8 2>/dev/null & R=$!; sleep 0.3
    python3 -I tools/fakephone.py 127.0.0.1 $((PORT + 2)) p-auto - apair-test > $O/apair.txt || true; kill $R 2>/dev/null; wait $R 2>/dev/null || true
    grep -q "^APAIR-TEST OK" $O/apair.txt || { cat $O/apair.txt; echo "FAIL: apair"; exit 1; }
    echo "APAIR: OK (paired with no code, SET + PING taken, AUTH with the new token)"
  else echo "(no python cryptography: APAIR test skipped)"; fi
fi
rm -rf "$D"
echo "ALL OK"
