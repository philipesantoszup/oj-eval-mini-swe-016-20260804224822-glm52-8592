import subprocess, random, os, sys

def run_chunk(cmds):
    inp = f"{len(cmds)}\n" + "\n".join(cmds) + "\n"
    p = subprocess.run(["./code"], input=inp.encode(), capture_output=True, timeout=30)
    return p.stdout.decode()

def split_runs(cmds, num_runs):
    out = [[] for _ in range(num_runs)]
    for i,c in enumerate(cmds):
        out[i % num_runs].append(c)
    return out

def brute_run_persisted(chunks):
    db = {}
    outs = []
    for chunk in chunks:
        out = []
        for c in chunk:
            parts = c.split()
            if parts[0] == "insert":
                idx, val = parts[1], int(parts[2])
                db.setdefault(idx, set()).add(val)
            elif parts[0] == "delete":
                idx, val = parts[1], int(parts[2])
                if idx in db and val in db[idx]:
                    db[idx].discard(val)
                    if not db[idx]:
                        del db[idx]
            elif parts[0] == "find":
                idx = parts[1]
                if idx in db and db[idx]:
                    out.append(" ".join(str(v) for v in sorted(db[idx])))
                else:
                    out.append("null")
        outs.append("\n".join(out) + ("\n" if out else ""))
    return outs

random.seed(99)
dbfile = "file_storage_bpt.db"
if os.path.exists(dbfile): os.remove(dbfile)
total_cmds = random.randint(50, 400)
indices = ["a","b","c","d","e","ab","cd","ef","Flowers","Dune","Cpp","Java","Python","key100"]
cmds = []
for _ in range(total_cmds):
    t = random.choice(["insert","insert","insert","delete","find","find"])
    idx = random.choice(indices) + str(random.randint(1,5))
    if t in ("insert","delete"):
        val = random.randint(-1000,1000)
        cmds.append(f"{t} {idx} {val}")
    else:
        cmds.append(f"find {idx}")
num_runs = random.randint(2, 6)
chunks = split_runs(cmds, num_runs)
expected = brute_run_persisted(chunks)
actual = []
for chunk in chunks:
    actual.append(run_chunk(chunk))
if expected != actual:
    print("MISMATCH")
    for i,(e,a) in enumerate(zip(expected,actual)):
        if e != a:
            print(f"Run {i} mismatch")
            print("Chunk:", "\n".join(chunks[i]))
            print("Expected:", repr(e))
            print("Actual:", repr(a))
    sys.exit(1)
print("Persistence test passed")
