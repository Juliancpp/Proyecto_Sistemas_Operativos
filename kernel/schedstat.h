struct schedstat {
  int pid;
  int weight;
  uint64 run_ticks;
  uint64 dispatches;
  // Measurement for schedlab, in microseconds.
  uint64 cpu_us;            // CPU time, including the current turn
  uint64 wake_count;        // Dispatches that followed a wakeup
  uint64 wake_wait_us;      // Total wait after wakeups
  uint64 wake_wait_max_us;  // Longest wait after a wakeup
  uint64 ready_wait_max_us; // Longest wait in RUNNABLE
  uint64 now_us;            // Current time
};
