import subprocess, random, time, os
random.seed(1)
ncmds = 300000
cmds = []
for _ in range(ncmds):
    r = random.random()
    idx = "key" + str(random.randint(1, 100000))
    if r < 0.6:
        val = random.randint(-2000000000, 2000000000)
        cmds.append(f"insert {idx} {val}")
    elif r < 0.8:
        val = random.randint(-2000000000, 2000000000)
        cmds.append(f"delete {idx} {val}")
    else:
        cmds.append(f"find {idx}")
inp = f"{ncmds}\n" + "\n".join(cmds) + "\n"
with open("perf_input.txt","w") as f: f.write(inp)
t0 = time.time()
p = subprocess.run(["./code"], input=inp.encode(), capture_output=True, timeout=60)
t1 = time.time()
print(f"Time: {t1-t0:.2f}s, output bytes: {len(p.stdout)}")
print(p.stderr.decode()[:500])
