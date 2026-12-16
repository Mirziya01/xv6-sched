// MLFQ scheduling policy (see mlfq.c).
//
// Rules, as implemented:
//  1. A RUNNABLE process in a higher queue (smaller level) always runs
//     before one in a lower queue. A running process is preempted at the
//     next timer tick if a higher-priority process is waiting.
//  2. Within a queue, processes run round robin (ordered by last_run).
//  3. New processes start at level 0.
//  4. A process that uses up its time allotment at a level (total ticks
//     spent there, not per slice) moves down one level.
//  5. Every boost interval ticks all processes return to level 0, so
//     CPU-bound processes cannot starve. An interval of 0 disables it.
//
// The number of levels, the allotments and the boost interval can be changed
// at run time with schedctl() so that experiments can sweep them.

#define MLFQ_MAXLEVELS 5

// Defaults; BOOST=0 on the make command line starts with the boost disabled.
#define MLFQ_NLEVELS 3
#ifndef MLFQ_BOOST
#define MLFQ_BOOST 1
#endif
#ifndef MLFQ_BOOST_INTERVAL
#define MLFQ_BOOST_INTERVAL 20 // ticks between boosts
#endif
