"""Read-only workspace storage snapshots, diffs, and duplicate reports."""
from __future__ import annotations

import argparse
from collections import defaultdict
import hashlib
import json
import os
from pathlib import Path, PurePosixPath
import stat
import sys


SCHEMA = 1
REPARSE = getattr(stat, "FILE_ATTRIBUTE_REPARSE_POINT", 0x400)


def redirected(info):
    return stat.S_ISLNK(info.st_mode) or bool(
        getattr(info, "st_file_attributes", 0) & REPARSE
    )


def inventory(root):
    root = Path(root).absolute()
    # Check the full root chain before resolve(), including Windows junctions.
    for part in (*reversed(root.parents), root):
        if redirected(part.lstat()):
            raise ValueError(f"Scope passes through a link or reparse point: {part.name}")
    root = root.resolve(strict=True)
    if not root.is_dir() or root == root.parent:
        raise ValueError("Choose a workspace folder, not a file or a drive root.")
    files, skipped, errors = {}, [], []
    volume = root.stat().st_dev
    pending = [root]
    while pending:
        folder = pending.pop()
        try:
            # Recheck because a directory may have changed since enumeration.
            info = folder.lstat()
            if redirected(info) or not stat.S_ISDIR(info.st_mode) or info.st_dev != volume:
                skipped.append({"path": folder.relative_to(root).as_posix(),
                                "reason": "redirected-or-other-volume"})
                continue
            with os.scandir(folder) as scan:
                for entry in scan:
                    p = Path(entry.path)
                    rel = p.relative_to(root).as_posix()
                    try:
                        # Windows DirEntry.stat omits the volume, file ID and link count.
                        # Keep the full identity check without following links or junctions.
                        info = p.lstat() if os.name == "nt" else entry.stat(follow_symlinks=False)
                    except OSError as exc:
                        errors.append({"path": rel, "reason": type(exc).__name__})
                        continue
                    if redirected(info) or info.st_dev != volume:
                        skipped.append({"path": rel, "reason": "redirected-or-other-volume"})
                    elif stat.S_ISDIR(info.st_mode):
                        pending.append(p)
                    elif stat.S_ISREG(info.st_mode):
                        files[rel] = {
                            "size": info.st_size, "mtime_ns": info.st_mtime_ns,
                            "ctime_ns": info.st_ctime_ns, "dev": info.st_dev,
                            "ino": info.st_ino, "links": info.st_nlink,
                        }
                    else:
                        skipped.append({"path": rel, "reason": "not-a-regular-file"})
        except OSError as exc:
            errors.append({"path": folder.relative_to(root).as_posix(),
                           "reason": type(exc).__name__})
    order = lambda items: sorted(items, key=lambda r: (r["path"], r["reason"]))
    return root, dict(sorted(files.items())), order(skipped), order(errors)


def scope_id(root):
    return hashlib.sha256(os.fsencode(os.path.normcase(str(root)))).hexdigest()


def snapshot(root):
    root, files, skipped, errors = inventory(root)
    return {"schema": SCHEMA, "scope_id": scope_id(root), "complete": not errors,
            "logical_bytes": sum(v["size"] for v in files.values()),
            "files": {p: {"size": v["size"], "mtime_ns": v["mtime_ns"]}
                      for p, v in files.items()},
            "skipped": skipped, "errors": errors}


def validate_snapshot(snap):
    if (not isinstance(snap, dict) or snap.get("schema") != SCHEMA
            or not isinstance(snap.get("scope_id"), str)
            or not isinstance(snap.get("files"), dict)):
        raise ValueError("Unrecognized snapshot.")
    if snap.get("complete") is not True:
        raise ValueError("Incomplete snapshot: fix the scan errors before comparing.")
    for name, props in snap["files"].items():
        path = PurePosixPath(name)
        if (path.is_absolute() or ".." in path.parts or name in ("", ".")
                or not isinstance(props, dict)
                or type(props.get("size")) is not int or props["size"] < 0
                or type(props.get("mtime_ns")) is not int):
            raise ValueError("Invalid entry in snapshot.")


def compare(before, after):
    for s in (before, after):
        validate_snapshot(s)
    if before["scope_id"] != after["scope_id"]:
        raise ValueError("These snapshots are from different workspace paths.")
    old, new = before["files"], after["files"]
    rows = []
    by_folder = defaultdict(int)
    for name in sorted(old.keys() | new.keys()):
        a, b = old.get(name), new.get(name)
        if a == b:
            continue
        delta = (b["size"] if b else 0) - (a["size"] if a else 0)
        status = ("added" if a is None else "removed" if b is None else
                  "resized" if delta else "timestamp-changed")
        rows.append({"path": name, "status": status, "delta_bytes": delta})
        folder = name.split("/", 1)[0] if "/" in name else "."
        by_folder[folder] += delta
    key = lambda row: (-abs(row["delta_bytes"]), row["path"])
    return {"net_logical_bytes": sum(x["delta_bytes"] for x in rows),
            "changes": sorted(rows, key=key),
            "by_folder": sorted(({"path": p, "delta_bytes": d} for p, d in by_folder.items()), key=key),
            "before_skipped": len(before.get("skipped", [])),
            "after_skipped": len(after.get("skipped", []))}


