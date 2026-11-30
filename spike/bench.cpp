// Times Verovio on the tablet: loading and laying out a score, rendering a
// page, a full relayout, an edit applied by reloading the MEI, and a layout of
// a few measures only.
//   bench <resource dir> <score.mei> [page width] [page height]
#include <chrono>
#include <cstdio>
#include <fstream>
#include <functional>
#include <regex>
#include <sstream>
#include <string>

#include <sys/resource.h>

#include "toolkit.h"

static double timed(const char *label, const std::function<void()> &work)
{
    const auto start = std::chrono::steady_clock::now();
    work();
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    std::printf("%-36s %8.1f ms\n", label, ms);
    return ms;
}

static long maxRssMb()
{
    rusage usage;
    getrusage(RUSAGE_SELF, &usage);
    return usage.ru_maxrss / 1024;
}

int main(int argc, char **argv)
{
    if (argc < 3) {
        std::fprintf(stderr, "usage: bench <resource dir> <score.mei> [page width] [page height]\n");
        return 1;
    }
    std::ifstream file(argv[2]);
    std::stringstream buffer;
    buffer << file.rdbuf();
    std::string mei = buffer.str();
    // Verovio units are tenths of a millimetre; A4 by default
    const std::string width = argc > 3 ? argv[3] : "2100";
    const std::string height = argc > 4 ? argv[4] : "2970";

    vrv::Toolkit toolkit(false);
    toolkit.SetResourcePath(argv[1]);
    toolkit.SetOptions("{\"pageWidth\": " + width + ", \"pageHeight\": " + height + ", \"font\": \"Leland\", \"svgViewBox\": true}");

    timed("load + layout", [&] { toolkit.LoadData(mei); });
    std::printf("%-36s %8d\n", "pages", toolkit.GetPageCount());
    std::string svg;
    timed("render page 1 to SVG", [&] { svg = toolkit.RenderToSVG(1); });
    std::printf("%-36s %8zu bytes\n", "page 1 SVG", svg.size());
    std::ofstream("page-1.svg") << svg;
    timed("render last page to SVG", [&] { svg = toolkit.RenderToSVG(toolkit.GetPageCount()); });
    timed("full relayout", [&] { toolkit.RedoLayout(); });
    timed("pitch-only relayout", [&] { toolkit.RedoPagePitchPosLayout(); });

    // An edit as the app would first do it: change one note, reload everything
    const std::string edited = std::regex_replace(mei, std::regex("pname=\"c\""), "pname=\"d\"", std::regex_constants::format_first_only);
    timed("edit: reload + layout", [&] { toolkit.LoadData(edited); });
    timed("edit: render page 1", [&] { svg = toolkit.RenderToSVG(1); });

    // Laying out a few measures only, as the editor could do around an edit
    timed("select measures 10-13", [&] { toolkit.Select("{\"measureRange\": \"10-13\"}"); });
    timed("layout of the selection", [&] { toolkit.RedoLayout(); });
    timed("render the selection", [&] { svg = toolkit.RenderToSVG(1); });

    std::printf("%-36s %8ld MB\n", "max RSS", maxRssMb());
    return 0;
}
