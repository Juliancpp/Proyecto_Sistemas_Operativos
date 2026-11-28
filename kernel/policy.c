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

#if SCHED_POLICY == SCHED_LOTTERY
// xorshift64* tiene un estado por CPU; scheduler() lo usa con interrupciones
// deshabilitadas, de modo que ninguna otra CPU puede tocar ese estado.
static uint64
lottery_random(void)
{
  struct cpu *c = mycpu();
  uint64 x = c->lottery_rng;

  if (x == 0) {
    // Semilla no nula distinta por CPU; no se requiere aleatoriedad criptografica.
    x = 0x9e3779b97f4a7c15ULL ^ ((uint64)(cpuid() + 1) * 0xbf58476d1ce4e5b9ULL);
  }
  x ^= x >> 12;
  x ^= x << 25;
  x ^= x >> 27;
  c->lottery_rng = x;
  return x * 0x2545f4914f6cdd1dULL;
}

// Uniforme en [0, bound), sin el sesgo de usar directamente modulo.
uint64
policy_lottery_below(uint64 bound)
{
  uint64 r;
  uint64 threshold = (0ULL - bound) % bound;

  do {
    r = lottery_random();
  } while (r < threshold);
  return r % bound;
}

uint64
policy_lottery_tickets(struct proc *p, uint64 now)
{
  uint64 tickets = p->weight;

#if SCHED_IMPROVED
  // ready_since y now estan en microsegundos. Un sleep no acumula porque
  // sched_ready reinicia ready_since en cada nueva entrada a RUNNABLE.
  uint64 wait = now >= p->ready_since ? now - p->ready_since : 0;
  uint64 bonus = wait / 200000ULL;
  if (bonus > 10)
    bonus = 10;
  tickets += bonus;
#endif
  return tickets;
}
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
