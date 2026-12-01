// pugixml and miniz, for standalone builds of the mscz library (the
// converter tool and tests). In the app, Verovio's library already defines
// them (src/pugi/pugixml.cpp and filereader.cpp, which includes
// zip_file.hpp); compiling them again there would define them twice.
#include <cstring>

#include "pugixml.cpp"
#include "zip_file.hpp"
