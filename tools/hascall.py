"""hascall.py - does a HUDTerminal call trace (ms fkt hex) set this text? Usage: python3 -I hascall.py calls.txt "text" (exit 0 = yes)"""
import sys
want = sys.argv[2]
for l in open(sys.argv[1]):
    p = l.split()
    if len(p) == 3 and p[1] == '210':
        b = bytes.fromhex(p[2])[3:]
        t = ''.join(chr(c) for c in b if c)   # UTF-16BE (6WA) or one byte: drop the zero bytes
        if t == want:
            sys.exit(0)
sys.exit(1)
