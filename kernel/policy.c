// Scheduler policy hooks for the CMP4003 Proyecto.
//
// The starter versions keep xv6's behaviour: every policy acts like rr.
// Write your policies here and in the selection loop of scheduler()
// (kernel/proc.c). Use #if SCHED_POLICY == ... and SCHED_IMPROVED.

#include "types.h"
#include "param.h"
#include "memlayout.h"
#include "riscv.h"
#include "spinlock.h"
#include "proc.h"
#include "defs.h"
#include "policy.h"

// Called once from procinit, before any process exists.
void
policy_init(void)
{
}

// p has just become RUNNABLE. p->lock is held.
void
policy_ready(struct proc *p, int reason)
{
}

// The scheduler has chosen p and set it RUNNING. p->lock is held.
void
policy_dispatch(struct proc *p)
{
}

// p has just left the CPU after used_us microseconds in this turn.
// p->lock is held and p->state is already RUNNABLE, SLEEPING or ZOMBIE.
void
policy_stop(struct proc *p, uint64 used_us, int why)
{
}

// Timer tick while p runs. No lock is held. Return 1 to make p yield
// the CPU now, 0 to let it keep running until the next tick.
int
policy_tick(struct proc *p)
{
  return 1;
}

// setweight changed p->weight from old_weight. p->lock is held.
void
policy_weight(struct proc *p, int old_weight)
{
}
