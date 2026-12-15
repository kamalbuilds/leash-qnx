#!/usr/bin/env bash
# QNX target shell: terminal capture of commands that really run on the QNX 8.0 target.
# FILM_QNX_SSH="ssh -p 2222 root@host" runs each command on the target; unset runs locally (host rehearsal).
. /Users/kamal/Desktop/qnx-hack/leash/film/typed.sh
qrun() { say_cmd "$1"; if [ -n "$FILM_QNX_SSH" ]; then $FILM_QNX_SSH "$1"; else eval "$1"; fi; sleep "${2:-1.2}"; }
