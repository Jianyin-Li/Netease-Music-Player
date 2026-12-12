#!/usr/bin/env bash
# Download the CI build artifacts into ~/Downloads.
#
# Usage: scripts/fetch-artifacts.sh [branch]
#
# Normally `gh run download` is enough. Some networks (notably CN) cannot
# complete the TLS handshake with the Azure blob host that serves Actions
# artifacts; then we fall back to a public mirror that can reach it.
set -euo pipefail

REPO=${REPO:-Jianyin-Li/Netease-Music-Player}
REF=${1:-dev-core}
DEST=${DEST:-$HOME/Downloads}

run_id=$(gh run list -R "$REPO" -b "$REF" -L 1 --json databaseId -q '.[0].databaseId')
sha=$(gh run view "$run_id" -R "$REPO" --json headSha -q .headSha)
out="$DEST/nmp-${sha:0:7}"

echo "run $run_id (${sha:0:7}) -> $out"
rm -rf "$out"
mkdir -p "$out"

if gh run download "$run_id" -R "$REPO" -D "$out" >/dev/null 2>&1; then
    find "$out" -maxdepth 3 -type f -printf '%p\n'
    exit 0
fi

echo "direct download failed, trying gh-proxy mirror" >&2

resolve() {
    curl -sS -D - -o /dev/null \
        -H "Authorization: Bearer $(gh auth token)" \
        "https://api.github.com/repos/$REPO/actions/artifacts/$1/zip" \
        | tr -d '\r' | awk 'tolower($1) == "location:" { print $2 }'
}

artifact=$(gh api "repos/$REPO/actions/runs/$run_id/artifacts" -q '.artifacts[0].id')
loc=$(resolve "$artifact")
zip="$out/artifact.zip"

for attempt in $(seq 1 15); do
    timeout 120 curl -sS -C - -o "$zip" "https://gh-proxy.com/$loc" || true
    if unzip -tq "$zip" >/dev/null 2>&1; then
        break
    fi
    # Signed URLs expire after a few minutes; ask for a fresh one.
    loc=$(resolve "$artifact")
    echo "retry $attempt" >&2
done

unzip -q "$zip" -d "$out"
rm -f "$zip"
find "$out" -maxdepth 3 -type f -printf '%p\n'
