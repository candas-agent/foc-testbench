#!/usr/bin/env python3
"""Test-log entries of one or more simplefoc-work issues, and entries not yet reported in the issue body.

  python tools/testlog.py 69            all entries that cite #69 (heading or text), oldest first
  python tools/testlog.py 69 67 --list  headings only
  python tools/testlog.py 69 --since 2026-12-13
  python tools/testlog.py 69 --branches also the entries only on remote branches (claude/project-thread-*, not
                                        merged into main): marked [branch <name>]
  python tools/testlog.py 69 --check    entries not reported in the issue body (needs gh; exit code 1 if any).
                                        Reported = the body cites the commit that added the entry ("test-log <sha>");
                                        without git history, the entry date (dd/mm or ISO) is enough. Default
                                        --since 2026-12-15 for --check (rule start). Branch entries always count.

Reads docs/test-log.md and the archived months docs/test-log/*.md. An entry is a "## " section with its "###"
subsections. A reference is "#N" or "simplefoc-work#N" (not "simplefoc#N", "Candas1#N": other repos).
"""
import argparse, glob, json, os, re, subprocess, sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
REPO = "Candas1/simplefoc-work"
DATE = re.compile(r"(\d{4})-(\d{2})-(\d{2})")


def git(*a):
    r = subprocess.run(["git", "-C", ROOT, *a], capture_output=True, text=True, encoding="utf-8")
    return r.stdout if r.returncode == 0 else ""


def parse(text, src):
    out, cur = [], None
    for line in text.splitlines():
        if line.startswith("## "):
            m = DATE.search(line)
            cur = {"file": src, "head": line[3:].strip(), "lines": [], "date": m.group(0) if m else ""}
            out.append(cur)
        elif cur is not None:
            cur["lines"].append(line)
    return [e for e in out if e["date"]]  # skips Summary / Setup sections without a date


def entries(branches=False):
    out = []
    for path in sorted(glob.glob(os.path.join(ROOT, "docs", "test-log", "*.md"))) + [os.path.join(ROOT, "docs", "test-log.md")]:
        with open(path, encoding="utf-8") as f:
            out += parse(f.read(), os.path.relpath(path, ROOT))
    if branches:
        seen = {e["head"] for e in out}
        git("fetch", "-q", "origin", "+refs/heads/*:refs/remotes/origin/*")
        for ref in git("for-each-ref", "--format=%(refname:short)", "refs/remotes/origin").split():
            if ref in ("origin/main", "origin/HEAD", "origin"):
                continue
            for e in parse(git("show", f"{ref}:docs/test-log.md"), f"branch {ref[7:]}"):
                if e["head"] not in seen:
                    seen.add(e["head"]); out.append(e)
    return out


def added_in(e):
    """Short sha of the commit that added the entry heading (any branch), or '' without history."""
    shas = git("log", "--all", "--format=%h", "--abbrev=7", "-S", "## " + e["head"], "--", "docs/test-log.md").split()
    return shas[-1] if shas else ""


def cites(e, n):
    pat = re.compile(rf"(?:^|[\s(\[,;/]|simplefoc-work)#{n}(?!\d)")
    return any(pat.search(t) and not re.search(rf"(?:simplefoc|Candas1|candas-agent/[\w-]+)#{n}(?!\d)", t)
               for t in [e["head"], *e["lines"]] if f"#{n}" in t)


def body_of(n):
    r = subprocess.run(["gh", "api", f"repos/{REPO}/issues/{n}", "--jq", ".body"],
                       capture_output=True, text=True, encoding="utf-8")
    if r.returncode:
        sys.exit(f"gh: {r.stderr.strip()}")
    return r.stdout


def mentioned(date, body):
    y, m, d = date.split("-")
    return any(s in body for s in (date, f"{int(d)}/{m}", f"{d}/{m}", f"{int(d)}/{int(m)}"))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("issues", type=int, nargs="+")
    ap.add_argument("--since", default="")
    ap.add_argument("--list", action="store_true")
    ap.add_argument("--check", action="store_true")
    ap.add_argument("--branches", action="store_true")
    a = ap.parse_args()
    if a.check and not a.since:
        a.since = "2026-12-15"
    sel = [e for e in entries(a.branches or a.check) if e["date"] >= a.since and any(cites(e, n) for n in a.issues)]
    sel.sort(key=lambda e: e["date"])
    if a.check:
        missing = []
        for n in a.issues:
            body = body_of(n)
            for e in sel:
                if not cites(e, n):
                    continue
                if e["file"].startswith("branch "):
                    missing.append((n, e, f"only on {e['file']}: merge it into main"))
                    continue
                sha = added_in(e)
                if (sha and sha not in body) or (not sha and not mentioned(e["date"], body)):
                    missing.append((n, e, f"not in the body (cite test-log {sha or e['date']})"))
        for n, e, why in missing:
            print(f"#{n}: {why}: {e['head'][:100]}")
        sys.exit(1 if missing else 0)
    for e in sel:
        print(f"## {e['head']}   [{e['file']}]" if e["file"].startswith("branch") or a.list else f"## {e['head']}")
        if not a.list:
            print("\n".join(e["lines"]).strip() + "\n")


if __name__ == "__main__":
    main()
