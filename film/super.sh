#!/usr/bin/env bash
# restart supervisor: leash-agentd is relaunched 100 ms after it dies (host stand-in for the QNX launch monitor)
# env: FS (stack dir)
export LEASH_SOCK=/tmp/film-leash.sock
cd /Users/kamal/Desktop/qnx-hack/leash
trap 'kill -9 $(cat $FS/agentd.pid) 2>/dev/null; exit 0' TERM
while :; do bin/leash-agentd -a $FS/audit.log -p ${FILM_AGENT_PORT:-7790} 2>>$FS/agentd.err & echo $! > $FS/agentd.pid; wait $!; sleep 0.1; done
