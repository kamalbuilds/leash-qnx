#!/usr/bin/env bash
# act 1 opener: the QNX target (uname, pidin, /dev/leash)
. /Users/kamal/Desktop/qnx-hack/leash/film/qnx-shell.sh
if [ -n "$FILM_QNX_SSH" ]; then
  qrun "uname -a" 1.6
  qrun "pidin -f ana | grep -E 'leashd|leash-agentd'" 2
  qrun "ls -l /dev/leash" 2.2
else
  qrun "uname -a" 1.6
  qrun "ps -axo pid,user,comm | grep -E 'leashd|leash-agentd' | grep -v grep" 2
  qrun "ls -l /tmp/film-leash.sock" 2.2
fi
