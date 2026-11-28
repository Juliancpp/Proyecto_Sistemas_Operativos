#!/usr/bin/env python3
"""schedsim: simulador del scheduler de xv6 para el Proyecto de CMP4003.

Modelo (el mismo que usa schedlab en xv6):
  - Una CPU. El timer interrumpe cada TICK_MS = 100 ms, como xv6 en QEMU.
  - En cada tick: se despiertan los procesos cuyo sleep terminó, el proceso
    que corre recibe +1 en run_ticks y la política decide si deja la CPU.
  - Entre ticks, el proceso corre hasta el próximo tick, hasta terminar su
    ráfaga (io: llama a sleep) o hasta terminar su trabajo (job: exit).
  - Cada despacho cuesta SWITCH_MS de CPU que no es trabajo de nadie.

Escenario (archivo de texto, una línea por proceso o evento):
  duration <ticks>
  cpu  w=<peso>                         CPU-bound hasta el final
  io   w=<peso> burst=<ms> sleep=<ticks>  corre burst ms y duerme
  job  w=<peso> work=<ms> at=<tick>     llega en at, termina tras work ms
  setw at=<tick> proc=<índice> w=<peso> cambia el peso de un proceso

Uso:
  python3 schedsim.py <escenario> --policy rr --runs 5 > sim.csv
Las filas tienen el mismo formato que imprime schedlab en xv6, así que
summarize.py lee las dos cosas igual.

Para agregar una política, escribe una clase con los métodos de Policy y
regístrala en POLICIES.
"""
import argparse
import random
import sys

TICK_MS = 100.0
SWITCH_MS = 0.05


class Proc:
    def __init__(self, idx, kind, weight, burst=0.0, sleep=0, work=0.0, at=0):
        self.idx, self.kind, self.weight = idx, kind, weight
        self.burst, self.sleep_ticks, self.work, self.at = burst, sleep, work, at
        self.state = "UNUSED"
        self.cpu_ms = 0.0
        self.run_ticks = 0
        self.dispatches = 0
        self.wake_count = 0
        self.wake_wait_total = 0.0
        self.wake_wait_max = 0.0
        self.ready_wait_max = 0.0
        self.ready_since = 0.0
        self.ready_reason = "new"
        self.burst_left = burst
        self.wake_tick = 0
        self.done_ms = 0.0
        self.arrive_ms = at * TICK_MS
        self.exit_ms = None
        self.weight_time = 0.0       # suma de peso × tiempo, para el reparto pedido
        self.ext = {}                # estado privado de la política


class Policy:
    """Interfaz. Todos los métodos reciben el tiempo actual en ms.

    self.procs es la lista de todos los procesos (como proc[] en xv6).
    p.run_start es el momento en que p empezó su turno actual.
    p.ext es un dict libre para el estado de tu política."""
    name = "base"

    def __init__(self, rng):
        self.rng = rng

    def on_ready(self, p, reason, now):
        """p pasa a RUNNABLE. reason: 'new', 'wake' o 'preempt'."""

    def on_stop(self, p, used_ms, reason, now):
        """p deja la CPU tras usar used_ms. reason: 'tick', 'sleep' o 'exit'."""

    def on_tick(self, p, ready, now):
        """Tick del timer con p corriendo. True: p deja la CPU."""
        return True

    def on_weight(self, p, old, new, now):
        """p cambia de peso."""

    def pick(self, ready, now):
        """Elige un proceso de la lista ready (en orden de proc[])."""
        raise NotImplementedError


class RoundRobin(Policy):
    """xv6 original: recorre proc[] en orden desde el último elegido."""
    name = "rr"

    def __init__(self, rng):
        super().__init__(rng)
        self.cursor = -1

    def pick(self, ready, now):
        after = [p for p in ready if p.idx > self.cursor]
        chosen = after[0] if after else ready[0]
        self.cursor = chosen.idx
        return chosen


class Lottery(Policy):
    """Lottery: cada ticket del peso original participa en el sorteo."""
    name = "lottery"

    def tickets(self, p, now):
        return p.weight

    def pick(self, ready, now):
        total = sum(self.tickets(p, now) for p in ready)
        ganador = self.rng.randrange(total)
        for p in ready:
            ganador -= self.tickets(p, now)
            if ganador < 0:
                return p
        raise AssertionError("sorteo de lottery sin ganador")


