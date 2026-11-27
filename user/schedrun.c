#include "kernel/types.h"
#include "kernel/stat.h"
#include "user/user.h"

int
main(int argc, char **argv)
{
  if (argc < 2) {
    printf("usage: schedrun command [args...]\n");
    exit(1);
  }
  int pid = fork();
  if (pid < 0)
    exit(1);
  if (pid == 0) {
    exec(argv[1], &argv[1]);
    printf("SCHEDSTATUS FAIL exec=%s\n", argv[1]);
    exit(127);
  }
  int status = -1;
  if (wait(&status) != pid)
    exit(1);
  printf("SCHEDSTATUS command=%s exit_status=%d\n", argv[1], status);
  exit(status);
}
