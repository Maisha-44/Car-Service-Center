# CSE325 Group 8 - Car Service Center
# Owner: Member 1
#
#   make        build ./service_center
#   make run    one default demo run (semaphore mode, verbose)
#   make test   every correct mode once; prints only the CHECK lines
#   make clean  remove binaries, object files and leftover IPC objects

CC      = gcc
CFLAGS  = -std=c11 -D_POSIX_C_SOURCE=200809L -Wall -Wextra -O0 -g -Iinclude
LDFLAGS = -pthread -lrt

TARGET  = service_center
SRCS    = src/main.c src/args.c src/ipc.c src/stats.c src/report.c src/monitor.c \
          src/generator.c src/customer.c src/mechanic.c \
          src/shop_nosync.c src/shop_sem.c src/shop_monitor.c
OBJS    = $(SRCS:.c=.o)
HEADERS = include/common.h include/monitor.h include/shop.h include/stats.h

.PHONY: all run test clean experiments

all: $(TARGET)

$(TARGET): $(OBJS)
	$(CC) $(CFLAGS) -o $@ $(OBJS) $(LDFLAGS)

src/%.o: src/%.c $(HEADERS)
	$(CC) $(CFLAGS) -c $< -o $@

run: $(TARGET)
	./$(TARGET) --mode=sem --customers=30 --verbose

# Correct modes only, default parameters. Prints only the CHECK lines.
# The program exits with status 1 if any CHECK fails, so make stops.
test: $(TARGET)
	@for opts in "--mode=sem" "--mode=monitor --fifo=1"; do \
	    ./$(TARGET) $$opts > .test_output.txt; status=$$?; \
	    grep '^CHECK' .test_output.txt; rm -f .test_output.txt; \
	    if [ $$status -ne 0 ]; then echo "make test: FAILED ($$opts)"; exit 1; fi; \
	done

experiments: $(TARGET)
	./scripts/run_experiments.sh

clean:
	rm -f $(TARGET) $(OBJS)
	rm -f /dev/shm/cse325_g8_*
