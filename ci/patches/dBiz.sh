# Bene and its relatives: a gate on the pad input with X or Y outside 1-4 (or not connected) wrote outside the module's memory.
sed -i -E 's/round\(inputs\[([XY]_PAD)\]\.value\)/clamp((int) round(inputs[\1].value), 1, 4)/' src/Bene*.cpp
! grep -qE 'pad = round\(inputs\[[XY]_PAD\]' src/Bene*.cpp
