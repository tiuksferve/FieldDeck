# Testes da camada portátil no Linux: make -C tests/host test
CXX ?= g++
CXXFLAGS = -std=gnu++17 -O1 -g -Wall -Wextra -Wno-unused-parameter -I../../src -fsanitize=address,undefined
PROTO = ../../src/mesh/meshproto.cpp ../../src/app/config.cpp
SRC = $(PROTO) ../../src/mesh/router.cpp ../../src/app/automations.cpp ../../src/app/nodedb.cpp \
      ../../src/app/messages.cpp ../../src/app/metrics.cpp
PY ?= $(HOME)/.venvs/pio/bin/python

all: meshtool unit_tests

meshtool: meshtool.cpp $(PROTO) $(wildcard ../../src/*/*.h)
	$(CXX) $(CXXFLAGS) -o $@ meshtool.cpp $(PROTO) -lmbedcrypto

unit_tests: unit_tests.cpp $(SRC) $(wildcard ../../src/*/*.h)
	$(CXX) $(CXXFLAGS) -o $@ unit_tests.cpp $(SRC) -lmbedcrypto

test: all
	ASAN_OPTIONS=detect_leaks=0 ./unit_tests
	$(PY) -I test_interop.py

clean:
	rm -f meshtool unit_tests
