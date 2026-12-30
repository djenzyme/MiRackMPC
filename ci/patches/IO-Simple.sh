# IO-Clock left out: crashes when its settings are saved, so saving or closing a patch with it would lose the patch (also on a PC).
sed -i '/addModel(modelClock);/d' src/Simple.cpp
! grep -q 'addModel(modelClock);' src/Simple.cpp
