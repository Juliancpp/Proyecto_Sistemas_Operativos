#include "kernel/types.h"
#include "kernel/stat.h"
#include "kernel/schedstat.h"
#include "user/user.h"

int
main(void)
{
  struct schedstat before, after;

  if (getschedstat(&before) < 0 || before.weight != 1) {
    printf("SCHEDCHECK FAIL default\n");
    exit(1);
  }
  if (setweight(0) != -1 || setweight(11) != -1) {
    printf("SCHEDCHECK FAIL bounds\n");
    exit(1);
  }
  if (getschedstat(&after) < 0 || after.weight != 1) {
    printf("SCHEDCHECK FAIL bounds-state\n");
    exit(1);
  }
  if (setweight(4) < 0 || getschedstat(&after) < 0 || after.weight != 4) {
    printf("SCHEDCHECK FAIL update\n");
    exit(1);
  }
  int pid = fork();
  if (pid < 0) {
    printf("SCHEDCHECK FAIL fork\n");
    exit(1);
  }
  if (pid == 0) {
    struct schedstat child;
    if (getschedstat(&child) < 0 || child.weight != 4) {
      printf("SCHEDCHECK FAIL inherit\n");
      exit(1);
    }
    printf("SCHEDCHECK CHILD pid=%d weight=%d\n", child.pid, child.weight);
    exit(0);
  }
  int status = -1;
  wait(&status);
  if (status != 0) {
    printf("SCHEDCHECK FAIL child\n");
    exit(1);
  }
  printf("SCHEDCHECK PASS default=1 bounds=reject update=4 inherit=4\n");
  exit(0);
}
