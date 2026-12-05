# Layer 0: sequential CSR baseline + Correctness Gate.  g++ -std=c++17 -O3, no OpenMP, no AVX2.
CXX      ?= g++
CXXFLAGS := -std=c++17 -O3 -Wall -Wextra -Iinclude
# GCC flags; for clang use: -fno-vectorize -fno-slp-vectorize
SCALAR   := -fno-tree-vectorize -fno-tree-slp-vectorize
BUILD    := build

COMMON_OBJS := $(BUILD)/graph_io.o $(BUILD)/seq_baseline.o $(BUILD)/correctness_gate.o

all: seq_baseline selftest_seq test_layer1 test_layer2 test_layer2_gate test_router test_reorder

$(BUILD)/seq_baseline.o: src/seq_baseline.cpp include/graph_api.h | $(BUILD)
	$(CXX) $(CXXFLAGS) $(SCALAR) -c $< -o $@
$(BUILD)/%.o: src/%.cpp include/graph_api.h | $(BUILD)
	$(CXX) $(CXXFLAGS) -c $< -o $@
$(BUILD)/reorder.o: src/reorder.cpp include/reorder.h include/graph_api.h | $(BUILD)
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

test_router: tests/test_router.cpp include/adaptive_selector.h
	$(CXX) $(CXXFLAGS) $< -o $@

$(BUILD)/test_reorder.o: tests/test_reorder.cpp include/reorder.h include/graph_api.h | $(BUILD)
	$(CXX) $(CXXFLAGS) -c $< -o $@
test_reorder: $(COMMON_OBJS) $(BUILD)/reorder.o $(BUILD)/test_reorder.o
	$(CXX) $^ -o $@

include Makefile.layer3

test: selftest_seq test_layer1 test_layer2 test_layer2_gate test_router test_reorder
	./selftest_seq
	./test_router
	./test_reorder
	python3 tests/test_router_v3.py
	./test_layer1 --graph grid:100:100 --trials 1
	./test_layer1 --graph rmat:13:8 --trials 1
	./test_layer2 --graph grid:100:100 --threads 1,2,4,8,12 --trials 1
	./test_layer2_gate --graph grid:100:100 --trials 1
	./test_layer2_gate --graph rmat:13:8 --trials 1

$(BUILD):
	mkdir -p $(BUILD)
clean:
	rm -rf $(BUILD) obj seq_baseline selftest_seq test_layer1 test_layer2 test_layer2_gate test_router test_reorder bench_suite membw
.PHONY: all test clean l2test l3test
