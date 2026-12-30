# Indra's Net left out: crashes when it is opened (32-bit test, every time).
sed -i '/addModel(modelIndra);/d' src/qwelk.cpp
! grep -q 'addModel(modelIndra)' src/qwelk.cpp
