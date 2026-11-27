# Dos procesos CPU-bound de fondo y trabajos cortos que llegan después.
duration 300
cpu w=1
cpu w=1
job w=1 work=300 at=20
job w=1 work=300 at=80
job w=2 work=600 at=140
job w=2 work=600 at=200
