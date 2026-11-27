// schedlab: run one scenario file and print one CSV row per process.
//
//   schedlab <scenario.sc> [run]
//
// The scenario format is the same one schedsim.py reads:
//   duration <ticks>
//   cpu  w=<weight>                           CPU-bound until the end
//   io   w=<weight> burst=<ms> sleep=<ticks>  run burst ms, then sleep
//   job  w=<weight> work=<ms> at=<tick>       arrive at a tick, run work ms, exit
//   setw at=<tick> proc=<index> w=<weight>    change one process's weight
//
// Each row starts with "SCHEDLAB," and has the fields of schedsim.FIELDS.
// The run ends with "SCHEDLAB DONE". run_lab.py collects the rows.

#include "kernel/types.h"
#include "kernel/stat.h"
#include "kernel/fcntl.h"
#include "kernel/schedstat.h"
#include "user/user.h"

#ifndef SCHED_CONFIG
#define SCHED_CONFIG "rr"
#endif

#define MAXP 10  // NOFILE limits the result pipes
#define MAXE 16
#define TICK_US 100000

enum { CPU = 1, IO, JOB };

struct spec {
  int kind, weight, burst_ms, sleep_ticks, work_ms, at;
};

struct event {
  int at, proc, weight;
};

struct go {
  uint start_tick;
  uint64 start_us;
};

struct result {
  int idx, weight;
  uint64 avg_weight_milli;   // time-weighted weight × 1000
  uint64 work_us, arrive_us, exit_us;
  struct schedstat stat;
};

static struct spec specs[MAXP];
static struct event events[MAXE];
static int nprocs, nevents, duration = -1;

static int
getval(char *line, char *key)
{
  int n = strlen(key);
  for (char *s = line; *s; s++) {
    if ((s == line || s[-1] == ' ' || s[-1] == '\t') && memcmp(s, key, n) == 0 &&
        s[n] == '=')
      return atoi(s + n + 1);
  }
  return -1;
}

static int
starts(char *line, char *word)
{
  int n = strlen(word);
  return memcmp(line, word, n) == 0 && (line[n] == ' ' || line[n] == '\t' || line[n] == 0);
}

static void
parse_line(char *line)
{
  char *hash = strchr(line, '#');
  if (hash)
    *hash = 0;
  while (*line == ' ' || *line == '\t')
    line++;
  if (*line == 0)
    return;
  if (starts(line, "duration")) {
    char *v = line + 8;
    while (*v == ' ' || *v == '\t')
      v++;
    duration = atoi(v);
    return;
  }
  if (starts(line, "setw")) {
    if (nevents == MAXE)
      goto bad;
    events[nevents++] = (struct event){getval(line, "at"), getval(line, "proc"),
                                       getval(line, "w")};
    return;
  }
  if (nprocs == MAXP)
    goto bad;
  struct spec *s = &specs[nprocs++];
  s->weight = getval(line, "w");
  if (starts(line, "cpu")) {
    s->kind = CPU;
  } else if (starts(line, "io")) {
    s->kind = IO;
    s->burst_ms = getval(line, "burst");
    s->sleep_ticks = getval(line, "sleep");
    if (s->burst_ms < 1 || s->sleep_ticks < 1)
      goto bad;
  } else if (starts(line, "job")) {
    s->kind = JOB;
    s->work_ms = getval(line, "work");
    s->at = getval(line, "at");
    if (s->at < 0)
      s->at = 0;
    if (s->work_ms < 1)
      goto bad;
  } else {
    goto bad;
  }
  if (s->weight < 1 || s->weight > 10)
    goto bad;
  return;
bad:
  fprintf(2, "schedlab: bad line: %s\n", line);
  exit(1);
}

static void
parse(char *path)
{
  static char buf[4096];
  int fd = open(path, O_RDONLY);
  if (fd < 0) {
    fprintf(2, "schedlab: cannot open %s\n", path);
    exit(1);
  }
  int n = read(fd, buf, sizeof(buf) - 1);
  close(fd);
  if (n <= 0 || n == sizeof(buf) - 1) {
    fprintf(2, "schedlab: empty or too long: %s\n", path);
    exit(1);
  }
  buf[n] = 0;
  char *line = buf;
  for (char *p = buf; ; p++) {
    if (*p == '\n' || *p == 0) {
      int last = *p == 0;
      *p = 0;
      parse_line(line);
      if (last)
        break;
      line = p + 1;
    }
  }
  if (duration < 1 || nprocs == 0) {
    fprintf(2, "schedlab: need duration and at least one process\n");
    exit(1);
  }
  for (int i = 0; i < nevents; i++) {
    if (events[i].proc < 0 || events[i].proc >= nprocs || events[i].at < 0 ||
        events[i].weight < 1 || events[i].weight > 10) {
      fprintf(2, "schedlab: bad setw\n");
      exit(1);
    }
  }
}

static uint64
now_us(void)
{
  struct schedstat s;
  getschedstat(&s);
  return s.now_us;
}

// Spin until this process has used ms more milliseconds of CPU time.
// It reads the kernel's exact CPU time, so no calibration is needed.
static void
spin(uint64 ms)
{
  struct schedstat s;
  getschedstat(&s);
  uint64 target = s.cpu_us + ms * 1000;
  do {
    for (volatile int i = 0; i < 2000; i++)
      ;
    getschedstat(&s);
  } while (s.cpu_us < target);
}

