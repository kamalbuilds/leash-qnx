#!/usr/bin/env bash
# act 5: verify the real audit log, flip one verdict, verify again. FILM_STACK = dir with audit.log vehicle.pub witness.log
. /Users/kamal/Desktop/qnx-hack/leash/film/typed.sh
R=/Users/kamal/Desktop/qnx-hack/leash
FS=${FILM_STACK:-/tmp/film-stack}
export PATH=$R/bin:$PATH
T=/tmp/film-term; rm -rf $T; mkdir -p $T; cp $FS/audit.log $FS/vehicle.pub $FS/witness.log $T/; cd $T
N=$(grep -n '^E|[0-9]*|[0-9]*|DENY' audit.log | head -1 | cut -d: -f1)
run "leash-verify audit.log vehicle.pub witness.log" 2.8
run "sed -i.bak '${N}s/DENY/ALLOW/' audit.log" 1.2
run "leash-verify audit.log vehicle.pub witness.log" 4
