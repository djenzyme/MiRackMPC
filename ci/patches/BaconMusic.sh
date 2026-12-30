# PolyGnome left out: can loop forever and freeze miRack (its clock ratios multiplied to 0; also on a PC).
sed -i '/addModel( modelPolyGnome );/d' src/BaconPlugs.cpp
! grep -q 'addModel( modelPolyGnome )' src/BaconPlugs.cpp
