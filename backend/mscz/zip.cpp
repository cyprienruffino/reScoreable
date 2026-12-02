// Minimal zip archives for .mscz: deflate via miniz, which Verovio bundles
// (third_party/verovio/include/zip/zip_file.hpp). Only the three miniz
// functions below are used, declared here so that this file doesn't compile
// a second copy of miniz; the definitions come from Verovio's library, or
// from miniz_impl.cpp in standalone builds.
#include "mscz.h"

#include <cctype>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <fstream>
#include <sstream>
#include <vector>

extern "C" {
unsigned long mz_crc32(unsigned long crc, const unsigned char *ptr, size_t buf_len);
void *tdefl_compress_mem_to_heap(const void *pSrc_buf, size_t src_buf_len, size_t *pOut_len, int flags);
void *tinfl_decompress_mem_to_heap(const void *pSrc_buf, size_t src_buf_len, size_t *pOut_len, int flags);
void mz_free(void *p);
}

namespace mscz {

namespace {

const int kDeflateProbes = 128; // TDEFL_DEFAULT_MAX_PROBES: raw deflate, default level

void put16(std::string &s, uint32_t v)
{
    s += char(v & 0xff);
    s += char((v >> 8) & 0xff);
}

void put32(std::string &s, uint32_t v)
{
    put16(s, v & 0xffff);
    put16(s, v >> 16);
}

uint32_t get16(const std::string &s, size_t p) { return uint8_t(s[p]) | (uint32_t(uint8_t(s[p + 1])) << 8); }
uint32_t get32(const std::string &s, size_t p) { return get16(s, p) | (get16(s, p + 2) << 16); }

struct Entry {
    std::string name, data;
};

bool buildZip(std::string *out, const std::vector<Entry> &entries, std::string *error)
{
    std::time_t now = std::time(nullptr);
    std::tm tm{};
#ifdef _WIN32
    localtime_s(&tm, &now);
#else
    localtime_r(&now, &tm);
#endif
    uint32_t dosTime = (tm.tm_hour << 11) | (tm.tm_min << 5) | (tm.tm_sec / 2);
    uint32_t dosDate = ((tm.tm_year > 80 ? tm.tm_year - 80 : 0) << 9) | ((tm.tm_mon + 1) << 5) | tm.tm_mday;
    std::string zip, central;
    for (const Entry &e : entries) {
        size_t clen = 0;
        void *c = tdefl_compress_mem_to_heap(e.data.data(), e.data.size(), &clen, kDeflateProbes);
        if (!c && !e.data.empty()) {
            *error = "compression failed";
            return false;
        }
        std::string comp = c ? std::string(static_cast<const char *>(c), clen) : std::string();
        if (c) mz_free(c);
        uint16_t method = 8;
        if (comp.size() >= e.data.size()) { // incompressible: store
            comp = e.data;
            method = 0;
        }
        uint32_t crc = uint32_t(mz_crc32(0, reinterpret_cast<const unsigned char *>(e.data.data()), e.data.size()));
        if (zip.size() > 0xffffff00u || e.data.size() > 0xffffff00u) {
            *error = "score too large for a zip archive";
            return false;
        }
        uint32_t offset = uint32_t(zip.size());
        const uint16_t flags = 0x0800; // UTF-8 names
        put32(zip, 0x04034b50);
        put16(zip, 20);
        put16(zip, flags);
        put16(zip, method);
        put16(zip, dosTime);
        put16(zip, dosDate);
        put32(zip, crc);
        put32(zip, uint32_t(comp.size()));
        put32(zip, uint32_t(e.data.size()));
        put16(zip, uint32_t(e.name.size()));
        put16(zip, 0);
        zip += e.name;
        zip += comp;

        put32(central, 0x02014b50);
        put16(central, 0x0314); // made by: unix, 2.0
        put16(central, 20);
        put16(central, flags);
        put16(central, method);
        put16(central, dosTime);
        put16(central, dosDate);
        put32(central, crc);
        put32(central, uint32_t(comp.size()));
        put32(central, uint32_t(e.data.size()));
        put16(central, uint32_t(e.name.size()));
        put16(central, 0); // extra
        put16(central, 0); // comment
        put16(central, 0); // disk
        put16(central, 0); // internal attributes
        put32(central, 0100644u << 16); // external attributes: -rw-r--r--
        put32(central, offset);
        central += e.name;
    }
    uint32_t cdOffset = uint32_t(zip.size());
    zip += central;
    put32(zip, 0x06054b50);
    put16(zip, 0);
    put16(zip, 0);
    put16(zip, uint32_t(entries.size()));
    put16(zip, uint32_t(entries.size()));
    put32(zip, uint32_t(central.size()));
    put32(zip, cdOffset);
    put16(zip, 0);
    *out = std::move(zip);
    return true;
}

bool readZip(const std::string &zip, std::vector<Entry> *entries, bool withData, std::string *error)
{
    if (zip.size() < 22) {
        *error = "not a zip archive";
        return false;
    }
    size_t eocd = std::string::npos;
    size_t stop = zip.size() > 22 + 65535 ? zip.size() - 22 - 65535 : 0;
    for (size_t p = zip.size() - 22 + 1; p-- > stop;)
        if (get32(zip, p) == 0x06054b50) {
            eocd = p;
            break;
        }
    if (eocd == std::string::npos) {
        *error = "not a zip archive";
        return false;
    }
    uint32_t count = get16(zip, eocd + 10);
    uint32_t cdOffset = get32(zip, eocd + 16);
    if (cdOffset == 0xffffffffu || count == 0xffff) {
        *error = "Zip64 archives are not supported";
        return false;
    }
    size_t p = cdOffset;
    for (uint32_t i = 0; i < count; ++i) {
        if (p + 46 > zip.size() || get32(zip, p) != 0x02014b50) {
            *error = "corrupt zip central directory";
            return false;
        }
        uint32_t flags = get16(zip, p + 8);
        uint32_t method = get16(zip, p + 10);
        uint32_t crc = get32(zip, p + 16);
        uint32_t csize = get32(zip, p + 20);
        uint32_t usize = get32(zip, p + 24);
        uint32_t nlen = get16(zip, p + 28), xlen = get16(zip, p + 30), clen = get16(zip, p + 32);
        uint32_t local = get32(zip, p + 42);
        if (p + 46 + nlen > zip.size()) {
            *error = "corrupt zip central directory";
            return false;
        }
        Entry e;
        e.name = zip.substr(p + 46, nlen);
        p += 46 + nlen + xlen + clen;
        if (!withData) {
            entries->push_back(e);
            continue;
        }
        if (flags & 1) {
            *error = "encrypted zip entries are not supported";
            return false;
        }
        if (local + 30 > zip.size() || get32(zip, local) != 0x04034b50) {
            *error = "corrupt zip entry " + e.name;
            return false;
        }
        size_t data = local + 30 + get16(zip, local + 26) + get16(zip, local + 28);
        if (data + csize > zip.size()) {
            *error = "truncated zip entry " + e.name;
            return false;
        }
        if (method == 0) {
            e.data = zip.substr(data, csize);
        } else if (method == 8) {
            size_t outLen = 0;
            void *out = tinfl_decompress_mem_to_heap(zip.data() + data, csize, &outLen, 0);
            if (!out) {
                *error = "could not inflate zip entry " + e.name;
                return false;
            }
            e.data.assign(static_cast<const char *>(out), outLen);
            mz_free(out);
        } else {
            *error = "unsupported zip compression method " + std::to_string(method);
            return false;
        }
        if (e.data.size() != usize ||
            uint32_t(mz_crc32(0, reinterpret_cast<const unsigned char *>(e.data.data()), e.data.size())) != crc) {
            *error = "corrupt zip entry " + e.name + " (bad checksum)";
            return false;
        }
        entries->push_back(std::move(e));
    }
    return true;
}

bool endsWith(const std::string &s, const std::string &suffix)
{
    if (s.size() < suffix.size()) return false;
    for (size_t i = 0; i < suffix.size(); ++i)
        if (std::tolower((unsigned char)s[s.size() - suffix.size() + i]) != suffix[i]) return false;
    return true;
}

std::string xmlEscape(const std::string &s)
{
    std::string o;
    for (char c : s) {
        switch (c) {
        case '&': o += "&amp;"; break;
        case '<': o += "&lt;"; break;
        case '>': o += "&gt;"; break;
        case '"': o += "&quot;"; break;
        default: o += c;
        }
    }
    return o;
}

} // namespace

bool writeMsczBytes(std::string *zip, const std::string &mscxName, const std::string &mscx, std::string *error)
{
    std::string name = mscxName.empty() ? "score.mscx" : mscxName;
    std::string container = "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
                            "<container>\n"
                            "  <rootfiles>\n"
                            "    <rootfile full-path=\"" +
                            xmlEscape(name) +
                            "\"/>\n"
                            "  </rootfiles>\n"
                            "</container>\n";
    std::string err;
    if (!buildZip(zip, {{name, mscx}, {"META-INF/container.xml", container}}, &err)) {
        if (error) *error = err;
        return false;
    }
    return true;
}

bool readMsczBytes(const std::string &zip, std::string *mscx, std::string *error)
{
    std::string err;
    std::vector<Entry> all;
    if (!readZip(zip, &all, true, &err)) {
        if (error) *error = err;
        return false;
    }
    // MuseScore 3 lists the score first in META-INF/container.xml; MuseScore 4
    // keeps it at the root of the archive.
    std::string root;
    for (const Entry &e : all)
        if (e.name == "META-INF/container.xml") {
            size_t p = e.data.find("full-path=\"");
            while (p != std::string::npos) {
                size_t b = p + 11, q = e.data.find('"', b);
                if (q == std::string::npos) break;
                std::string path = e.data.substr(b, q - b);
                if (endsWith(path, ".mscx")) {
                    root = path;
                    break;
                }
                p = e.data.find("full-path=\"", q);
            }
        }
    const Entry *found = nullptr;
    for (const Entry &e : all)
        if (!root.empty() && e.name == root) found = &e;
    if (!found)
        for (const Entry &e : all)
            if (endsWith(e.name, ".mscx") && e.name.find('/') == std::string::npos) {
                found = &e;
                break;
            }
    if (!found)
        for (const Entry &e : all)
            if (endsWith(e.name, ".mscx")) {
                found = &e;
                break;
            }
    if (!found) {
        if (error) *error = "no .mscx score in the archive";
        return false;
    }
    *mscx = found->data;
    return true;
}

static bool readFile(const std::string &path, std::string *data, std::string *error)
{
    std::ifstream f(path, std::ios::binary);
    if (!f) {
        if (error) *error = "cannot open " + path;
        return false;
    }
    std::ostringstream os;
    os << f.rdbuf();
    *data = os.str();
    return true;
}

static bool writeFile(const std::string &path, const std::string &data, std::string *error)
{
    std::ofstream f(path, std::ios::binary | std::ios::trunc);
    if (!f || !f.write(data.data(), std::streamsize(data.size()))) {
        if (error) *error = "cannot write " + path;
        return false;
    }
    return true;
}

bool writeMscz(const std::string &path, const std::string &mscx, std::string *error)
{
    std::string base = path;
    size_t slash = base.find_last_of("/\\");
    if (slash != std::string::npos) base = base.substr(slash + 1);
    size_t dot = base.find_last_of('.');
    if (dot != std::string::npos && dot > 0) base = base.substr(0, dot);
    if (base.empty()) base = "score";
    std::string zip;
    if (!writeMsczBytes(&zip, base + ".mscx", mscx, error)) return false;
    return writeFile(path, zip, error);
}

bool readMscz(const std::string &path, std::string *mscx, std::string *error)
{
    std::string zip;
    if (!readFile(path, &zip, error)) return false;
    return readMsczBytes(zip, mscx, error);
}

bool convertFile(const std::string &in, const std::string &out, std::string *error, const Options &options)
{
    std::string data, err;
    if (!readFile(in, &data, error)) return false;
    bool inMei = endsWith(in, ".mei") || endsWith(in, ".xml");
    if (inMei && endsWith(out, ".musicxml")) {
        const std::string xml = meiToMusicXml(data, &err);
        if (error) *error = err;
        std::string e2;
        if (xml.empty() || !writeFile(out, xml, &e2)) {
            if (error && !e2.empty()) *error = e2;
            return false;
        }
        return true;
    }
    if (inMei) {
        std::string mscx = meiToMscx(data, &err, options);
        if (error) *error = err;
        if (mscx.empty()) return false;
        std::string e2;
        bool ok = endsWith(out, ".mscx") ? writeFile(out, mscx, &e2) : writeMscz(out, mscx, &e2);
        if (!ok && error) *error = e2;
        return ok;
    }
    std::string mscx;
    if (endsWith(in, ".mscx")) mscx = data;
    else if (!readMsczBytes(data, &mscx, error)) return false;
    std::string mei = mscxToMei(mscx, &err);
    if (error) *error = err;
    if (mei.empty()) return false;
    std::string e2;
    if (!writeFile(out, mei, &e2)) {
        if (error) *error = e2;
        return false;
    }
    return true;
}

} // namespace mscz
