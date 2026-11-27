#!/usr/bin/env bash
# run_lab.sh: correr escenarios en xv6 sin teclear y juntar las filas en un CSV.
#
# Córranlo dentro del container, en la carpeta xv6-modified:
#
#   bash tools/run_lab.sh -c "rr lottery lottery+mejora stride stride+mejora" \
#        -s "mix.sc jobs.sc mio1.sc mio2.sc" -r 5 -o runs.csv
#
# Para cada configuración compila xv6 (make POLICY=... IMPROVED=...). Para
# cada escenario y cada corrida arranca QEMU de cero, ejecuta
# `schedlab <escenario> <corrida>` y agrega las filas a runs.csv.
# El output completo de cada arranque queda en logs/.
# Opciones: -c configuraciones, -s escenarios, -r corridas (5),
#           -p CPUs (1), -o archivo de salida (runs.csv).
set -euo pipefail

configs="" scenarios="" runs=5 cpus=1 out=runs.csv
while getopts "c:s:r:p:o:" opt; do
  case $opt in
    c) configs=$OPTARG ;;
    s) scenarios=$OPTARG ;;
    r) runs=$OPTARG ;;
    p) cpus=$OPTARG ;;
    o) out=$OPTARG ;;
    *) exit 2 ;;
  esac
done
[ -n "$configs" ] && [ -n "$scenarios" ] || { echo "faltan -c o -s" >&2; exit 2; }

for s in $scenarios; do
  if [[ "$s" == */* || ${#s} -gt 14 || ! -f "$s" ]]; then
    echo "$s: el escenario debe estar en esta carpeta, con 14 caracteres como máximo" >&2
    exit 2
  fi
done

fields="config,scenario,run,idx,kind,weight,avg_weight,cpu_ms,run_ticks,dispatches"
fields+=",wake_count,wake_wait_ms,wake_wait_max_ms,ready_wait_max_ms,turnaround_ms"
fields+=",work_ms,window_ms"
[ -f "$out" ] || echo "$fields" > "$out"
mkdir -p logs

for config in $configs; do
  policy=${config%%+*}
  improved=0
  [[ "$config" == *+mejora ]] && improved=1
  echo "== make POLICY=$policy IMPROVED=$improved CPUS=$cpus" >&2
  make TOOLPREFIX=riscv64-elf- CPUS="$cpus" POLICY="$policy" IMPROVED="$improved" \
    fs.img kernel/kernel > logs/make-"$config".log 2>&1 \
    || { echo "make falló: logs/make-$config.log" >&2; exit 1; }
  for s in $scenarios; do
    ticks=$(awk '$1 == "duration" { print $2 }' "$s")
    limit=$(( ticks / 10 * 4 + 60 ))
    for (( run = 0; run < runs; run++ )); do
      name="$config-${s%.*}-$run"
      log="logs/$name.log"
      fifo=$(mktemp -u)
      mkfifo "$fifo"
      qemu-system-riscv64 -machine virt -bios none -kernel kernel/kernel -m 128M \
        -smp "$cpus" -nographic -global virtio-mmio.force-legacy=false \
        -drive file=fs.img,if=none,format=raw,id=x0 \
        -device virtio-blk-device,drive=x0,bus=virtio-mmio-bus.0 \
        < "$fifo" > "$log" 2>&1 &
      qemu=$!
      exec 3> "$fifo"
      # Type the command only after the shell prompt appears.
      for (( t = 0; t < 60; t++ )); do
        grep -q 'init: starting sh' "$log" && break
        sleep 1
      done
      sleep 1
      printf 'schedlab %s %d\n' "$s" "$run" >&3
      status=timeout
      for (( t = 0; t < limit; t++ )); do
        if grep -q 'SCHEDLAB DONE' "$log"; then status=ok; break; fi
        if grep -q 'panic' "$log"; then status=panic; break; fi
        sleep 1
      done
      kill "$qemu" 2> /dev/null || true
      wait "$qemu" 2> /dev/null || true
      exec 3>&-
      rm -f "$fifo"
      if [ "$status" != ok ]; then
        echo "$name: $status, revisen $log" >&2
        exit 1
      fi
      rows=$(tr -d '\r' < "$log" | grep '^SCHEDLAB,' | sed 's/^SCHEDLAB,//')
      if [ "$(printf '%s\n' "$rows" | cut -d, -f1 | sort -u)" != "$config" ]; then
        echo "$name: las filas no dicen $config, revisen $log" >&2
        exit 1
      fi
      printf '%s\n' "$rows" >> "$out"
      echo "$name: $(printf '%s\n' "$rows" | wc -l) filas" >&2
    done
  done
done
