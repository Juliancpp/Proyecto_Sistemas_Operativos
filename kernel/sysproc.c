#include "types.h"
#include "riscv.h"
#include "defs.h"
#include "param.h"
#include "memlayout.h"
#include "spinlock.h"
#include "proc.h"
#include "vm.h"
#include "schedstat.h"
#include "policy.h"

uint64
sys_exit(void)
{
  int n;
  argint(0, &n);
  kexit(n);
  return 0; // not reached
}

uint64
sys_getpid(void)
{
  return myproc()->pid;
}

uint64
sys_fork(void)
{
  return kfork();
}

uint64
sys_wait(void)
{
  uint64 p;
  argaddr(0, &p);
  return kwait(p);
}

uint64
sys_sbrk(void)
{
  uint64 addr;
  int t;
  int n;

  argint(0, &n);
  argint(1, &t);
  addr = myproc()->sz;

  if (t == SBRK_EAGER || n < 0) {
    if (growproc(n) < 0) {
      return -1;
    }
  } else {
    // Lazily allocate memory for this process: increase its memory
    // size but don't allocate memory. If the processes uses the
    // memory, vmfault() will allocate it.
    if (addr + n < addr)
      return -1;
    if (addr + n > TRAPFRAME)
      return -1;
    myproc()->sz += n;
  }
  return addr;
}

uint64
sys_pause(void)
{
  int n;
  uint ticks0;

  argint(0, &n);
  if (n < 0)
    n = 0;
  acquire(&tickslock);
  ticks0 = ticks;
  // Wake once when the pause ends, not at every tick (see wakeup).
  myproc()->pause_until = ticks0 + n;
  while (ticks - ticks0 < n) {
    if (killed(myproc())) {
      release(&tickslock);
      return -1;
    }
    sleep(&ticks, &tickslock);
  }
  release(&tickslock);
  return 0;
}

uint64
sys_kill(void)
{
  int pid;

  argint(0, &pid);
  return kkill(pid);
}

// return how many clock tick interrupts have occurred
// since start.
uint64
sys_uptime(void)
{
  uint xticks;

  acquire(&tickslock);
  xticks = ticks;
  release(&tickslock);
  return xticks;
}

uint64
sys_setweight(void)
{
  int weight;
  struct proc *p = myproc();

  argint(0, &weight);
  if (weight < 1 || weight > 10)
    return -1;
  acquire(&p->lock);
  int old = p->weight;
  p->weight = weight;
  policy_weight(p, old);
  release(&p->lock);
  return 0;
}

uint64
sys_getschedstat(void)
{
  uint64 addr;
  struct schedstat stat;
  struct proc *p = myproc();

  argaddr(0, &addr);
  acquire(&p->lock);
  stat.pid = p->pid;
  stat.weight = p->weight;
  stat.run_ticks = p->run_ticks;
  stat.dispatches = p->dispatches;
  stat.now_us = SCHED_NOW_US();
  stat.cpu_us = p->cpu_us + (stat.now_us - p->run_start);
  stat.wake_count = p->wake_count;
  stat.wake_wait_us = p->wake_wait_us;
  stat.wake_wait_max_us = p->wake_wait_max_us;
  stat.ready_wait_max_us = p->ready_wait_max_us;
  release(&p->lock);
  if (copyout(p->pagetable, addr, (char *)&stat, sizeof(stat)) < 0)
    return -1;
  return 0;
}
