#!/usr/bin/env python3
"""A stand-in for `gh` in tools/land's tests: pull requests over a local bare
origin, with statuses and check runs from a JSON state file ($FAKE_GH_STATE)."""

import json
import os
import subprocess
import sys
import tempfile

STATE = os.environ["FAKE_GH_STATE"]


def load():
    with open(STATE) as f:
        return json.load(f)


def save(s):
    with open(STATE, "w") as f:
        json.dump(s, f)


def git(*a, cwd=None):
    return subprocess.run(["git", *a], cwd=cwd, check=True, capture_output=True, text=True).stdout.strip()


def head_of(s, pr):
    return git("--git-dir", s["origin"], "rev-parse", f"refs/pull/{pr['number']}/head")


def find(s, arg):
    for pr in s["prs"]:
        if str(pr["number"]) == arg or pr["branch"] == arg:
            return pr
    sys.exit(f"no pull request {arg}")


def main(argv):
    s = load()
    if argv[:2] == ["pr", "view"]:
        pr = find(s, argv[2])
        print(json.dumps({"number": pr["number"], "headRefOid": head_of(s, pr), "headRefName": pr["branch"],
                          "state": pr["state"], "isDraft": False, "baseRefName": "main", "url": "x"}))
    elif argv[0] == "api":
        path = argv[1]
        sha = path.split("/commits/")[1].split("/")[0]
        if path.endswith("/status"):
            print(json.dumps({"statuses": [{"context": c, "state": st}
                                           for c, st in s["statuses"].get(sha, {}).items()]}))
        elif "/check-runs" in path:
            # a name's conclusion, or its runs' one after another
            print(json.dumps({"check_runs": [{"name": n, "status": "completed", "conclusion": c, "started_at": f"t{i}"}
                                             for n, of in s["checks"].get(sha, {}).items()
                                             for i, c in enumerate([of] if isinstance(of, str) else of)]}))
        else:
            sys.exit(f"fake gh: unsupported api {path}")
    elif argv[:2] == ["pr", "comment"]:
        s["comments"].append([argv[2], argv[argv.index("--body") + 1]])
        save(s)
    elif argv[:2] == ["pr", "merge"]:
        pr = find(s, argv[2])
        assert "--merge" in argv
        want = argv[argv.index("--match-head-commit") + 1]
        if head_of(s, pr) != want:
            sys.exit("head moved")
        subject = argv[argv.index("--subject") + 1]
        s.setdefault("bodies", []).append(argv[argv.index("--body") + 1])
        with tempfile.TemporaryDirectory() as tmp:
            git("clone", "-q", s["origin"], tmp)
            git("config", "user.email", "m@example.invalid", cwd=tmp)
            git("config", "user.name", "m", cwd=tmp)
            if s.get("between"):  # a writer that pushes just before the merge
                with open(os.path.join(tmp, s["between"]), "a") as f:
                    f.write("theirs\n")
                git("commit", "-q", "-a", "-m", "between", cwd=tmp)
            git("fetch", "-q", "origin", f"refs/pull/{pr['number']}/head", cwd=tmp)
            git("merge", "-q", "--no-ff", "-m", subject, want, cwd=tmp)
            git("push", "-q", "origin", "main", cwd=tmp)
        pr["state"] = "MERGED"
        save(s)
    else:
        sys.exit(f"fake gh: unsupported {argv}")


main(sys.argv[1:])
