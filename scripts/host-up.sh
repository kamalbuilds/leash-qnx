#!/usr/bin/env bash
# Host stack for console development: leashd + leash-agentd on :7700 + console on :${LEASH_CONSOLE_PORT:-8090}.
set -euo pipefail
cd "$(dirname "$0")/.."
mkdir -p var
pkill -f 'bin/leashd' 2>/dev/null || true
pkill -f 'bin/leash-agentd' 2>/dev/null || true
pkill -f 'node server.mjs' 2>/dev/null || true
sleep 0.3
bin/leashd -p policy/vehicle.policy -l var/audit.log -k var/vehicle.key -P var/witness.pub -w var/witness.log -t ${LEASH_T0:-10} 2>var/leashd.err &
sleep 0.3
bin/leash-agentd -a var/audit.log -p 7700 2>var/agentd.err &
(cd console && LEASH_CONSOLE_PORT=${LEASH_CONSOLE_PORT:-8090} exec node server.mjs >../var/console.log 2>&1) &
sleep 1.5
printf 'STATE\n' | nc -w 2 127.0.0.1 7700
echo "console: http://127.0.0.1:${LEASH_CONSOLE_PORT:-8090}"
