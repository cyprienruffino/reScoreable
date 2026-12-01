#include "internal.h"

namespace mscz {

std::string meiToMscx(const std::string &mei, std::string *error, const Options &options)
{
    Score score;
    Warnings w;
    std::string err;
    if (!readMei(mei, &score, &w, &err)) {
        if (error) *error = err;
        return "";
    }
    std::string out = writeMscx(score, options, &w);
    if (error) *error = w.joined();
    return out;
}

std::string mscxToMei(const std::string &mscx, std::string *error)
{
    Score score;
    Warnings w;
    std::string err;
    if (!readMscx(mscx, &score, &w, &err)) {
        if (error) *error = err;
        return "";
    }
    std::string out = writeMei(score, &w);
    if (error) *error = w.joined();
    return out;
}

} // namespace mscz
