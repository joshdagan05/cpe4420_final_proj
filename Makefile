# Top-level convenience wrapper for the thread-pool implementation.
.PHONY: all clean correctness help

all clean correctness help:
	$(MAKE) -C thread_pool $@
