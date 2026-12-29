# printf, fflush and stdout live in <cstdio>, which these files don't include themselves.
sed -i '1i #include <cstdio>' src/OSCServer.cpp src/MdnsServer.cpp
