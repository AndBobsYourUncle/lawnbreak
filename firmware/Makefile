# rbmod: the Rain Bird module.
#   make            build rbmod for Linux (run this on the Pi)
#   make test       host tests against the simulated controller (any machine)
.DEFAULT_GOAL := all
CXX ?= g++
CXXFLAGS ?= -std=c++17 -O2 -Wall -Wextra -pthread
CORE := core/proto.cpp core/manchester.cpp core/objects.cpp core/controller.cpp core/api.cpp core/auth.cpp core/crypto.cpp core/tunnel.cpp core/weather.cpp core/smart.cpp core/api_smart.cpp core/limits.cpp core/feeding.cpp core/api_feeding.cpp core/mowing.cpp core/api_mowing.cpp core/api_valves.cpp core/alerts.cpp core/mqtt.cpp core/api_mqtt.cpp core/api_calendar.cpp core/api_web.cpp core/api_clock.cpp core/api_dry.cpp core/tz_table.cpp core/seal.cpp core/api_wifi.cpp core/debug.cpp core/api_debug.cpp core/esphome.cpp core/api_esphome.cpp core/api_release.cpp core/api_backup.cpp core/ble_setup.cpp
CC ?= cc
UECC := build/uECC.o

# micro-ecc v1.1 (BSD-2), P-256 signature checks; see third_party/micro-ecc/VERSION.txt
$(UECC): third_party/micro-ecc/uECC.c
	@mkdir -p build
	$(CC) -O2 -c -o $@ $<
NET := net/http_server.cpp net/relay_client.cpp net/https_get.cpp net/mqtt_client.cpp net/esphome_server.cpp
LINUX := platform/linux/link_linux.cpp platform/linux/main.cpp

all: build/rbmod

build/web_page.cpp: web/index.html
	@mkdir -p build
	printf 'extern const char* kWebPage;\nconst char* kWebPage = R"RBWEB(' > $@
	cat $< >> $@
	printf ')RBWEB";\n' >> $@

build/rbmod: $(CORE) $(NET) net/tls_openssl.cpp $(LINUX) build/web_page.cpp $(UECC) core/*.hpp net/*.hpp platform/linux/*.hpp
	$(CXX) $(CXXFLAGS) -o $@ $(CORE) $(NET) net/tls_openssl.cpp $(LINUX) build/web_page.cpp $(UECC) -lssl -lcrypto

build/test_core: $(CORE) $(UECC) test/test_core.cpp test/compat.hpp test/sim_link.hpp core/*.hpp
	@mkdir -p build
	$(CXX) $(CXXFLAGS) -o $@ $(CORE) test/test_core.cpp $(UECC)

# the module against the simulated controller, for testing the server and clients without a Pi
build/rbmod-sim: $(CORE) $(NET) net/tls_none.cpp $(UECC) test/sim_server.cpp test/sim_link.hpp build/web_page.cpp core/*.hpp net/*.hpp
	$(CXX) $(CXXFLAGS) -o $@ $(CORE) $(NET) net/tls_none.cpp test/sim_server.cpp build/web_page.cpp $(UECC)

build/seal_check: core/seal.cpp core/crypto.cpp core/auth.cpp test/seal_check.cpp $(UECC) core/*.hpp
	@mkdir -p build
	$(CXX) $(CXXFLAGS) -o $@ core/seal.cpp core/crypto.cpp core/auth.cpp test/seal_check.cpp $(UECC)

# the page's sealing (web/seal.js) against the module's (core/seal.cpp); needs node
test-seal: build/seal_check
	node test/seal_test.mjs

# the ESPHome API against Home Assistant's own client library; needs aioesphomeapi (pip install aioesphomeapi)
test-esphome: build/rbmod-sim
	python3 test/esphome_test.py

sim: build/rbmod-sim

test: build/test_core
	./build/test_core

clean:
	rm -rf build

.PHONY: all test test-seal test-esphome sim clean
