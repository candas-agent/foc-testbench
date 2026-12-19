import sys, os; exec(open(os.path.join(os.path.dirname(os.path.abspath(__file__)),'abrupt.py')).read().split('case("reference')[0])
for tgt in (2,10):
    case(f"ref {tgt}", [], [], tgt=tgt)
    for j in (0.5,0.9):
        case(f"loop jitter ±{int(j*100)} % at {tgt}", [], [f"set loop_jit={j}"], tgt=tgt)
    for L in (2000,5000,20000,50000):
        case(f"one loop of {L/1000:g} ms at {tgt}", [], [f"set loop_us={L}",f"@{L*1e-6*0.99}","set loop_us=505"], tgt=tgt)
    case(f"loop 2 ms permanently at {tgt}", [], ["set loop_us=2000"], tgt=tgt)
