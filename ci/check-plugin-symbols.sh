#!/bin/bash
# Report module packs that would fail to load: symbols they need that neither miRack exports nor a
# system library provides (system symbols carry version tags such as GLIBC_2.17 or GLIBCXX_3.4).
# usage: ci/check-plugin-symbols.sh <miRack binary> <plugins dir> [file name, default plugin.so]
RACK=$1; PLUGINS=$2; SO=${3:-plugin.so}
readelf --dyn-syms -W "$RACK" | awk '$7 != "UND" && $8 {sub(/@.*/, "", $8); print $8}' | sort -u > /tmp/rack-exports.txt
bad=0
for so in "$PLUGINS"/*/"$SO"; do
	missing=$(readelf --dyn-syms -W "$so" | awk '$7 == "UND" && $5 != "WEAK" && $8 && $8 !~ /@/ {print $8}' | sort -u |
		comm -23 - /tmp/rack-exports.txt)
	if [ -n "$missing" ]; then
		echo "WILL NOT LOAD: $(basename "$(dirname "$so")"): $(echo $missing | cut -c1-300)"
		bad=$((bad+1))
	fi
done
echo "$bad pack(s) with unresolved symbols"
