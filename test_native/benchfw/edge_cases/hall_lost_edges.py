import sys, os; exec(open(os.path.join(os.path.dirname(os.path.abspath(__file__)),'hall_faults.py')).read().split('for tgt in')[0])
for tgt in (2,5,10):
  for sens,lab in (([],"smooth"),(["ST5"],"raw")):
    case(f"{lab} 1 lost edge", ["set hall_dropn=1"], tgt, sens)
    case(f"{lab} 2 lost edges", ["set hall_dropn=2"], tgt, sens)
