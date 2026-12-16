# Newer compilers no longer pull in <cstdint> and <iterator> implicitly.
sed -i '0,/#include <string>/s//#include <string>\n#include <cstdint>/' src/TSOSCCommon.hpp
sed -i '1i #include <iterator>' src/TSTextField.cpp
