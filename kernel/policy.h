// Scheduler policy interface for the CMP4003 Proyecto.
//
// SCHED_POLICY selects the policy at build time (make POLICY=...):
//   0 rr, 1 lottery, 2 stride, 3 mlfq.
// SCHED_IMPROVED is 1 when the build uses your improvement (make IMPROVED=1).

#define SCHED_RR      0
#define SCHED_LOTTERY 1
#define SCHED_STRIDE  2
#define SCHED_MLFQ    3

#ifndef SCHED_POLICY
#define SCHED_POLICY SCHED_RR
#endif
#ifndef SCHED_IMPROVED
#define SCHED_IMPROVED 0
#endif

// Why a process became RUNNABLE.
#define READY_NEW     1   // userinit or fork
#define READY_PREEMPT 2   // it left the CPU at a timer tick (yield)
#define READY_WAKE    3   // wakeup or kill ended a sleep

// Why a process left the CPU.
#define STOP_YIELD 1      // timer tick: it is RUNNABLE again
#define STOP_SLEEP 2      // it called sleep
#define STOP_EXIT  3      // it exited

struct proc;

// Hooks. kernel/policy.c defines them; the starter versions do nothing.
// policy_ready, policy_dispatch, policy_stop and policy_weight run with
// p->lock held.
// policy_tick runs at each timer tick with no lock held.
void policy_init(void);
void policy_ready(struct proc *p, int reason);
void policy_dispatch(struct proc *p);
void policy_stop(struct proc *p, uint64 used_us, int why);
int  policy_tick(struct proc *p);
void policy_weight(struct proc *p, int old_weight);

// Solo se usa por el selector Lottery mientras p->lock esta tomado.
uint64 policy_lottery_tickets(struct proc *p, uint64 now);
uint64 policy_lottery_below(uint64 bound);

// Microseconds from the RISC-V time counter (10 MHz in QEMU).
#define SCHED_NOW_US() (r_time() / 10)
