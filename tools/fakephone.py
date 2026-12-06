"""fakephone.py - a minimal phone for the build tests (part of ahead-hud, MIT licence).
Usage: python3 -I fakephone.py host port                         -> HELLO, a few HUD lines, BYE (receiver in --open mode)
       python3 -I fakephone.py host port id tokenhex auth-test   -> checks the AUTH challenge-response, prints AUTH-TEST OK"""
import hashlib, hmac, socket, sys, time

host, port = sys.argv[1], int(sys.argv[2])
s = socket.create_connection((host, port), timeout=5)
f = s.makefile('rwb')


def ask(line):
    f.write((line + '\n').encode()); f.flush()
    r = f.readline().decode().rstrip('\r\n'); print('car:', r); return r


def send(line):
    f.write((line + '\n').encode()); f.flush(); print('phone:', line)


hello = ask('BLA1 HELLO')
if len(sys.argv) > 5:
    pid, tok = sys.argv[3], bytes.fromhex(sys.argv[4])
    nonce = bytes.fromhex(hello.split('nonce=')[1].split()[0])
    ok = ask('BLA1 HUD LIM 30 mph').startswith('BLA1 ERR')            # HUD before AUTH: refused
    ok &= ask('BLA1 AUTH %s %s' % (pid, '00' * 32)).startswith('BLA1 ERR')   # wrong mac: refused
    mac = hmac.new(tok, b'BLA1auth' + nonce, hashlib.sha512).digest()[:32]
    ok &= ask('BLA1 AUTH %s %s' % (pid, mac.hex())) == 'BLA1 OK auth'
    ok &= ask('BLA1 HUD LIM 30 mph') == 'BLA1 OK hud'
    print('AUTH-TEST', 'OK' if ok else 'FAILED')
    sys.exit(0 if ok else 1)
for line in ('BLA1 HUD LIM 50 kmh', 'BLA1 HUD NAV 2 90 R p 200 m j=-90,0 l=lsSR Station Road', 'BLA1 HUD NAV 2 90 R p 180 m Station Road'):
    send(line); time.sleep(0.3)
print('car:', f.readline().decode().rstrip())   # the one 'BLA1 OK hud'
for k in range(8):   # keep-alive: the HUD watches 5 s after it comes up, and drops anything 4 s old
    send('BLA1 HUD NAV 2 90 R p %d m Station Road' % (160 - 10 * k)); time.sleep(1)
ask('BLA1 BYE')
