# Tres procesos CPU-bound con pesos distintos y dos interactivos.
duration 300
cpu w=1
cpu w=2
cpu w=4
io  w=1 burst=5 sleep=1
io  w=1 burst=5 sleep=1
