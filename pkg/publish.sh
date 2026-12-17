#!/bin/bash
# publish.sh REPO_DIR: the packages and their INDEX up to the project's
# GitHub release "packages" (made if it isn't there), replacing what's there
# by the same names -- nugpkg's default source. Needs gh, logged in.
set -e
cd "$(dirname "$0")/.."
D=${1:-pkg/build/repo}
[ -f "$D/INDEX" ] || { echo "no $D/INDEX: pkg/make-pkgs.py $D first" >&2; exit 1; }
if ! gh release view packages >/dev/null 2>&1; then
  gh release create packages --title "Packages (nugpkg)" \
    --notes "Packages for nugpkg (Nugget Linux on the 68030 Macs): its INDEX and the packages it lists. See pkg/README.md."
fi
gh release upload packages "$D"/INDEX "$D"/*.nugpkg --clobber
gh release view packages --json assets --jq '.assets[] | "\(.name)  \(.size)"'