static void
worker(int idx, int gofd, int resfd)
{
  struct spec *s = &specs[idx];
  struct go go;
  struct result r;
  if (setweight(s->weight) < 0)
    exit(2);
  if (read(gofd, &go, sizeof(go)) != sizeof(go))
    exit(2);
  close(gofd);
  memset(&r, 0, sizeof(r));
  r.idx = idx;
  uint end_tick = go.start_tick + duration;
  int weight = s->weight, applied[MAXE] = {0};
  uint64 since = go.start_us, weighted = 0;

  if (s->kind == JOB) {
    int wait = (int)(go.start_tick + s->at - uptime());
    if (wait > 0)
      pause(wait);
    since = now_us();
  }
  r.arrive_us = since;

  for (;;) {
    for (int e = 0; e < nevents; e++) {
      if (events[e].proc == idx && !applied[e] &&
          (int)(uptime() - go.start_tick) >= events[e].at) {
        uint64 t = now_us();
        weighted += (uint64)weight * (t - since);
        since = t;
        weight = events[e].weight;
        setweight(weight);
        applied[e] = 1;
      }
    }
    if (s->kind == JOB) {
      spin(s->work_ms);
      r.work_us += (uint64)s->work_ms * 1000;
      break;
    }
    if ((int)(uptime() - end_tick) >= 0)
      break;
    if (s->kind == CPU) {
      spin(1);
      r.work_us += 1000;
    } else {
      spin(s->burst_ms);
      r.work_us += (uint64)s->burst_ms * 1000;
      pause(s->sleep_ticks);
    }
  }
  r.exit_us = now_us();
  weighted += (uint64)weight * (r.exit_us - since);
  r.weight = weight;
  uint64 life = r.exit_us - r.arrive_us;
  r.avg_weight_milli = life ? (weighted * 1000 + life / 2) / life : (uint64)weight * 1000;
  getschedstat(&r.stat);
  if (write(resfd, &r, sizeof(r)) != sizeof(r))
    exit(3);
  exit(0);
}

static void
ms(uint64 us)
{
  printf("%lu.%lu", us / 1000, (us % 1000) / 100);
}

static char *
basename(char *path)
{
  char *b = path;
  for (char *p = path; *p; p++)
    if (*p == '/')
      b = p + 1;
  return b;
}

int
main(int argc, char *argv[])
{
  if (argc < 2) {
    fprintf(2, "usage: schedlab <scenario.sc> [run]\n");
    exit(1);
  }
  int run = argc > 2 ? atoi(argv[2]) : 0;
  parse(argv[1]);
  printf("SCHEDLAB config=%s\n", SCHED_CONFIG);

  // One result pipe per worker, so results never interleave.
  int gop[2], resp[MAXP][2];
  if (pipe(gop) < 0)
    exit(1);
  for (int i = 0; i < nprocs; i++) {
    if (pipe(resp[i]) < 0)
      exit(1);
    int pid = fork();
    if (pid < 0)
      exit(1);
    if (pid == 0) {
      close(gop[1]);
      close(resp[i][0]);
      worker(i, gop[0], resp[i][1]);
    }
    close(resp[i][1]);
  }
  close(gop[0]);
  pause(1);
  struct go go = {uptime(), now_us()};
  for (int i = 0; i < nprocs; i++)
    write(gop[1], &go, sizeof(go));
  close(gop[1]);

  static struct result results[MAXP];
  for (int i = 0; i < nprocs; i++) {
    char *dst = (char *)&results[i];
    int got = 0;
    while (got < sizeof(results[i])) {
      int n = read(resp[i][0], dst + got, sizeof(results[i]) - got);
      if (n <= 0) {
        fprintf(2, "schedlab: worker %d sent no result\n", i);
        exit(4);
      }
      got += n;
    }
    close(resp[i][0]);
  }
  for (int i = 0; i < nprocs; i++)
    wait(0);

  char name[32];
  char *base = basename(argv[1]);
  int len = strlen(base);
  if (len >= sizeof(name))
    len = sizeof(name) - 1;
  memmove(name, base, len);
  name[len] = 0;
  char *dot = strchr(name, '.');
  if (dot)
    *dot = 0;
  static char *kinds[] = {"", "cpu", "io", "job"};
  for (int i = 0; i < nprocs; i++) {
    struct result *r = &results[i];
    struct schedstat *st = &r->stat;
    printf("SCHEDLAB,%s,%s,%d,%d,%s,%d,%lu.%lu,", SCHED_CONFIG, name, run, i,
           kinds[specs[i].kind], r->weight, r->avg_weight_milli / 1000,
           (r->avg_weight_milli % 1000) / 100);
    ms(st->cpu_us);
    printf(",%lu,%lu,%lu,", st->run_ticks, st->dispatches, st->wake_count);
    ms(st->wake_wait_us);
    printf(",");
    ms(st->wake_wait_max_us);
    printf(",");
    ms(st->ready_wait_max_us);
    printf(",");
    if (specs[i].kind == JOB)
      ms(r->exit_us - r->arrive_us);
    printf(",");
    ms(r->work_us);
    printf(",%d\n", duration * (TICK_US / 1000));
  }
  printf("SCHEDLAB DONE\n");
  exit(0);
}
