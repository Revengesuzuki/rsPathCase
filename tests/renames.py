import json, os, sys
work, new = sys.argv[2], {}
for line in open(sys.argv[1], encoding="utf-8"):
    n, a, b = line.rstrip("\n").split("\t")
    new.setdefault(n, {})[a] = b
for n in new:
    try: r = json.load(open(f"{work}/{n}.json", encoding="utf-8"))
    except Exception as e: print("RENAMED", n, "no report", e); continue
    done = {a for a, b in new[n].items() if os.path.basename(b) in os.listdir(os.path.join(work, n, os.path.dirname(b)))}
    bad = {f["asked"]: f for f in r["findings"] if f["kind"] == "mismatch"}
    note = {f["asked"]: f.get("why") for f in r["findings"] if f["kind"] != "mismatch"}
    print(f"RENAMED {n}: {len(done)} of {len(new[n])}, reported {len(done & set(bad))}, others reported {len(set(bad) - done)}, limit {r['time_limit_reached']}")
    for a in sorted(done - set(bad)): print("  not reported:", ascii(a), note.get(a, ""))
    for a in sorted(set(bad) - done): print("  not renamed:", ascii(a), "->", ascii(bad[a]["on_disk"]), bad[a]["program"])
