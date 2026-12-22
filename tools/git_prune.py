#!/usr/bin/env python3
"""Remove local worktrees and branches of this repository whose work is all on origin/main.

Safe by construction, so it runs without asking (owner's decision, 2026-12-22):
- a worktree is removed only if it has no change at all (untracked files included), its HEAD is
  already in origin/main, it is not locked, and it was not touched for --min-age hours (a session
  may have just created it);
- a local branch is deleted only if it has no commit missing from origin/main, is not checked out
  in a remaining worktree, and did not move for --min-age hours;
- never touched: main, bench/*, backup/*, the main checkout, unpushed or unmerged work.
Remote branches are not handled here: GitHub deletes a PR branch when its PR is merged
(repository setting "Automatically delete head branches"). Only for foc-testbench: library
branches (Arduino-FOC, drivers) can be pinned by envs and are never pruned automatically.

    python tools/git_prune.py            # do it, print what was removed and what was kept
    python tools/git_prune.py --dry-run  # only print
"""
import argparse
import os
import subprocess
import sys
import time

KEEP_PREFIXES = ("bench/", "backup/")
KEEP_NAMES = {"main"}


def git(*args, cwd=None, check=True):
    r = subprocess.run(["git", *args], cwd=cwd, capture_output=True, text=True)
    if check and r.returncode != 0:
        raise RuntimeError(f"git {' '.join(args)}: {r.stderr.strip()}")
    return r.stdout.strip()


def in_main(rev, base):
    return subprocess.run(["git", "merge-base", "--is-ancestor", rev, base],
                          capture_output=True).returncode == 0


def worktrees():
    """Parsed `git worktree list --porcelain`; the first entry is the main checkout."""
    out, cur = [], {}
    for line in git("worktree", "list", "--porcelain").splitlines() + [""]:
        if not line:
            if cur:
                out.append(cur)
            cur = {}
            continue
        key, _, val = line.partition(" ")
        cur[key] = val if val else True
    return out


def age_hours(path):
    try:
        return (time.time() - os.path.getmtime(path)) / 3600
    except OSError:
        return 0.0


def worktree_age(wt_path):
    """Hours since the worktree's index or HEAD last changed (newest of the two)."""
    gitfile = os.path.join(wt_path, ".git")
    try:
        with open(gitfile) as f:
            gitdir = f.read().split("gitdir:", 1)[1].strip()
    except (OSError, IndexError):
        return 0.0
    return min(age_hours(os.path.join(gitdir, "index")), age_hours(os.path.join(gitdir, "HEAD")))


def branch_age(name):
    ts = git("log", "-g", "-1", "--format=%ct", f"refs/heads/{name}", check=False) \
        or git("log", "-1", "--format=%ct", name)
    return (time.time() - int(ts)) / 3600


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--dry-run", action="store_true", help="print only")
    ap.add_argument("--min-age", type=float, default=12.0,
                    help="hours without change before a worktree or branch can go (default 12)")
    ap.add_argument("--base", default="origin/main")
    a = ap.parse_args()

    os.chdir(git("rev-parse", "--show-toplevel"))
    git("fetch", "--prune", "origin")
    act = "would remove" if a.dry_run else "removed"

    wts = worktrees()
    kept_wts = [wts[0]]
    for wt in wts[1:]:
        path, head = wt["worktree"], wt.get("HEAD", "")
        name = wt.get("branch", "detached").replace("refs/heads/", "")
        why = None
        if "locked" in wt:
            why = "locked"
        elif "prunable" in wt:
            why = None  # folder already gone, `worktree prune` below handles it
        elif git("status", "--porcelain", cwd=path, check=False):
            why = "has changes or untracked files"
        elif not in_main(head, a.base):
            why = f"HEAD not in {a.base}"
        elif worktree_age(path) < a.min_age:
            why = f"changed less than {a.min_age:g} h ago"
        if why:
            print(f"keep worktree {path} [{name}]: {why}")
            kept_wts.append(wt)
            continue
        if "prunable" not in wt:
            print(f"{act} worktree {path} [{name}]")
            if not a.dry_run:
                git("worktree", "remove", path)
    if not a.dry_run:
        git("worktree", "prune")

    checked_out = {wt.get("branch", "").replace("refs/heads/", "") for wt in kept_wts}
    for name in git("for-each-ref", "--format=%(refname:short)", "refs/heads").splitlines():
        if name in KEEP_NAMES or name.startswith(KEEP_PREFIXES):
            continue
        ahead = int(git("rev-list", "--count", f"{a.base}..{name}"))
        why = None
        if name in checked_out:
            why = "checked out in a kept worktree"
        elif ahead:
            why = f"{ahead} commit(s) not in {a.base}"
        elif branch_age(name) < a.min_age:
            why = f"moved less than {a.min_age:g} h ago"
        if why:
            print(f"keep branch {name}: {why}")
            continue
        print(f"{act} branch {name}")
        if not a.dry_run:
            git("branch", "-D", name)  # -D: the local main may be behind origin/main
    return 0


if __name__ == "__main__":
    sys.exit(main())
