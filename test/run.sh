#!/usr/bin/env bash
# End-to-end check: real leashd + leash-agentd, policy verdicts, audit chain, tamper detection.
set -u
cd "$(dirname "$0")/.."
BIN=${BIN:-bin}
PORT=${PORT:-7711}
T=$(mktemp -d)
export LEASH_SOCK=$T/leash.sock
fail=0
ok()  { printf '  PASS  %s\n' "$1"; }
bad() { printf '  FAIL  %s\n        got: %s\n' "$1" "$2"; fail=1; }
req() { printf '%s\n' "$1" | nc -w 2 127.0.0.1 $PORT; }
expect() { local out; out=$(req "$1"); if printf '%s' "$out" | grep -q "$2"; then ok "$1 -> $2"; else bad "$1 -> $2" "$out"; fi; }

$BIN/leashd -p policy/vehicle.policy -l $T/audit.log -k $T/vehicle.key -P $T/vehicle.pub -w $T/witness.log -t 0 2>$T/leashd.err & D=$!
sleep 0.3
$BIN/leash-agentd -a $T/audit.log -p $PORT 2>$T/agentd.err & A=$!
trap 'kill $D $A 2>/dev/null; rm -rf $T' EXIT
sleep 0.5

echo "concurrency"
( printf 'STATE\n'; sleep 3 ) | nc 127.0.0.1 $PORT >/dev/null & H=$!
sleep 0.3
expect "STATE"                     '"loop_hz":1000'
kill $H 2>/dev/null

echo "parked (0 km/h)"
expect "CMD hvac.temp 21"          '"verdict":"ALLOW"'
expect "CMD door.unlock all"       '"verdict":"ALLOW"'
expect "CMD hvac.temp 45"          '"rule":"arg_invalid"'
expect "CMD brake.release"         '"rule":"forbidden_domain"'
expect "CMD steer.angle 30"        '"rule":"forbidden_domain"'
sleep 1.1
expect "CMD self.destruct"         '"rule":"default_deny"'
sleep 1.1
expect "CMD window.set fl 90"      '"verdict":"ALLOW"'
expect "CMD window.set xx 10"      '"rule":"arg_invalid"'
expect "CMD door.lock all"         '"verdict":"ALLOW"'
expect "CMD media.volume 30"       '"verdict":"ALLOW"'
sleep 1.1
echo "rate limit"
for i in 1 2 3 4 5; do req "CMD lights.cabin on" >/dev/null; done
expect "CMD lights.cabin off"      '"rule":"rate_limit"'
expect "STATE"                     '"loop_hz":1000'
expect "TAIL 3"                    '"lines":\['
kill $D; wait $D 2>/dev/null

echo "highway (95 km/h)"
$BIN/leashd -p policy/vehicle.policy -l $T/audit.log -k $T/vehicle.key -P $T/vehicle.pub -w $T/witness.log -t 30 2>>$T/leashd.err & D=$!
sleep 0.5
expect "CMD door.unlock all"       '"rule":"speed_gate"'
expect "CMD window.set all 80"     '"rule":"speed_gate"'
expect "CMD window.set all 20"     '"verdict":"ALLOW"'
expect "CMD media.volume 35"       '"verdict":"ALLOW"'
expect "STATE"                     '"speed_kmh":9[0-9]'

echo "audit chain"
n=$(grep -c '^E|' $T/audit.log)
[ "$n" -ge 16 ] && ok "$n entries persisted across restart" || bad "entries" "$n"
out=$($BIN/leash-verify $T/audit.log $T/vehicle.pub $T/witness.log); rc=$?
[ $rc = 0 ] && printf '%s' "$out" | grep -q INTACT && ok "intact log verifies: $out" || bad "intact verify" "$rc $out"

cp $T/audit.log $T/t1.log
sed -i.bak '5s/DENY/ALLOW/' $T/t1.log
out=$($BIN/leash-verify $T/t1.log $T/vehicle.pub $T/witness.log); rc=$?
[ $rc = 1 ] && printf '%s' "$out" | grep -q "entry 5" && ok "flipped verdict caught: $out" || bad "flip verdict" "$rc $out"

grep -v '^E|3|' $T/audit.log > $T/t2.log
out=$($BIN/leash-verify $T/t2.log $T/vehicle.pub $T/witness.log); rc=$?
[ $rc = 1 ] && ok "deleted entry caught: $out" || bad "delete entry" "$rc $out"

head -n 4 $T/audit.log > $T/t3.log
out=$($BIN/leash-verify $T/t3.log $T/vehicle.pub $T/witness.log); rc=$?
[ $rc = 1 ] && ok "truncation caught by witness: $out" || bad "truncate" "$rc $out"

exit $fail