class LotteryMejora(Lottery):
    """Lottery con hasta diez tickets temporales por espera en RUNNABLE."""
    name = "lottery+mejora"

    def tickets(self, p, now):
        bonus = min(10, int(max(0.0, now - p.ready_since) // 200.0))
        return p.weight + bonus


class Stride(Policy):
    """Stride original: cobra un salto completo por turno."""
    name = "stride"
    CONSTANTE = 1_000_000

    def __init__(self, rng):
        super().__init__(rng)
        self.nivel = 0

    def on_ready(self, p, reason, now):
        if "stride_pass" not in p.ext or reason == "new":
            # Un proceso nuevo empieza en el nivel actual.
            p.ext["stride_pass"] = self.nivel
        elif reason == "wake":
            # Dormir no permite acumular crédito ilimitado.
            # Si tenía un avance mayor, lo conserva.
            p.ext["stride_pass"] = max(
                p.ext["stride_pass"], self.nivel
            )

    def pick(self, ready, now):
        # En empates, elegir el índice menor hace reproducible
        # la decisión.
        elegido = min(
            ready,
            key=lambda p: (p.ext["stride_pass"], p.idx)
        )
        self.nivel = elegido.ext["stride_pass"]
        return elegido

    def on_stop(self, p, used_ms, reason, now):
        # La versión original cobra un turno completo,
        # aunque el proceso haya usado solo una fracción.
        salto = self.CONSTANTE // p.weight
        p.ext["stride_pass"] += salto

    def on_weight(self, p, old, new, now):
        # El simulador ya actualizó p.weight.
        # El siguiente cobro utilizará el peso nuevo.
        # Se conserva el avance acumulado.
        pass

class StrideMejora(Stride):
    """Cobra el avance proporcionalmente a la duracion del turno."""
    name = "stride+mejora"

    def on_stop(self, p, used_ms, reason, now):
        salto = self.CONSTANTE // p.weight
        p.ext["stride_pass"] += salto * used_ms / TICK_MS

POLICIES = {
    "rr": RoundRobin,
    "lottery": Lottery,
    "lottery+mejora": LotteryMejora,
    "stride": Stride,
    "stride+mejora": StrideMejora,
}


def parse(path):
    procs, events, duration = [], [], None
    for raw in open(path):
        line = raw.split("#")[0].split()
        if not line:
            continue
        head, kv = line[0], dict(item.split("=") for item in line[1:] if "=" in item)
        if head == "duration":
            duration = int(line[1])
        elif head == "cpu":
            procs.append(Proc(len(procs), "cpu", int(kv["w"])))
        elif head == "io":
            procs.append(Proc(len(procs), "io", int(kv["w"]), burst=float(kv["burst"]),
                              sleep=int(kv["sleep"])))
        elif head == "job":
            procs.append(Proc(len(procs), "job", int(kv["w"]), work=float(kv["work"]),
                              at=int(kv.get("at", 0))))
        elif head == "setw":
            events.append((int(kv["at"]), int(kv["proc"]), int(kv["w"])))
        else:
            raise SystemExit(f"línea desconocida: {raw.strip()}")
    if duration is None:
        raise SystemExit("falta duration")
    return duration, procs, events


def simulate(path, policy_cls, seed):
    duration, procs, events = parse(path)
    policy = policy_cls(random.Random(seed))
    policy.procs = procs
    now, running, start = 0.0, None, 0.0
    end_ms = duration * TICK_MS
    overhead = 0.0

    def make_ready(p, reason):
        p.state = "RUNNABLE"
        p.ready_since, p.ready_reason = now, reason
        policy.on_ready(p, reason, now)

    def ready_list():
        return [p for p in procs if p.state == "RUNNABLE"]

    def dispatch():
        nonlocal running, start, now, overhead
        ready = ready_list()
        if not ready:
            running = None
            return
        p = policy.pick(ready, now)
        wait = now - p.ready_since
        p.ready_wait_max = max(p.ready_wait_max, wait)
        if p.ready_reason == "wake":
            p.wake_count += 1
            p.wake_wait_total += wait
            p.wake_wait_max = max(p.wake_wait_max, wait)
        p.state, p.dispatches = "RUNNING", p.dispatches + 1
        running, start = p, now
        p.run_start = now
        now += SWITCH_MS
        overhead += SWITCH_MS

    def stop(reason):
        nonlocal running
        p = running
        used = now - start
        policy.on_stop(p, used, reason, now)
        running = None
        return p

    for p in procs:
        if p.at == 0:
            make_ready(p, "new")
    dispatch()
    for tick in range(1, duration + 1):
        tick_ms = tick * TICK_MS
        # Correr hasta el tick, con bloqueos y salidas en medio.
        while now < tick_ms:
            if running is None:
                now = tick_ms
                break
            p = running
            room = tick_ms - now
            if p.kind == "cpu":
                need = room
            elif p.kind == "io":
                need = p.burst_left
            else:
                need = p.work - p.done_ms
            step = min(room, need)
            now += step
            p.cpu_ms += step
            p.done_ms += step
            if p.kind == "io":
                p.burst_left -= step
                if p.burst_left <= 1e-9:
                    p.burst_left = p.burst
                    p.wake_tick = tick + p.sleep_ticks - 1
                    stop("sleep")
                    p.state = "SLEEPING"
                    dispatch()
            elif p.kind == "job" and p.done_ms >= p.work - 1e-9:
                stop("exit")
                p.state, p.exit_ms = "ZOMBIE", now
                dispatch()
        now = tick_ms
        # Tick del timer.
        for p in procs:
            if p.state not in ("UNUSED", "ZOMBIE"):
                p.weight_time += p.weight * TICK_MS
        if running is not None:
            running.run_ticks += 1
        for at, idx, w in events:
            if at == tick:
                old = procs[idx].weight
                procs[idx].weight = w
                policy.on_weight(procs[idx], old, w, now)
        for p in procs:
            if p.state == "SLEEPING" and p.wake_tick <= tick:
                make_ready(p, "wake")
            if p.state == "UNUSED" and p.at == tick:
                # En xv6 el job ya existe y duerme con pause hasta su llegada.
                make_ready(p, "wake")
        if tick == duration:
            break
        if running is not None:
            if policy.on_tick(running, ready_list(), now):
                p = stop("tick")
                make_ready(p, "preempt")
                dispatch()
        else:
            dispatch()
    if running is not None:
        stop("tick")
    return duration, procs, end_ms


FIELDS = ["config", "scenario", "run", "idx", "kind", "weight", "avg_weight",
          "cpu_ms", "run_ticks", "dispatches", "wake_count", "wake_wait_ms",
          "wake_wait_max_ms", "ready_wait_max_ms", "turnaround_ms", "work_ms",
          "window_ms"]


def rows(config, scenario, run, procs, end_ms):
    for p in procs:
        avg_w = p.weight_time / max(1e-9, (min(end_ms, p.exit_ms or end_ms) - p.arrive_ms))
        turn = "" if p.exit_ms is None else f"{p.exit_ms - p.arrive_ms:.1f}"
        yield [config, scenario, run, p.idx, p.kind, p.weight, f"{avg_w:.3f}",
               f"{p.cpu_ms:.1f}", p.run_ticks, p.dispatches, p.wake_count,
               f"{p.wake_wait_total:.1f}", f"{p.wake_wait_max:.1f}",
               f"{p.ready_wait_max:.1f}", turn, f"{p.done_ms:.1f}", f"{end_ms:.0f}"]


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("scenario")
    ap.add_argument("--policy", default="rr", choices=sorted(POLICIES))
    ap.add_argument("--config", help="nombre de la configuración en el CSV")
    ap.add_argument("--runs", type=int, default=5)
    ap.add_argument("--no-header", action="store_true")
    args = ap.parse_args()
    name = args.scenario.split("/")[-1].rsplit(".", 1)[0]
    out = sys.stdout
    if not args.no_header:
        out.write(",".join(FIELDS) + "\n")
    for run in range(args.runs):
        _, procs, end_ms = simulate(args.scenario, POLICIES[args.policy], seed=run)
        for r in rows(args.config or args.policy, name, run, procs, end_ms):
            out.write(",".join(map(str, r)) + "\n")


if __name__ == "__main__":
    main()
