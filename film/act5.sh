#!/usr/bin/env bash
# act 5: leash-verify on the QNX target, real log then a tampered copy
. /Users/kamal/Desktop/qnx-hack/leash/film/qnx-shell.sh
export FILM_QLOG=/tmp/film-act5.out; rm -f $FILM_QLOG
qrun "cp /data/leash/audit.log /tmp/t.log" 0.8
qrun "/data/leash/leash-verify /tmp/t.log /data/leash/vehicle.pub /data/witness/witness.log" 3
qrun "sed '1s/ALLOW/DENY/' /tmp/t.log > /tmp/t2.log" 1.2
qrun "/data/leash/leash-verify /tmp/t2.log /data/leash/vehicle.pub /data/witness/witness.log" 4.5
