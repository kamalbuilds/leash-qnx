#!/usr/bin/env bash
# Build a QNX 8.0 x86_64 QEMU image with Leash installed; /data/leash/leash-start.sh runs at boot from ifs_start.custom.
# Requires: SDP 8.0 environment sourced (qnxsdp-env.sh), bin/qnx-x86_64/* from 'make qnx'.
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/.." && pwd)
WORK=${WORK:-$HOME/leash-vm}
mkdir -p "$WORK/local/snippets"
cd "$WORK"
B=$ROOT/bin/qnx-x86_64
cat > local/snippets/data_files.custom <<EOF
[uid=0 gid=0 perms=755] leash/leashd=$B/leashd
[uid=0 gid=0 perms=755] leash/leash-agentd=$B/leash-agentd
[uid=0 gid=0 perms=755] leash/leash-verify=$B/leash-verify
[uid=0 gid=0 perms=644] leash/vehicle.policy=$ROOT/policy/vehicle.policy
[uid=0 gid=0 perms=755] leash/leash-start.sh=$ROOT/scripts/leash-start.sh
EOF
echo '/data/leash/leash-start.sh' > local/snippets/ifs_start.custom
mkqnximage --type=qemu --arch=x86_64 --hostname=leash --ssh-ident=none --users=root:qnxuser:user1:user2:user3:user4:user5:user6:agent --clean --build "${@}"
echo "image built in $WORK/output"
