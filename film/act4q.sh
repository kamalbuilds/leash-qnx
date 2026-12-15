#!/usr/bin/env bash
# act 4 aftermath: the QNX launcher logged the restart
. /Users/kamal/Desktop/qnx-hack/leash/film/qnx-shell.sh
export FILM_QLOG=/tmp/film-act4q.out; rm -f $FILM_QLOG
qrun "tail -n 3 /data/leash/restarts.log" 2.4
qrun "pidin -f an | grep leash" 3
