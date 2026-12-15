#!/usr/bin/env bash
# Private recording stack (does not touch anyone else's :7700). usage: film/stack.sh start [cycle_offset_s] | stop | kill-agent
R=/Users/kamal/Desktop/qnx-hack/leash
S=/tmp/film-stack; AP=7790; CP=8091
case "$1" in
start)
  "$0" stop >/dev/null 2>&1; rm -rf $S; mkdir -p $S; cd $R
  bin/leashd -p policy/vehicle.policy -l $S/audit.log -k $S/vehicle.key -P $S/vehicle.pub -w $S/witness.log -t ${2:-0} 2>$S/leashd.err & echo $! > $S/leashd.pid
  sleep 0.4
  ( while :; do bin/leash-agentd -a $S/audit.log -p $AP 2>>$S/agentd.err & echo $! > $S/agentd.pid; wait $!; date +%s%N > $S/agentd.died; sleep 0.15; done ) >/dev/null 2>&1 &
  echo $! > $S/super.pid
  ( cd console && LEASH_CONSOLE_PORT=$CP LEASH_AGENT=127.0.0.1:$AP LEASH_AUDIT_LOG=$S/audit.log LEASH_WITNESS_PUB=$S/vehicle.pub LEASH_WITNESS_LOG=$S/witness.log node server.mjs >$S/console.log 2>&1 & echo $! > $S/console.pid )
  sleep 1.5; printf 'STATE\n' | nc -w 2 127.0.0.1 $AP ;;
kill-agent) kill -9 $(cat $S/agentd.pid) ;;
stop)
  for f in console super agentd leashd; do [ -f $S/$f.pid ] && kill $(cat $S/$f.pid) 2>/dev/null; done
  pkill -f "leash-agentd -a $S" 2>/dev/null; pkill -f "leashd -p policy/vehicle.policy -l $S" 2>/dev/null; true ;;
esac
