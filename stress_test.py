import subprocess, random, os, sys

def run_program(input_str, dbfile="file_storage_bpt.db", clean=False):
    # program persists across runs via db file
    if clean:
        if os.path.exists(dbfile): os.remove(dbfile)
    p = subprocess.run(["./code"], input=input_str.encode(), capture_output=True, timeout=30)
    return p.stdout.decode()

def brute_run(cmds):
    # persistent across calls: dict idx -> set of vals
    db = {}
    out = []
    for c in cmds:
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
    return "\n".join(out) + ("\n" if out else "")

random.seed(42)
for trial in range(80):
    ncmds = random.randint(1, 200)
    cmds = []
    indices = ["a","b","c","d","e","ab","cd","ef","Flowers","Dune","Cpp","Java","Python"]
    for _ in range(ncmds):
        t = random.choice(["insert","insert","insert","delete","find","find"])
        idx = random.choice(indices) + str(random.randint(1,5))
        if t in ("insert","delete"):
            val = random.randint(-100,100)
            cmds.append(f"{t} {idx} {val}")
        else:
            cmds.append(f"find {idx}")
    inp = f"{len(cmds)}\n" + "\n".join(cmds) + "\n"
    expected = brute_run(cmds)
    actual = run_program(inp, clean=True)
    if expected != actual:
        print("MISMATCH trial", trial)
        print("INPUT:")
        print(inp)
        print("EXPECTED:")
        print(repr(expected))
        print("ACTUAL:")
        print(repr(actual))
        sys.exit(1)
print("All trials passed")
