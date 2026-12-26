import cProfile, pstats, sys, time, importlib
t = time.time()
m = importlib.import_module("made_" + sys.argv[1])
pr = cProfile.Profile(); pr.enable(); m.thing(); pr.disable()
print(round(time.time() - t, 1), "s")
pstats.Stats(pr).sort_stats("cumtime").print_stats("made_|kit.py", 22)
