#include "kernel/types.h"
#include "kernel/stat.h"
#include "user/user.h"

static void
burn_until(uint end)
{
  while ((int)(end - uptime()) > 0) {
    for (volatile int i = 0; i < 5000; i++)
      ;
  }
}

int
main(void)
{
  int ready[2];
  if (pipe(ready) < 0)
    exit(1);

  uint start = uptime();
  for (int i = 0; i < 3; i++) {
    int pid = fork();
    if (pid < 0)
      exit(1);
    if (pid == 0) {
      close(ready[0]);
      if (setweight(i == 0 ? 2 : (i == 1 ? 1 : 4)) < 0)
        exit(2);
      if (i == 0) {
        pause(5);
        char resumed = 'R';
        if (write(ready[1], &resumed, 1) != 1)
          exit(3);
      }
      burn_until(start + 12);
      close(ready[1]);
      exit(10 + i);
    }
  }

  close(ready[1]);
  char resumed = 0;
  if (read(ready[0], &resumed, 1) != 1 || resumed != 'R') {
    printf("SCHEDSTATE FAIL sleep-resume\n");
    exit(1);
  }
  close(ready[0]);
  if ((int)(uptime() - start) < 5) {
    printf("SCHEDSTATE FAIL sleep-duration\n");
    exit(1);
  }

  int seen = 0;
  for (int i = 0; i < 3; i++) {
    int status = -1;
    if (wait(&status) < 0 || status < 10 || status > 12) {
      printf("SCHEDSTATE FAIL exit-status\n");
      exit(1);
    }
    int bit = 1 << (status - 10);
    if (seen & bit) {
      printf("SCHEDSTATE FAIL duplicate-exit\n");
      exit(1);
    }
    seen |= bit;
  }
  if (seen != 7) {
    printf("SCHEDSTATE FAIL missing-exit\n");
    exit(1);
  }

  printf("SCHEDSTATE PASS sleep_resumed=1 exits=3\n");
  exit(0);
}
