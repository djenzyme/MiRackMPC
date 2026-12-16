# Static constexpr members used by reference need C++17 (where they are implicitly inline);
# under C++11 they are left undefined and the plugin fails to load.
echo 'CXXFLAGS += -std=c++17' >> Makefile
