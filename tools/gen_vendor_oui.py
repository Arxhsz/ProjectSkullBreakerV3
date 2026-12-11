"""Build the firmware MAC-prefix database from the IEEE public registries."""

import csv
import io
import struct
import subprocess
import unicodedata
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

REGISTRIES = [
    (24, "oui/oui.csv"),
    (28, "oui28/mam.csv"),
    (36, "oui36/oui36.csv"),
    (36, "iab/iab.csv"),
]
ROOT = Path(__file__).resolve().parents[1]


def read_registry(path):
    url = f"https://standards-oui.ieee.org/{path}"
    # curl uses the system trust store on Windows.
    contents = subprocess.check_output(
        ["curl", "--fail", "--silent", "--show-error", "--location", "--max-time", "35", url]
    )
    return list(csv.DictReader(io.StringIO(contents.decode("utf-8-sig"))))


def main():
    tables = {24: {}, 28: {}, 36: {}}
    with ThreadPoolExecutor() as pool:
        datasets = list(pool.map(read_registry, [path for _, path in REGISTRIES]))
    for (width, path), rows in zip(REGISTRIES, datasets):
        if not rows:
            raise ValueError(f"Empty IEEE registry: {path}")
        for row in rows:
            assignment = row["Assignment"]
            if len(assignment) != width // 4:
                raise ValueError(f"Unexpected assignment width: {assignment}")
            name = unicodedata.normalize("NFKD", row["Organization Name"]).encode("ascii", "ignore")
            name = b" ".join(name.split())
            if name:
                tables[width].setdefault(int(assignment, 16), name)

    names = bytearray()
    offsets = {}
    records = bytearray()
    for width, table in tables.items():
        for prefix, name in sorted(table.items()):
            if name not in offsets:
                offsets[name] = len(names)
                names.extend(name + b"\0")
            records.extend(prefix.to_bytes((width + 7) // 8, "little"))
            records.extend(offsets[name].to_bytes(3, "little"))
    # The reader uses these three table counts to locate the records and
    # string pool. Longer prefixes are kept separate from their parent OUI.
    header = struct.pack("<III", *(len(table) for table in tables.values()))
    path = ROOT / "assets" / "vendor_oui.dat"
    path.write_bytes(header + records + names)
    print(f"{sum(map(len, tables.values())):,} prefixes, {len(offsets):,} names, {path.stat().st_size:,} bytes")


if __name__ == "__main__":
    main()
