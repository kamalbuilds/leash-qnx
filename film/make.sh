#!/usr/bin/env bash
# Full re-take: film/make.sh [out.mp4]. Host rehearsal by default; for QNX set LEASH_AGENT=host:7700 FILM_KILL='ssh target slay -9 leash-agentd' FILM_QNX_SSH='ssh ...' and pass --base for the console.
set -e
cd /Users/kamal/Desktop/qnx-hack/leash
[ -z "$FILM_NO_STACK" ] && film/stack.sh up 0
cd film
for a in act1 act2 act3 act4; do lockf -t 0 /tmp/deepsurge-rec.lock node record.mjs $a; done
cd ..; for s in act0 act1q act5; do film/term.sh film/$s.sh film/clips/$s.mp4 100 22; done
cd film; node mkvo.mjs; node tts.mjs vo.json; node assemble.mjs film.json ${1:-../submission/leash-demo.mp4}
