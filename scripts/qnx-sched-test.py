#!/usr/bin/env python3
# Scheduling evidence against a running QNX target: idle | sporadic | fifo | state

import socket, threading, time, json, sys
H='100.106.238.109'
def conn(p):
    s=socket.create_connection((H,p),timeout=30); return s
def req(s,line):
    s.sendall((line+'\n').encode()); b=b''
    while not b.endswith(b'\n'): 
        d=s.recv(4096)
        if not d: break
        b+=d
    return json.loads(b)
def phase(name, port, burn_ms, idle_s=0):
    ctl=conn(port); smp=conn(port)
    before=req(ctl,'STATE'); samples=[before]; stop=False
    def sampler():
        while not stop:
            try: samples.append(req(smp,'STATE'))
            except Exception as e: samples.append({'err':str(e)}); 
            time.sleep(0.25)
    t=threading.Thread(target=sampler); t.start()
    burn=None
    if burn_ms:
        time.sleep(1.5); t0=time.time(); burn=req(ctl,'BURN %d'%burn_ms); burn['client_wall_s']=round(time.time()-t0,2); time.sleep(2.5)
    else: time.sleep(idle_s)
    stop=True; t.join()
    after=req(ctl,'STATE')
    ok=[x for x in samples if 'loop_ticks' in x]
    return dict(name=name,port=port,burn=burn,before=before,after=after,
      peak_sample=max(ok,key=lambda x:x['loop_jitter_max_us']),
      win_max_peak=max(x['loop_jitter_max_us'] for x in ok), win_p99_peak=max(x['loop_jitter_p99_us'] for x in ok),
      all_max_before=before['loop_jitter_max_all_us'], all_max_after=after['loop_jitter_max_all_us'],
      overruns_before=before['loop_overruns'], overruns_after=after['loop_overruns'],
      ticks_before=before['loop_ticks'], ticks_after=after['loop_ticks'], nsamples=len(ok),
      win_max_series=[x['loop_jitter_max_us'] for x in ok])
which=sys.argv[1]
if which=='idle': r=phase('idle',7700,0,10)
elif which=='sporadic': r=phase('burn3000_sporadic',7700,3000)
elif which=='fifo': r=phase('burn3000_fifo',7701,3000)
elif which=='state':
    s=conn(7700); r=req(s,'STATE')
print(json.dumps(r,indent=1))
