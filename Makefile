# Top-level convenience wrapper for the thread-pool implementation.
.PHONY: all clean correctness test help

all clean correctness test help:
	$(MAKE) -C thread_pool $@
