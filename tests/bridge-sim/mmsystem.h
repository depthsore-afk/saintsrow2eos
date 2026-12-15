/* Simulation only. Count changes to timer resolution and assert balanced cleanup. */
#define TIMERR_NOERROR 0
#define timeBeginPeriod(x) (++up_count, 0)
#define timeEndPeriod(x) (++down_count)
