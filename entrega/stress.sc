duration 300
cpu w=10
cpu w=1
io w=1 burst=5 sleep=1
io w=4 burst=10 sleep=2
job w=2 work=600 at=50
job w=1 work=400 at=140
setw at=100 proc=0 w=2
setw at=200 proc=1 w=10
