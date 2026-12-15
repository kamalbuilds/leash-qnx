# Host build:  make            (macOS/Linux, unix-socket transport, for UI development)
# QNX build:   make qnx        (needs qnxsdp-env.sh sourced; builds x86_64 and aarch64le)
CFLAGS ?= -O2 -Wall -Wextra -std=gnu11
SRC_D = src/leashd.c src/policy.c src/audit.c src/common.c third_party/monocypher/monocypher.c
SRC_A = src/agentd.c src/common.c
SRC_V = src/verify.c src/audit.c src/common.c third_party/monocypher/monocypher.c

all: bin/leashd bin/leash-agentd bin/leash-verify
bin/leashd: $(SRC_D) src/*.h ; @mkdir -p bin; $(CC) $(CFLAGS) -o $@ $(SRC_D) -lpthread
bin/leash-agentd: $(SRC_A) src/*.h ; @mkdir -p bin; $(CC) $(CFLAGS) -o $@ $(SRC_A) -lpthread
bin/leash-verify: $(SRC_V) src/*.h ; @mkdir -p bin; $(CC) $(CFLAGS) -o $@ $(SRC_V)

QARCH ?= x86_64 aarch64le
qnx:
	for a in $(QARCH); do mkdir -p bin/qnx-$$a; \
	  qcc -Vgcc_nto$$a -O2 -Wall -std=gnu11 -o bin/qnx-$$a/leashd $(SRC_D) -lsocket || exit 1; \
	  qcc -Vgcc_nto$$a -O2 -Wall -std=gnu11 -o bin/qnx-$$a/leash-agentd $(SRC_A) -lsocket || exit 1; \
	  qcc -Vgcc_nto$$a -O2 -Wall -std=gnu11 -o bin/qnx-$$a/leash-verify $(SRC_V) || exit 1; done

test: all
	./test/run.sh

clean: ; rm -rf bin
.PHONY: all qnx test clean
