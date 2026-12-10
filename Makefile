# Ambilight — build and tests
#   make host         host build (macOS/Linux, -DHOST: frames from an image file)
#   make arm          static armv7 binary for the TV (in Docker)
#   make test         unit, integration and end-to-end tests (C + Python)
#   make docker-test  the same tests in the Linux build environment
#   make lint         ruff + black (Python)
#   make deploy TV=root@<tv-ip>   binary (and config.toml if needed) to the TV

VERSION := $(shell git describe --always --dirty 2>/dev/null || echo dev)
CC      ?= cc
CFLAGS  ?= -O2 -std=c11 -D_DEFAULT_SOURCE -D_POSIX_C_SOURCE=200809L -Wall -Wextra
CFLAGS  += -Iagent -Ithird_party -DAMB_VERSION=\"$(VERSION)\"
SRC     := agent/config.c agent/log.c agent/image.c agent/zones.c agent/output.c agent/capture.c \
           agent/ctl.c agent/sender.c agent/httpctl.c agent/share.c
BUILD   := build
PYTHON  ?= python3

CROSS   ?= arm-linux-gnueabi-
ARMFLAGS = -static -march=armv7-a -mfloat-abi=soft

.PHONY: all host arm arm-native test test-c test-py e2e docker-test lint deploy clean

all: host

$(BUILD):
	mkdir -p $(BUILD)

host: $(BUILD)/ambilight-agent-host

$(BUILD)/ambilight-agent-host: $(SRC) agent/main.c agent/*.h | $(BUILD)
	$(CC) $(CFLAGS) -DHOST -o $@ $(SRC) agent/main.c -lm -lpthread

$(BUILD)/test_%: tests/test_%.c $(SRC) agent/*.h tests/testlib.h | $(BUILD)
	$(CC) $(CFLAGS) -DHOST -Itests -o $@ $< $(SRC) -lm -lpthread

arm:
	./scripts/build-arm.sh

# Runs in the build container (see docker/Dockerfile).
arm-native: | $(BUILD)
	$(CROSS)gcc $(CFLAGS) $(ARMFLAGS) -o $(BUILD)/ambilight-agent $(SRC) agent/main.c -lm -lpthread
	$(CROSS)strip $(BUILD)/ambilight-agent
	@file $(BUILD)/ambilight-agent 2>/dev/null || ls -l $(BUILD)/ambilight-agent

docker-test:
	docker build -q -t ambilight-build docker >/dev/null
	docker run --rm -v "$(CURDIR)":/src ambilight-build sh -c 'make clean test'

lint:
	ruff check tools tests
	black --check tools tests

deploy:
	@test -n "$(TV)" || { echo "usage: make deploy TV=root@<tv-ip>"; exit 2; }
	TV=$(TV) ./scripts/deploy.sh

test: test-c test-py e2e

test-c: $(BUILD)/test_zones $(BUILD)/test_ddp $(BUILD)/test_config $(BUILD)/test_integration
	$(BUILD)/test_zones
	$(BUILD)/test_ddp
	$(BUILD)/test_config
	$(BUILD)/test_integration

test-py:
	$(PYTHON) -m unittest discover -s tests -p 'test_*.py' -v

e2e: host
	./tests/e2e.sh

clean:
	rm -rf $(BUILD)
