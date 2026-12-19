#!/usr/bin/env bash
# Import the nix-cache artifact of the latest successful nix-build run for
# HEAD, so a rebuild finds the finished app in the store. Optional argument:
# a run id to import instead.
set -euo pipefail

repo_root=$(cd "$(dirname "$0")/.." && pwd)
cd "$repo_root"
rev=$(git rev-parse HEAD)

run=${1:-$(gh run list --workflow nix-build --commit "$rev" --limit 10 \
  --json databaseId,conclusion \
  --jq 'map(select(.conclusion == "success"))[0].databaseId // empty')}

if [ -z "${run:-}" ]; then
  echo "No successful nix-build run for $rev" >&2
  exit 1
fi

tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT

gh run download "$run" --name nix-cache --dir "$tmp"
dump="$tmp/nix-cache.dump"

# Untrusted users cannot add unsigned paths, so fall back to root.
trusted=$(nix config show trusted-users 2>/dev/null || true)
if [[ " $trusted " == *" $(id -un) "* ]]; then
  nix-store --import < "$dump"
else
  sudo nix-store --import < "$dump"
fi

echo "Imported the app closure; nixos-rebuild can reuse it."
