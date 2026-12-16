# PATH_MAX lives in <limits.h>, which newer toolchains no longer include implicitly.
sed -i '1i #include <limits.h>' src/EssEff.cpp
