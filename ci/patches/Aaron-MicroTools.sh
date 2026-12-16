# Record 16-bit WAV by default (loads on every MPC); 8-bit and 32-bit float stay in the module's menu.
sed -i 's/SampleFmt format = SampleFmt::FLOAT_32;/SampleFmt format = SampleFmt::PCM_S16;/' src/Recorder.cpp
grep -q 'SampleFmt format = SampleFmt::PCM_S16;' src/Recorder.cpp
