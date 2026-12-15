#!/usr/bin/env python3
# Polls STATE on the agent port every 20 ms for N seconds and prints outage and loop_ticks progress.
import socket, time, json, sys
H, P, N = sys.argv[1], int(sys.argv[2]), float(sys.argv[3])
t0 = time.time(); last_ok = None; fails = []; recov = None; first = None; ticks_first = ticks_last = None; down = False
tick_at_fail = None
while time.time() - t0 < N:
    try:
        s = socket.create_connection((H, P), timeout=0.5); s.sendall(b'STATE\n'); b = b''
        while not b.endswith(b'\n'):
            d = s.recv(4096)
            if not d: raise OSError('eof')
            b += d
        s.close(); j = json.loads(b); now = time.time() - t0
        if down and recov is None: recov = now; tick_recov = j['loop_ticks']
        if ticks_first is None: ticks_first = j['loop_ticks']
        ticks_last = j['loop_ticks']; last_ok = now; tick_at_fail = j['loop_ticks']
    except Exception:
        now = time.time() - t0
        if not down: down = True; fails.append(now); first = now; t_down_ticks = tick_at_fail
    time.sleep(0.02)
print(json.dumps(dict(down_at_s=first, up_at_s=recov, outage_s=(recov - first) if recov and first else None,
  ticks_before_outage=t_down_ticks if first else None, ticks_at_recovery=tick_recov if recov else None,
  ticks_first=ticks_first, ticks_last=ticks_last)))
