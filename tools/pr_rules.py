#!/usr/bin/env python3
"""Automatic part of the review rules of a SimpleFOC change (rules: simplefoc-work#152). Git only: nothing is compiled.

    python tools/pr_rules.py --repo ../Arduino-FOC --base origin/dev origin/fix/hall-missed-interrupt [more refs...]
    python tools/pr_rules.py --repo ../Arduino-FOC --base origin/dev --own origin/fix/...   # our branches: commit texts too

Prints only what a person has to look at; it never decides. "Same line elsewhere" lists the lines that the change removes
or replaces and that are still in the library at other places: the same defect may be left there.
"""
import argparse
import collections
import concurrent.futures
import re
import subprocess

MOTORS = ["BLDCMotor", "StepperMotor", "HybridStepperMotor"]
SOURCE = re.compile(r"\.(cpp|h|hpp|ino)$")
# a decimal constant without f: computed in double precision, slow on most boards
DOUBLE = re.compile(r"(?<![\w.])\d+\.\d*(?:[eE][-+]?\d+)?(?![\w.])")
STRING_OR_COMMENT = re.compile(r'"(?:\\.|[^"\\])*"|//.*|/\*.*?\*/')
MIN_LENGTH = 25  # shorter lines ("return 0;") are everywhere
MAX_PLACES = 8   # a line found at more places is an idiom, not a defect
MAX_LINES = 6    # big rewrites: show the first ones only


def git(repo, *args, ok=(0,)):
    r = subprocess.run(["git", "-C", repo, *args], capture_output=True, text=True, errors="replace")
    if r.returncode not in ok:
        raise SystemExit("git %s: %s" % (" ".join(args), r.stderr.strip()))
    return r.stdout


def changed_lines(diff):
    """{file: (removed, added)}"""
    files, name, header = collections.OrderedDict(), None, False
    for line in diff.splitlines():
        if line.startswith("diff --git "):
            header = True
            name = line.split(" b/")[-1]
            files[name] = ([], [])
        elif line.startswith("@@"):
            header = False
        elif not header and name and line[:1] in "-+" and line:
            files[name][line[0] == "+"].append(line[1:])
    return files


def same_line_elsewhere(repo, ref, files):
    found = []
    for name, (removed, added) in files.items():
        if not SOURCE.search(name) or not name.startswith("src/"):
            continue
        kept = {a.strip() for a in added}
        for text in dict.fromkeys(r.strip() for r in removed):
            if len(text) < MIN_LENGTH or text in kept or text.startswith(("//", "*", "/*", "#include")):
                continue
            out = git(repo, "grep", "-n", "-F", "-e", text, ref, "--", "src", ok=(0, 1))
            places = [":".join(p.split(":", 3)[1:3]) for p in out.splitlines()]
            if 0 < len(places) <= MAX_PLACES:
                found.append("%s  ->  %s" % (text[:90], ", ".join(places)))
    return found


def review(repo, base, ref, own):
    start = git(repo, "merge-base", base, ref).strip()
    files = changed_lines(git(repo, "diff", start, ref))
    notes = []
    commits = git(repo, "rev-list", "--no-merges", "%s..%s" % (start, ref)).split()
    if len(commits) != 1:
        notes.append("%d commits (one is expected)" % len(commits))
    merge = subprocess.run(["git", "-C", repo, "merge-tree", "--write-tree", base, ref], capture_output=True)
    if merge.returncode:
        notes.append("conflicts with %s" % base)
    if own:
        text = git(repo, "log", "--format=%an%n%ae%n%B", "%s..%s" % (start, ref))
        if re.search(r"claude|anthropic", text, re.I):
            notes.append("Claude in the author or the text of a commit")

    def size(*options):
        rows = git(repo, "diff", "--numstat", *options, start, ref).splitlines()
        return sum(int(n) for row in rows for n in row.split("\t")[:2] if n.isdigit())
    spaces = size() - size("-w")
    if spaces:
        notes.append("%d lines where only the spaces change" % spaces)
    added = [a for name, (_, new) in files.items() if SOURCE.search(name) for a in new]
    code = [STRING_OR_COMMENT.sub("", a) for a in added if not a.strip().startswith("*")]
    doubles = [c.strip() for c in code if DOUBLE.search(c)]
    if doubles:
        notes.append("constants without f: " + " | ".join(d[:70] for d in doubles[:3]))
    if any(re.search(r"\btemplate\s*<|enable_if", c) for c in code):
        notes.append("C++ template")
    touched = [m for m in MOTORS if any(re.search(r"/%s\.(cpp|h)$" % m, f) for f in files)]
    if touched and len(touched) < len(MOTORS):
        notes.append("%s changed, not %s: same defect there?" % (
            ", ".join(touched), ", ".join(m for m in MOTORS if m not in touched)))
    same = same_line_elsewhere(repo, ref, files)
    notes += ["same line elsewhere: " + s for s in same[:MAX_LINES]]
    if len(same) > MAX_LINES:
        notes.append("... and %d other lines" % (len(same) - MAX_LINES))
    lines = sum(len(r) + len(a) for r, a in files.values())
    return "%s: %d files, %d lines" % (ref, len(files), lines), notes


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("refs", nargs="+")
    p.add_argument("--repo", default=".")
    p.add_argument("--base", default="origin/dev")
    p.add_argument("--own", action="store_true", help="our branches: also check the author and text of the commits")
    a = p.parse_args()
    with concurrent.futures.ThreadPoolExecutor() as pool:
        results = list(pool.map(lambda ref: review(a.repo, a.base, ref, a.own), a.refs))
    for title, notes in results:
        print(title)
        for n in notes or ["nothing to look at"]:
            print("  - " + n)


if __name__ == "__main__":
    main()
