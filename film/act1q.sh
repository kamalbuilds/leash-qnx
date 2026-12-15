#!/usr/bin/env bash
# act 1 opener: the QNX target (uname, pidin, /dev/leash, unprivileged write refused)
. /Users/kamal/Desktop/qnx-hack/leash/film/qnx-shell.sh
qrun "uname -a" 1.6
qrun "pidin -f an | grep leash" 2
qrun "ls -l /dev/leash" 2
qrun "on -u 1000:1000 sh -c 'echo STATE > /dev/leash'" 2.4
