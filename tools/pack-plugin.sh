#!/usr/bin/env bash
# Pack a plugin folder into a .knl with Hundekraft's packer. Run inside WSL (tools/build.sh calls it for you).
#   tools/pack-plugin.sh <kennel dir of the matching Hundekraft source> <plugin dir> <out.knl>
# The packer wants the folder named after the plugin's id, so a copy is packed from a temporary folder of that name.
set -euo pipefail
export PATH="$HOME/bfin/bin:$PATH"
kennel="$1"; plugin="$(realpath "$2")"; out="$(realpath -m "$3")"
id="$(sed -n 's/.*"name": *"\([^"]*\)".*/\1/p' "$plugin/plugin.json" | head -1)"
stage="$(mktemp -d)"; trap 'rm -rf "$stage"' EXIT
cp -r "$plugin" "$stage/$id"
mkdir -p "$(dirname "$out")"
(cd "$kennel" && python3 tools/kennel/pack.py "$stage/$id" -o "$out")
# plugin.json "upgrades_from" (our core vp15+): the stock packer leaves it out, so it is added here (extension tag 8)
old="$(python3 -c 'import json,sys; print(json.load(open(sys.argv[1])).get("upgrades_from") or "")' "$plugin/plugin.json")"
if [ -n "$old" ]; then python3 "$(dirname "$(realpath "$0")")/knl_upgrades_from.py" "$out" "$old"; fi
