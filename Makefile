CXX := g++
CXXFLAGS := -std=c++20 -O2 -Wall -Wextra -Wpedantic

all: graph test_graph

graph: src/main.cpp src/graph.cpp src/graph.hpp
	$(CXX) $(CXXFLAGS) src/main.cpp src/graph.cpp -o graph

test_graph: tests/test_main.cpp src/graph.cpp src/graph.hpp
	$(CXX) $(CXXFLAGS) tests/test_main.cpp src/graph.cpp -o test_graph

test: all
	timeout 10 ./test_graph

clean:
	rm -f graph test_graph

.PHONY: all test clean
