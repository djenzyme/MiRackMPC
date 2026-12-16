# SSE2NEON lacks the double-precision/convert intrinsics used here; a plain cast truncates the same way.
for f in $(grep -rl "_mm_cvtts[sd]_si32" --include=*.h . 2>/dev/null); do
    perl -0pi -e 's/auto x = _mm_load_s[sd]\(input\);\s*return _mm_cvtts[sd]_si32\(x\);/return (int)(*input);/g' "$f"
done
