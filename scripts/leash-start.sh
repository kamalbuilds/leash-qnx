#!/bin/sh
# Boot-time launcher on the QNX 8.0 target (installed as /data/leash/leash-start.sh, run from post_startup).
L=/data/leash
mkdir -p /data/witness
AID=$(grep '^agent:' /etc/passwd | cut -d: -f3)
echo "leash: leashd up, /dev/leash owned root:$AID 0660, control loop SCHED_FIFO 50 on cpu 0"
$L/leashd -p $L/vehicle.policy -l $L/audit.log -k $L/vehicle.key -P $L/vehicle.pub \
    -w /data/witness/witness.log -g $AID -r 50 -c 0 2>>$L/leashd.err &
waitfor /dev/leash 5
(
    while true; do
        $L/leash-agentd -a $L/audit.log -p 7700 -u $AID -g $AID -r 55 -b 1000 -T 10000 -c 0 2>>$L/agentd.err
        echo "leash: agentd exited $(date), restarting" >>$L/restarts.log
        sleep 1
    done
) &
echo "leash: agentd up as uid $AID, SCHED_SPORADIC 1 ms / 10 ms, port 7700"
