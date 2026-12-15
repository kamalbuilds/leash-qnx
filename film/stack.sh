#!/usr/bin/env bash
# Private recording stack, isolated (agent :7790, console :8091, LEASH_SOCK=/tmp/film-leash.sock), exact-PID lifecycle.
# usage: film/stack.sh up [t0] | kill-agent | down
R=/Users/kamal/Desktop/qnx-hack/leash
FS=/tmp/film-stack; export FS
export LEASH_SOCK=/tmp/film-leash.sock FILM_AGENT_PORT=7790
down() { for f in console super agentd leashd; do [ -f $FS/$f.pid ] && kill $(cat $FS/$f.pid) 2>/dev/null; done; sleep 0.3; [ -f $FS/agentd.pid ] && kill -9 $(cat $FS/agentd.pid) 2>/dev/null; rm -f $FS/*.pid /tmp/film-leash.sock; }
case "$1" in
up)
  down; mkdir -p $FS; rm -f $FS/audit.log $FS/witness.log $FS/vehicle.key $FS/vehicle.pub; cd $R
  bin/leashd -p policy/vehicle.policy -l $FS/audit.log -k $FS/vehicle.key -P $FS/vehicle.pub -w $FS/witness.log -t ${2:-0} 2>$FS/leashd.err & echo $! > $FS/leashd.pid
  sleep 0.5
  bash film/super.sh >/dev/null 2>&1 & echo $! > $FS/super.pid
  ( cd console; LEASH_CONSOLE_PORT=8091 LEASH_AGENT=127.0.0.1:7790 LEASH_AUDIT_LOG=$FS/audit.log LEASH_WITNESS_PUB=$FS/vehicle.pub LEASH_WITNESS_LOG=$FS/witness.log node server.mjs >$FS/console.log 2>&1 & echo $! > $FS/console.pid )
  sleep 1.5; (printf 'STATE\n'; sleep 0.5) | nc 127.0.0.1 7790 | head -c 160; echo ;;
kill-agent) kill -9 $(cat $FS/agentd.pid) ;;
down) down ;;
esac
