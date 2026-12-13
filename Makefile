# Dog Agent ESP-32 — host build (tests + sim). Firmware: scripts/build_firmware.sh
CXX      ?= g++
KENNEL   := firmware/dog_agent_esp32/kennel
CXXFLAGS := -std=c++11 -O2 -Wall -Wextra -Werror -I$(KENNEL)
LDFLAGS  ?=

KENNEL_SRC := $(KENNEL)/kennel_core.cpp $(KENNEL)/selftest.cpp

bin:
	mkdir -p bin

.PHONY: test sim clean

test: bin/kennel_tests
	./bin/kennel_tests

bin/kennel_tests: tests/test_main.cpp $(KENNEL_SRC) | bin
	$(CXX) $(CXXFLAGS) tests/test_main.cpp $(KENNEL_SRC) -o $@ $(LDFLAGS)

sim: bin/dog_sim
	./bin/dog_sim

bin/dog_sim: sim/main.cpp $(KENNEL_SRC) | bin
	$(CXX) $(CXXFLAGS) sim/main.cpp $(KENNEL_SRC) -o $@ $(LDFLAGS)

clean:
	rm -rf bin
