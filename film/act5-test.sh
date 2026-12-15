#!/usr/bin/env bash
R=/Users/kamal/Desktop/qnx-hack/leash
. $R/film/typed.sh
export PATH=$R/bin:$PATH
T=/tmp/film-term; rm -rf $T; mkdir -p $T; cp $R/var/audit.log $R/var/witness.pub $R/var/witness.log $T/; cd $T
run "leash-verify audit.log witness.pub witness.log" 1.0
run "sed -i.bak '3s/DENY/ALLOW/' audit.log" 0.6
run "leash-verify audit.log witness.pub witness.log" 2
