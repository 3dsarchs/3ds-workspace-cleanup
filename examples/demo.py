"""Demonstrate using disposable sample data, not a real workspace."""
import json
from pathlib import Path
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from workspace_cleanup import compare, duplicate_report, snapshot

with tempfile.TemporaryDirectory() as tmp:
    folder = Path(tmp).resolve() / "sample"
    for name in ("master", "exports", "cache"):
        (folder / name).mkdir(parents=True, exist_ok=True)
    content = b"synthetic project output" * 100
    (folder / "master" / "final.bin").write_bytes(content)
    before = snapshot(folder)
    (folder / "exports" / "copy.bin").write_bytes(content)
    (folder / "cache" / "frames.bin").write_bytes(b"frames" * 10_000)
    diff = compare(before, snapshot(folder))
    copies = duplicate_report(folder, min_bytes=1, protect=("master",))
    assert diff["net_logical_bytes"] == 62_400
    assert copies["potential_logical_bytes"] == 2_400
    print(json.dumps({"growth": diff, "duplicate_review": copies}, indent=2))