def matches(data, info):
    return (not redirected(info) and stat.S_ISREG(info.st_mode)
            and (info.st_dev, info.st_ino, info.st_size, info.st_mtime_ns,
                 info.st_ctime_ns, info.st_nlink)
            == tuple(data[k] for k in ("dev", "ino", "size", "mtime_ns", "ctime_ns", "links")))


def stable_hash(root, name, data):
    path = root / name
    # Recheck every parent within scope, and refuse changes rather than trust a stale inventory.
    for part in path.parents:
        info = part.lstat()
        if redirected(info) or info.st_dev != data["dev"] or not stat.S_ISDIR(info.st_mode):
            raise ValueError("Path redirected during scan")
        if part == root:
            break
    if not matches(data, path.lstat()):
        raise ValueError("File changed since inventory")
    flags = (os.O_RDONLY | getattr(os, "O_NOFOLLOW", 0)
             | getattr(os, "O_BINARY", 0) | getattr(os, "O_NONBLOCK", 0))
    fd = os.open(path, flags)
    with os.fdopen(fd, "rb") as source:
        if not matches(data, os.fstat(source.fileno())):
            raise ValueError("File changed before hashing")
        digest = hashlib.sha256()
        while chunk := source.read(1024 * 1024):
            digest.update(chunk)
        if not matches(data, os.fstat(source.fileno())) or not matches(data, path.lstat()):
            raise ValueError("File changed during hashing")
    return digest.hexdigest()


def duplicate_report(root, min_bytes=1024 * 1024, protect=()):
    if type(min_bytes) is not int or min_bytes < 1:
        raise ValueError("Minimum file size must be a positive integer.")
    prefixes = []
    for prefix in protect:
        prefix = prefix.replace("\\", "/").rstrip("/")
        p = PurePosixPath(prefix)
        if p.is_absolute() or ":" in prefix or ".." in p.parts or not prefix:
            raise ValueError("Protected paths must be relative workspace paths.")
        prefixes.append(p.as_posix())

    def protected(name):
        n = os.path.normcase(name).replace("\\", "/")
        return any(p == "." or n == p or n.startswith(p + "/")
                   for p in (os.path.normcase(x).replace("\\", "/") for x in prefixes))

    root, files, skipped, errors = inventory(root)
    sizes = defaultdict(list)
    hardlinks = []
    for p, d in files.items():
        if d["links"] != 1 or not d["ino"]:
            hardlinks.append(p)
        elif d["size"] >= min_bytes:
            sizes[d["size"]].append(p)
    groups = []
    for size, peers in sizes.items():
        if len(peers) < 2:
            continue
        hashes = defaultdict(list)
        for p in peers:
            try:
                digest = stable_hash(root, p, files[p])
            except (OSError, ValueError):
                errors.append({"path": p, "reason": "file-changed-or-unreadable"})
                continue
            hashes[digest].append(p)
        for digest, members in hashes.items():
            if len(members) < 2:
                continue
            fixed = [p for p in members if protected(p)]
            keep = fixed or members[:1]
            candidates = [p for p in members if p not in keep]
            groups.append({"sha256": digest, "size": size, "keep_for_review": keep,
                           "protected": fixed, "candidates_for_review": candidates,
                           "potential_logical_bytes": size * len(candidates)})
    groups.sort(key=lambda g: (-g["potential_logical_bytes"], g["sha256"]))
    return {"complete": not errors, "groups": groups, "skipped": skipped,
            "hardlinks_or_unknown_identity": hardlinks, "errors": errors,
            "potential_logical_bytes": sum(g["potential_logical_bytes"] for g in groups)}


def main(argv=None):
    p = argparse.ArgumentParser(description=__doc__)
    cmds = p.add_subparsers(dest="command", required=True)
    s = cmds.add_parser("snapshot", help="Inventory an explicit workspace")
    s.add_argument("root")
    d = cmds.add_parser("diff", help="Compare two snapshots from the same scope")
    d.add_argument("before", type=Path)
    d.add_argument("after", type=Path)
    dup = cmds.add_parser("duplicates", help="Find SHA-256 matches, for review only")
    dup.add_argument("root")
    dup.add_argument("--min-bytes", type=int, default=1024 * 1024)
    dup.add_argument("--protect", action="append", default=[])
    a = p.parse_args(argv)
    try:
        if a.command == "snapshot":
            report = snapshot(a.root)
        elif a.command == "diff":
            report = compare(json.loads(a.before.read_text(encoding="utf-8-sig")),
                             json.loads(a.after.read_text(encoding="utf-8-sig")))
        else:
            report = duplicate_report(a.root, a.min_bytes, a.protect)
        print(json.dumps(report, indent=2, ensure_ascii=True))
    except (OSError, ValueError) as exc:
        print(str(exc), file=sys.stderr)
        return 2
    return 0 if report.get("complete", True) else 3


if __name__ == "__main__":
    sys.exit(main())
