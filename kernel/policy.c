// Hooks de las politicas del proyecto CMP4003.

#include "types.h"
#include "param.h"
#include "memlayout.h"
#include "riscv.h"
#include "spinlock.h"
#include "proc.h"
#include "defs.h"
#include "policy.h"

#if SCHED_POLICY == SCHED_STRIDE
#define STRIDE_CONSTANTE 1000000ULL

// Orden de locks: p->lock -> nivel_lock.
// Nunca se toma un p->lock mientras se sostiene nivel_lock.
// nivel_lock siempre se libera antes de swtch.
static struct spinlock nivel_lock;
static uint64 nivel_stride;
#endif

void
policy_init(void)
{
#if SCHED_POLICY == SCHED_STRIDE
  initlock(&nivel_lock, "stride_nivel");
  nivel_stride = 0;
#endif
}

// El proceso ya es RUNNABLE y su lock esta tomado.
void
policy_ready(struct proc *p, int reason)
{
#if SCHED_POLICY == SCHED_STRIDE
  if (reason == READY_NEW || reason == READY_WAKE) {
    acquire(&nivel_lock);

    if (reason == READY_NEW) {
      // Reinicia tambien el estado de una entrada reutilizada.
      p->stride_pass = nivel_stride;
      p->stride_resto = 0;
    } else if (p->stride_pass < nivel_stride) {
      // Dormir no acumula credito ilimitado.
      p->stride_pass = nivel_stride;
    }

    release(&nivel_lock);
  }
#endif
}

// El proceso ya es RUNNING y su lock esta tomado.
void
policy_dispatch(struct proc *p)
{
#if SCHED_POLICY == SCHED_STRIDE
  acquire(&nivel_lock);

  // Mantener una referencia que no retrocede entre CPUs.
  if (p->stride_pass > nivel_stride)
    nivel_stride = p->stride_pass;

  release(&nivel_lock);
#endif
}

// Cobra un turno completo o su duracion proporcional.
void
policy_stop(struct proc *p, uint64 used_us, int why)
{
#if SCHED_POLICY == SCHED_STRIDE
  uint64 salto = STRIDE_CONSTANTE / p->weight;

#if SCHED_IMPROVED
  // Un tick de referencia equivale a 100000 microsegundos.
  // El resto conserva las fracciones entre turnos.
  uint64 numerador = salto * used_us + p->stride_resto;

  p->stride_pass += numerador / 100000ULL;
  p->stride_resto = numerador % 100000ULL;
#else
  p->stride_pass += salto;
#endif

#endif
}

// Stride original entrega la CPU en cada tick.
int
policy_tick(struct proc *p)
{
  return 1;
}

void
policy_weight(struct proc *p, int old_weight)
{
  // Se conserva pass. El siguiente cobro usa p->weight,
  // que ya contiene el nuevo peso.
}