CC=gcc
AR=ar
CFLAGS=-std=c11 -Wall -Wextra -O2 -g -D_GNU_SOURCE -Iinclude
BUILD_DIR=build
LIB=libuthread.a
SRC=src/uthread.c src/scheduler.c src/sync.c
OBJ=$(SRC:src/%.c=$(BUILD_DIR)/%.o)
TEST_SRC=tests/test_coop_vs_preempt.c tests/test_quantum_impact.c tests/test_mutex_contention.c tests/test_workload.c
TEST_BIN=$(TEST_SRC:tests/%.c=$(BUILD_DIR)/%)

all: $(LIB) $(TEST_BIN)

$(BUILD_DIR):
	mkdir -p $(BUILD_DIR)

$(BUILD_DIR)/%.o: src/%.c | $(BUILD_DIR)
	$(CC) $(CFLAGS) -c $< -o $@

$(LIB): $(OBJ)
	$(AR) rcs $@ $^

$(BUILD_DIR)/%: tests/%.c $(LIB) | $(BUILD_DIR)
	$(CC) $(CFLAGS) $< $(LIB) -o $@

test: all
	./$(BUILD_DIR)/test_coop_vs_preempt
	./$(BUILD_DIR)/test_quantum_impact
	./$(BUILD_DIR)/test_mutex_contention
	./$(BUILD_DIR)/test_workload

clean:
	rm -rf $(BUILD_DIR) $(LIB)

.PHONY: all test clean
