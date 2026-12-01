// mscz-convert: MEI <-> MuseScore, by file extension.
//
//   mscz-convert in.mei out.mscz     (or out.mscx)
//   mscz-convert in.mscz out.mei     (or in.mscx)
//   mscz-convert --version 4.20 in.mei out.mscz   (museScore@version to write)
#include "mscz.h"

#include <cstdio>
#include <string>

int main(int argc, char **argv)
{
    mscz::Options options;
    int i = 1;
    for (; i < argc && argv[i][0] == '-'; ++i) {
        std::string a = argv[i];
        if (a == "--version" && i + 1 < argc) {
            options.museScoreVersion = argv[++i];
        } else if (a == "--program-version" && i + 1 < argc) {
            options.programVersion = argv[++i];
        } else {
            std::fprintf(stderr, "unknown option %s\n", argv[i]);
            return 2;
        }
    }
    if (argc - i != 2) {
        std::fprintf(stderr,
                     "usage: %s [--version 4.60] in.mei out.mscz|out.mscx\n"
                     "       %s in.mscz|in.mscx out.mei\n",
                     argv[0], argv[0]);
        return 2;
    }
    std::string error;
    bool ok = mscz::convertFile(argv[i], argv[i + 1], &error, options);
    if (!error.empty()) std::fprintf(stderr, "%s%s\n", ok ? "warning: " : "error: ", error.c_str());
    return ok ? 0 : 1;
}
