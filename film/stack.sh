#!/usr/bin/env bash
# Host rehearsal stack = scripts/host-up.sh (:7700, console :8090) + supervisor restarting leash-agentd.
# usage: film/stack.sh up [t0] | kill-agent | down
R=/Users/kamal/Desktop/qnx-hack/leash
case "$1" in
up)
  pkill -f "film/super.sh" 2>/dev/null; pkill -x leash-agentd 2>/dev/null
  LEASH_T0=${2:-10} $R/scripts/host-up.sh >/dev/null 2>&1
  pkill -x leash-agentd 2>/dev/null; sleep 0.3
  ( bash $R/film/super.sh >/dev/null 2>&1 & )
  sleep 1; (printf 'STATE\n'; sleep 0.5) | nc 127.0.0.1 7700 | head -c 160; echo ;;
kill-agent) pkill -9 -x leash-agentd ;;
down) pkill -f "film/super.sh"; pkill -x leash-agentd; pkill -x leashd; pkill -f 'node server.mjs'; true ;;
esac
