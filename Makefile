CXX ?= g++
CPPFLAGS += -Iinclude
CXXFLAGS ?= -std=c++17 -O2 -g -Wall -Wextra -Wpedantic
LDLIBS += -pthread
HEADERS = include/sec/sec_stack.hpp include/sec/epoch_domain.hpp
.PHONY: all test example benchmark clean asan tsan
all: build/example build/test_sec build/benchmark
build:
	mkdir -p build
build/test_sec: tests/test_sec.cpp $(HEADERS) | build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $< -o $@ $(LDLIBS)
build/example: examples/basic.cpp $(HEADERS) | build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $< -o $@ $(LDLIBS)
build/benchmark: benchmarks/benchmark.cpp $(HEADERS) | build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $< -o $@ $(LDLIBS)
test: build/test_sec
	./build/test_sec
example: build/example
	./build/example
benchmark: build/benchmark
asan: | build
	$(CXX) $(CPPFLAGS) -std=c++17 -O1 -g -Wall -Wextra -fsanitize=address,undefined -fno-omit-frame-pointer tests/test_sec.cpp -o build/test_asan $(LDLIBS)
	./build/test_asan
tsan: | build
	$(CXX) $(CPPFLAGS) -std=c++17 -O1 -g -Wall -Wextra -fsanitize=thread tests/test_sec.cpp -o build/test_tsan $(LDLIBS)
	./build/test_tsan
clean:
	rm -rf build
