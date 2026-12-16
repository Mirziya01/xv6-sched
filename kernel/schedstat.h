// Scheduling overhead counters and the schedctl() operations.
// Times are in units of the RISC-V time counter (r_time()): 10 MHz in QEMU,
// so one unit is 100 ns of virtual time and one clock tick is 1,000,000 units.

struct schedstat {
  uint64 decisions;     // dispatches (scheduling decisions)
  uint64 decision_time; // time spent choosing, not running, a process
  uint64 tick_calls;    // timer ticks charged to a running process
  uint64 tick_time;     // time spent in per-tick policy work
  uint64 boosts;        // priority boosts
  uint64 boost_time;    // time spent boosting
  uint64 stats_time;    // time spent in the per-tick state accounting
  uint64 time_start;    // r_time() at the last reset
  uint64 time_now;      // r_time() when the snapshot was taken
};

// schedstat_add() categories
#define SS_DECISION 1
#define SS_TICK     2
#define SS_BOOST    3
#define SS_STATS    4

// schedctl() operations
#define SC_STAT_RESET     1 // zero the overhead counters
#define SC_SET_BOOST      2 // a = boost interval in ticks (0 = off)
#define SC_SET_LEVELS     3 // a = number of levels (1..5)
#define SC_SET_QUANTUM    4 // a = level, b = allotment in ticks
#define SC_GET_SCHED      5 // returns 1 for MLFQ, 2 for lottery, 0 for round robin
#define SC_RESET_DEFAULTS 6 // default levels, allotments and boost interval
#define SC_SET_TICKETS                                                         \
  7 // a = number of lottery tickets for the calling process
