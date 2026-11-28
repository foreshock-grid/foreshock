#!/usr/bin/env python3
"""Download grid frequency from the Energy-Charts API (Fraunhofer ISE, CC BY 4.0).

Default window: 28 April 2025, 10:00-10:40 UTC. Portugal is UTC+1 in summer, so the
blackout at 11:33 Portugal time is 10:33 UTC. Writes raw JSON plus a CSV (unix_seconds, hz).

Usage:
    python scripts/data/fetch_energy_charts.py
    python scripts/data/fetch_energy_charts.py --start 2025-04-28T10:00Z --end 2025-04-28T10:40Z
"""
import argparse
import csv
import json
import pathlib
import urllib.parse
import urllib.request

API = "https://api.energy-charts.info/frequency"


def main() -> None:
    ap = argparse.ArgumentParser()
    ap.add_argument("--region", default="DE")
    ap.add_argument("--start", default="2025-04-28T10:00Z")
    ap.add_argument("--end", default="2025-04-28T10:40Z")
    ap.add_argument("--out", default="data/raw/energy-charts")
    a = ap.parse_args()

    url = API + "?" + urllib.parse.urlencode(
        {"region": a.region, "start": a.start, "end": a.end})
    with urllib.request.urlopen(url, timeout=60) as r:
        payload = json.load(r)

    out = pathlib.Path(a.out)
    out.mkdir(parents=True, exist_ok=True)
    stem = f"freq_{a.region}_{a.start}_{a.end}".replace(":", "")
    (out / f"{stem}.json").write_text(json.dumps(payload))

    t = payload.get("unix_seconds", [])
    f = payload.get("data", [])
    with open(out / f"{stem}.csv", "w", newline="") as fh:
        w = csv.writer(fh)
        w.writerow(["unix_seconds", "hz"])
        w.writerows(zip(t, f))

    step = (t[1] - t[0]) if len(t) > 1 else None
    print(f"{len(t)} samples, step {step} s -> {out / stem}.csv")
    print("source:", url)


if __name__ == "__main__":
    main()
