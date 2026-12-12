#!/usr/bin/env python3
"""Push the current commit to GitHub via the REST API.

Fallback for when ssh-agent refuses to sign (gpg-agent locked) or
github.com / github.com:22 is unreachable while api.github.com still works.
It rebuilds the exact same commit object from local git data, so the new
remote SHA is identical to HEAD and local history stays clean.

Usage: scripts/push.py [branch]      (default: dev-core)
"""
import base64
import json
import os
import subprocess
import sys
import urllib.error
import urllib.request

REPO = "Jianyin-Li/Netease-Music-Player"
BRANCH = sys.argv[1] if len(sys.argv) > 1 else "dev-core"
TOKEN = subprocess.check_output(["gh", "auth", "token"], text=True).strip()


def api(method, path, body=None):
    data = json.dumps(body).encode() if body is not None else None
    req = urllib.request.Request(
        "https://api.github.com" + path,
        method=method,
        data=data,
        headers={
            "Authorization": "Bearer " + TOKEN,
            "Accept": "application/vnd.github+json",
            "User-Agent": "nmp-api-push",
            "Content-Type": "application/json",
        },
    )
    try:
        with urllib.request.urlopen(req, timeout=120) as response:
            return json.load(response)
    except urllib.error.HTTPError as error:
        print(error.read().decode()[:1000], file=sys.stderr)
        raise


def git(*args):
    return subprocess.check_output(["git", *args])


root = git("rev-parse", "--show-toplevel").decode().strip()
os.chdir(root)
head = git("rev-parse", "HEAD").decode().strip()

remote = api("GET", f"/repos/{REPO}/git/ref/heads/{BRANCH}")["object"]["sha"]
if remote == head:
    print("already up to date")
    sys.exit(0)

raw = git("cat-file", "commit", "HEAD").decode("utf-8")
header, message = raw.split("\n\n", 1)
fields = {}
parents = []
for line in header.split("\n"):
    if line.startswith(" "):  # continuation line
        continue
    key, _, value = line.partition(" ")
    if key == "parent":
        parents.append(value)
    else:
        fields[key] = value

if parents != [remote]:
    print(f"refusing: local parent(s) {parents} != remote {remote}", file=sys.stderr)
    print("(remote moved; run git fetch --all or pull --rebase first)", file=sys.stderr)
    sys.exit(2)

# Commits that touch workflow files need the `workflow` token scope; the API
# answers 404 for the ref update without it. Fail early with a clear message.
changed = git("diff-tree", "-r", "--no-commit-id", "--name-only", head).decode().split()
if any(path.startswith(".github/workflows/") for path in changed):
    print("warning: this commit changes workflows; the token needs `workflow` scope",
          file=sys.stderr)


def split_identity(value):
    import datetime

    name_email, stamp, zone = value.rsplit(" ", 2)
    name, _, email = name_email.partition(" <")
    sign = 1 if zone[0] == "+" else -1
    offset = datetime.timedelta(hours=int(zone[1:3]), minutes=int(zone[3:5])) * sign
    date = datetime.datetime.fromtimestamp(int(stamp), datetime.timezone(offset))
    return {"name": name, "email": email.rstrip(">"), "date": date.isoformat()}


entries = []
for record in git("ls-tree", "-r", "-z", "HEAD").decode("utf-8", "surrogateescape").split("\0"):
    if not record:
        continue
    meta, path = record.split("\t", 1)
    mode, kind, sha = meta.split(" ")
    entries.append((path, mode, kind, sha))

uploaded = {}
for path, mode, kind, sha in entries:
    if kind != "blob" or sha in uploaded:
        continue
    content = git("cat-file", "blob", sha)
    blob = api("POST", f"/repos/{REPO}/git/blobs",
               {"content": base64.b64encode(content).decode(), "encoding": "base64"})
    assert blob["sha"] == sha, f"blob mismatch for {path}"
    uploaded[sha] = blob["sha"]


def build_tree(prefix, items):
    leaves, subdirs = [], {}
    for path, mode, kind, sha in items:
        rel = path[len(prefix) + 1:] if prefix else path
        if "/" in rel:
            head_dir, _ = rel.split("/", 1)
            subdirs.setdefault(head_dir, []).append((path, mode, kind, sha))
        else:
            leaves.append({"path": rel, "mode": mode,
                           "type": "commit" if kind == "commit" else "blob", "sha": sha})
    for name, sub in subdirs.items():
        child = build_tree(f"{prefix}/{name}" if prefix else name, sub)
        leaves.append({"path": name, "mode": "040000", "type": "tree", "sha": child})
    return api("POST", f"/repos/{REPO}/git/trees", {"tree": leaves})["sha"]


tree = build_tree("", entries)
assert tree == fields["tree"], f"tree mismatch: {tree} != {fields['tree']}"

commit = api("POST", f"/repos/{REPO}/git/commits", {
    "message": message,
    "tree": tree,
    "parents": parents,
    "author": split_identity(fields["author"]),
    "committer": split_identity(fields["committer"]),
})
print(f"remote commit {commit['sha']} (local {head})")
assert commit["sha"] == head, "commit SHA mismatch; refusing to update ref"

api("PATCH", f"/repos/{REPO}/git/refs/heads/{BRANCH}",
    {"sha": commit["sha"], "force": False})
print(f"pushed {BRANCH}")
