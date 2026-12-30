# Presetovnik: a preset CV below 0 V or above 10 V selected a preset that doesn't exist and read or wrote outside its memory.
sed -i 's/if (preset == -1) preset = 0;/if (preset < 0) preset = 0; if (preset > 9) preset = 9;/' src/Presetovnik/Presetovnik.cpp
grep -q 'preset > 9' src/Presetovnik/Presetovnik.cpp
