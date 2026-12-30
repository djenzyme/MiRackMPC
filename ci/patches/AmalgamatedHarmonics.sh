# Arpeggiator Mk II, Arp31 and Arp32 all define Pattern, Arpeggio, NotePattern and so on, but not the same ones. The linker keeps only one of
# each; on 32-bit ARM their fields are in different places and Mk II crashed. In a namespace of its own, Mk II keeps its own versions.
f=src/ArpeggiatorMkII.cpp
perl -0pi -e 's/^struct Pattern \{/namespace {\nstruct Pattern {/m; s/^struct Arpeggiator2 : AHModule/} \/\/ namespace\n\nstruct Arpeggiator2 : AHModule/m' $f
[ "$(grep -c -e '^namespace {$' -e '^} // namespace$' $f)" = 2 ]
