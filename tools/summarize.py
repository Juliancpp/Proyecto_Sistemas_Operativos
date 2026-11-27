#!/usr/bin/env python3
"""summarize: convierte filas de schedlab o schedsim en las métricas del Proyecto.

Uso: python3 summarize.py runs.csv [más.csv ...]
Imprime una tabla por escenario: una fila por configuración, con la media y
la desviación estándar de cada métrica sobre las corridas.

Métricas (todas por corrida):
  share_err   Error de reparto, en puntos porcentuales. Entre los procesos cpu,
              media de |parte de cpu_ms − parte pedida por su peso medio|.
              Más bajo es mejor.
  overuse     La mayor ventaja de un proceso cpu o io, en puntos porcentuales:
              su parte de la CPU menos la parte que le da su peso medio.
              Detecta un proceso que se queda con la CPU de los demás.
  resp_ms     Tiempo de respuesta medio de los procesos io: espera desde que
              un sleep termina hasta que el proceso vuelve a correr.
  resp_max    Peor tiempo de respuesta de un proceso io, en ms.
  turn_ms     Turnaround time medio de los procesos job, en ms.
  starve_ms   Peor espera en RUNNABLE de cualquier proceso, en ms.
  switch_s    Despachos por segundo.
"""
import csv
import statistics
import sys
from collections import defaultdict

METRICS = ["share_err", "overuse", "resp_ms", "resp_max", "turn_ms", "starve_ms", "switch_s"]


def run_metrics(procs):
    window = float(procs[0]["window_ms"])
    out = {}
    cpu = [p for p in procs if p["kind"] == "cpu"]
    if len(cpu) >= 2:
        total = sum(float(p["cpu_ms"]) for p in cpu)
        weights = sum(float(p["avg_weight"]) for p in cpu)
        out["share_err"] = 100 * statistics.mean(
            abs(float(p["cpu_ms"]) / total - float(p["avg_weight"]) / weights) for p in cpu)
    both = [p for p in procs if p["kind"] in ("cpu", "io")]
    if len(both) >= 2:
        total = sum(float(p["cpu_ms"]) for p in both)
        weights = sum(float(p["avg_weight"]) for p in both)
        out["overuse"] = 100 * max(
            float(p["cpu_ms"]) / total - float(p["avg_weight"]) / weights for p in both)
    io = [p for p in procs if p["kind"] == "io"]
    wakes = sum(int(p["wake_count"]) for p in io)
    if wakes:
        out["resp_ms"] = sum(float(p["wake_wait_ms"]) for p in io) / wakes
        out["resp_max"] = max(float(p["wake_wait_max_ms"]) for p in io)
    jobs = [float(p["turnaround_ms"]) for p in procs if p["kind"] == "job" and p["turnaround_ms"]]
    if jobs:
        out["turn_ms"] = statistics.mean(jobs)
    out["starve_ms"] = max(float(p["ready_wait_max_ms"]) for p in procs)
    out["switch_s"] = sum(int(p["dispatches"]) for p in procs) / (window / 1000)
    return out


def main():
    groups = defaultdict(list)
    for path in sys.argv[1:]:
        for row in csv.DictReader(open(path)):
            groups[(row["scenario"], row["config"], row["run"])].append(row)
    table = defaultdict(lambda: defaultdict(list))
    for (scenario, config, _), procs in groups.items():
        for name, value in run_metrics(procs).items():
            table[(scenario, config)][name].append(value)
    for scenario in sorted({s for s, _ in table}):
        print(f"\n== {scenario}")
        print("config".ljust(14) + "".join(m.rjust(15) for m in METRICS))
        for (s, config), values in sorted(table.items()):
            if s != scenario:
                continue
            cells = []
            for m in METRICS:
                v = values.get(m)
                if not v:
                    cells.append("-".rjust(15))
                else:
                    sd = statistics.stdev(v) if len(v) > 1 else 0.0
                    cells.append(f"{statistics.mean(v):.1f} ± {sd:.1f}".rjust(15))
            print(config.ljust(14) + "".join(cells))


if __name__ == "__main__":
    main()
