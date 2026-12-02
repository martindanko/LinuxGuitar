#!/usr/bin/env python3
"""Convert GuitarSet JAMS annotations into plain note lists for eval_guitarset.

Usage: guitarset_notes.py ANNOTATION_DIR OUT_DIR
Each output line: <onset seconds> <duration seconds> <string 0=high e..5=low E> <midi>
"""
import json
import os
import sys


def main():
    src, dst = sys.argv[1], sys.argv[2]
    os.makedirs(dst, exist_ok=True)
    n = 0
    for name in sorted(os.listdir(src)):
        if not name.endswith(".jams"):
            continue
        d = json.load(open(os.path.join(src, name)))
        notes = []
        for a in d["annotations"]:
            if a["namespace"] != "note_midi":
                continue
            low_e_index = int(a["annotation_metadata"]["data_source"])  # GuitarSet: 0 = low E
            string = 5 - low_e_index
            for x in a["data"]:
                notes.append((x["time"], x["duration"], string, int(round(x["value"]))))
        notes.sort()
        with open(os.path.join(dst, name[:-5] + ".txt"), "w") as f:
            for t, du, s, m in notes:
                f.write(f"{t:.6f} {du:.6f} {s} {m}\n")
        n += 1
    print(f"{n} files")


if __name__ == "__main__":
    main()
