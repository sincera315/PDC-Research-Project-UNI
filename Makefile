# Layer 0: sequential CSR baseline + Correctness Gate.  g++ -std=c++17 -O3, no OpenMP here.
CXX      ?= g++
CXXFLAGS := -std=c++17 -O3 -march=native -Wall -Wextra -Iinclude
# GCC flags; for clang use: -fno-vectorize -fno-slp-vectorize
SCALAR   := -fno-tree-vectorize -fno-tree-slp-vectorize
BUILD    := build

COMMON_OBJS := $(BUILD)/graph_io.o $(BUILD)/seq_baseline.o $(BUILD)/correctness_gate.o

all: seq_baseline selftest_seq test_layer1

$(BUILD)/seq_baseline.o: src/seq_baseline.cpp include/graph_api.h | $(BUILD)
	$(CXX) $(CXXFLAGS) $(SCALAR) -c $< -o $@
$(BUILD)/%.o: src/%.cpp include/graph_api.h | $(BUILD)
	$(CXX) $(CXXFLAGS) -c $< -o $@
$(BUILD)/main_seq.o: src/main_seq.cpp include/graph_api.h | $(BUILD)
	$(CXX) $(CXXFLAGS) -c $< -o $@
$(BUILD)/selftest_seq.o: tests/selftest_seq.cpp include/graph_api.h | $(BUILD)
	$(CXX) $(CXXFLAGS) -c $< -o $@

seq_baseline: $(COMMON_OBJS) $(BUILD)/main_seq.o
	$(CXX) $^ -o $@
selftest_seq: $(COMMON_OBJS) $(BUILD)/selftest_seq.o
	$(CXX) $^ -o $@

# Layer 1 (OpenMP) objects only: -fopenmp is NOT applied to the sequential baseline.
OMPFLAGS := -fopenmp
$(BUILD)/layer1_omp.o: src/layer1_omp.cpp include/layer1_omp.h include/graph_api.h | $(BUILD)
	$(CXX) $(CXXFLAGS) $(OMPFLAGS) -c $< -o $@
$(BUILD)/test_layer1.o: tests/test_layer1.cpp include/layer1_omp.h include/graph_api.h | $(BUILD)
	$(CXX) $(CXXFLAGS) $(OMPFLAGS) -c $< -o $@
test_layer1: $(COMMON_OBJS) $(BUILD)/layer1_omp.o $(BUILD)/test_layer1.o
	$(CXX) $(OMPFLAGS) $^ -o $@

test: selftest_seq test_layer1
	./selftest_seq
	./test_layer1 --graph grid:100:100 --trials 1
	./test_layer1 --graph rmat:13:8 --trials 1
$(BUILD):
	mkdir -p $(BUILD)
clean:
	rm -rf $(BUILD) seq_baseline selftest_seq test_layer1
.PHONY: all test clean
