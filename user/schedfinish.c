#include "kernel/types.h"
#include "kernel/stat.h"
#include "kernel/schedstat.h"
#include "user/user.h"

struct finish_result {
  struct schedstat stat;
  uint release_tick;
  uint start_tick;
  uint end_tick;
  uint64 work_units;
};

static void
worker(int writefd, int weight, int work_units, uint release_tick)
{
  struct finish_result r;

  if (setweight(weight) < 0)
    exit(2);
  r.release_tick = release_tick;
  r.start_tick = uptime();
  r.work_units = 0;
  while (r.work_units < (uint64)work_units) {
    for (volatile int i = 0; i < 5000; i++)
      ;
    r.work_units++;
  }
  r.end_tick = uptime();
  if (getschedstat(&r.stat) < 0 || write(writefd, &r, sizeof(r)) != sizeof(r))
    exit(3);
  exit(0);
}

int
main(int argc, char **argv)
{
  if (argc != 5) {
    printf("usage: schedfinish work_units w1 w2 w3\n");
    exit(1);
  }
  int work_units = atoi(argv[1]);
  int weights[3] = {atoi(argv[2]), atoi(argv[3]), atoi(argv[4])};
  if (work_units < 1000)
    exit(1);

  int fds[2];
  if (pipe(fds) < 0)
    exit(1);
  uint release_tick = uptime();
  for (int i = 0; i < 3; i++) {
    int pid = fork();
    if (pid < 0)
      exit(1);
    if (pid == 0) {
      close(fds[0]);
      worker(fds[1], weights[i], work_units, release_tick);
    }
  }
  close(fds[1]);

  for (int i = 0; i < 3; i++) {
    struct finish_result r;
    if (read(fds[0], &r, sizeof(r)) != sizeof(r)) {
      printf("SCHEDFINISH FAIL result\n");
      exit(1);
    }
    printf("SCHEDFINISH pid=%d weight=%d release_latency=%d completion_latency=%d run_ticks=%ld dispatches=%ld work_units=%ld\n",
           r.stat.pid, r.stat.weight, r.start_tick - r.release_tick,
           r.end_tick - r.release_tick, r.stat.run_ticks,
           r.stat.dispatches, r.work_units);
  }
  close(fds[0]);
  int status;
  for (int i = 0; i < 3; i++) {
    wait(&status);
    if (status != 0)
      exit(1);
  }
  printf("SCHEDFINISH PASS work_units=%d\n", work_units);
  exit(0);
}
