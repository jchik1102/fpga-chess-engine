"""Reads the Lichess evaluation files and passes their rows to extract.c."""
import re
import subprocess
import sys
from concurrent.futures import ProcessPoolExecutor
from pathlib import Path

import pyarrow as pa
import pyarrow.csv as pc
import pyarrow.parquet as pq

TOOL = Path(__file__).resolve().parent.parent / "build/nn/extract"


def group(job):
    path, n, out = job
    table = pq.ParquetFile(path).read_row_group(n, columns=["fen", "line", "depth", "cp"])
    with open(out, "wb") as f:
        p = subprocess.Popen([str(TOOL)], stdin=subprocess.PIPE, stdout=f, stderr=subprocess.PIPE)
        pc.write_csv(table, p.stdin, pc.WriteOptions(include_header=False, delimiter="|", quoting_style="none"))
        p.stdin.close()
        text = p.stderr.read().decode()
    assert p.wait() == 0, text
    return text


if __name__ == "__main__":
    out = Path(sys.argv[1]).expanduser()
    jobs = [(p, i, f"{out}.{k}.{i}") for k, p in enumerate(sys.argv[2:]) for i in range(pq.ParquetFile(p).num_row_groups)]
    totals = {}
    with ProcessPoolExecutor(10) as pool:
        for text in pool.map(group, jobs):
            for name, n in re.findall(r"([a-z0-9 ]+?) (\d+)", text):
                totals[name.strip()] = totals.get(name.strip(), 0) + int(n)
    with open(out, "wb") as whole:
        for _, _, part in jobs:
            whole.write(Path(part).read_bytes())
            Path(part).unlink()
    print(", ".join(f"{k} {v}" for k, v in totals.items()), f"-> {out.stat().st_size // 32} records")
