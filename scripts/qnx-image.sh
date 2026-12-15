#!/usr/bin/env bash
# Build a QNX 8.0 x86_64 QEMU image with Leash installed, then boot it (single CPU so contention is real).
# Requires: SDP 8.0 environment sourced (qnxsdp-env.sh), bin/qnx-x86_64/* from 'make qnx'.
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/.." && pwd)
WORK=${WORK:-$HOME/leash-vm}
mkdir -p "$WORK/local/snippets"
cd "$WORK"
B=$ROOT/bin/qnx-x86_64
cat > local/snippets/data_files.custom <<EOF
[uid=0 gid=0 perms=0755] /data/leash/leashd = $B/leashd
[uid=0 gid=0 perms=0755] /data/leash/leash-agentd = $B/leash-agentd
[uid=0 gid=0 perms=0755] /data/leash/leash-verify = $B/leash-verify
[uid=0 gid=0 perms=0644] /data/leash/vehicle.policy = $ROOT/policy/vehicle.policy
[uid=0 gid=0 perms=0644] /data/leash/slm-leash.xml = $ROOT/etc/slm-leash.xml
[type=dir uid=0 gid=0 perms=0755] /data/witness
EOF
cat > local/snippets/post_start.custom <<'EOF'
echo "leash: starting authorization boundary"
/data/leash/leashd -p /data/leash/vehicle.policy -l /data/leash/audit.log -k /data/leash/vehicle.key -P /data/leash/vehicle.pub -w /data/witness/witness.log -g 100 -r 50 -c 0 &
waitfor /dev/leash 5
chmod 0644 /data/leash/audit.log
on -d sh -c 'while true; do /data/leash/leash-agentd -a /data/leash/audit.log -p 7700 -u 100 -g 100 -r 55 -b 1000 -T 10000 -c 0; echo "leash: agentd exited, restarting"; sleep 0.1; done'
EOF
mkqnximage --type=qemu --arch=x86_64 --hostname=leash --ssh-ident=none --clean --build "${@}"
echo "image built in $WORK/output"
