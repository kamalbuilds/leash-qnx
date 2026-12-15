#!/usr/bin/env bash
# QNX target shell: every command really runs in the QNX 8.0 root shell over the VM serial console (node qx.mjs).
# Output is also appended to $FILM_QLOG when set, so narration numbers come from what was on screen.
. /Users/kamal/Desktop/qnx-hack/leash/film/typed.sh
QX=/Users/kamal/Desktop/qnx-hack/leash/film/qx.mjs
qprompt() { printf '\033[38;5;80m#\033[0m '; }
qrun() { qprompt; local s="$1" i; for ((i=0;i<${#s};i++)); do printf '%s' "${s:i:1}"; sleep 0.04; done; sleep 0.35; printf '\n'
  local o; o=$(node $QX "$1" 2>/dev/null); [ -n "$o" ] && printf '%s\n' "$o"; [ -n "$FILM_QLOG" ] && printf '%s\n' "$o" >> $FILM_QLOG; sleep "${2:-1.2}"; }
