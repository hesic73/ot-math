// mathset-render: typeset LaTeX math to SVG.
//
//   mathset-render [options] 'latex' > out.svg
//   mathset-render --corpus tests/corpus --out out/ours   (renders every formula + index.json)
#include "mathset/mathset.h"
#include "mathset/svg.h"

#include <chrono>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>

namespace fs = std::filesystem;

static void usage()
{
    std::cerr << "usage: mathset-render [--inline] [--font PATH] [--px N] [--debug] [--diag] 'latex' > out.svg\n"
                 "       mathset-render --corpus DIR --out DIR [--filter STEM] [--font PATH]\n"
                 "       mathset-render --dump 'latex'   (print the parse tree)\n";
}

static std::string jsonEscape(const std::string &s)
{
    std::string o;
    for (unsigned char c : s) {
        switch (c) {
        case '"': o += "\\\""; break;
        case '\\': o += "\\\\"; break;
        case '\n': o += "\\n"; break;
        case '\t': o += "\\t"; break;
        default:
            if (c < 0x20) {
                char buf[8];
                std::snprintf(buf, sizeof buf, "\\u%04x", c);
                o += buf;
            } else {
                o += static_cast<char>(c);
            }
        }
    }
    return o;
}

static int renderCorpus(const mathset::FontSet &fonts, const std::string &corpus, const std::string &outDir,
                        const std::string &filter, double px)
{
    fs::create_directories(outDir);
    std::vector<fs::path> files;
    for (const auto &e : fs::directory_iterator(corpus))
        if (e.path().extension() == ".txt") files.push_back(e.path());
    std::sort(files.begin(), files.end());
    std::ostringstream index;
    index << "[\n";
    bool first = true;
    int count = 0;
    for (const auto &file : files) {
        const std::string stem = file.stem().string();
        if (!filter.empty() && stem != filter) continue;
        std::ifstream in(file);
        std::string line;
        int lineNo = 0, n = 0;
        while (std::getline(in, line)) {
            ++lineNo;
            if (line.empty() || line[0] == '#') continue;
            bool display = true;
            if (line.rfind("@inline ", 0) == 0) {
                display = false;
                line = line.substr(8);
            }
            ++n;
            char id[256];
            std::snprintf(id, sizeof id, "%s-%03d", stem.c_str(), n);
            mathset::TypesetOptions opt;
            opt.display = display;
            auto t0 = std::chrono::steady_clock::now();
            mathset::Formula f = mathset::typeset(fonts, line, opt);
            auto ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
            mathset::SvgOptions so;
            so.pixelsPerEm = px;
            std::ofstream(fs::path(outDir) / (std::string(id) + ".svg")) << mathset::toSvg(fonts, f, so);
            std::string err;
            for (const auto &d : f.diagnostics)
                if (d.severity != mathset::Diagnostic::Severity::Warning) {
                    err = d.message;
                    break;
                }
            if (!first) index << ",\n";
            first = false;
            index << "  {\"id\": \"" << id << "\", \"file\": \"" << stem << ".txt\", \"line\": " << lineNo
                  << ", \"tex\": \"" << jsonEscape(line) << "\", \"display\": " << (display ? "true" : "false")
                  << ", \"ok\": " << (err.empty() ? "true" : "false") << ", \"error\": "
                  << (err.empty() ? "null" : "\"" + jsonEscape(err) + "\"") << ", \"width\": " << f.list.width
                  << ", \"height\": " << f.list.height << ", \"depth\": " << f.list.depth << ", \"ms\": " << ms
                  << "}";
            ++count;
        }
    }
    index << "\n]\n";
    std::ofstream(fs::path(outDir) / "index.json") << index.str();
    std::cerr << "rendered " << count << " formulas to " << outDir << "\n";
    return 0;
}

int main(int argc, char **argv)
{
    bool display = true, debug = false, diag = false, dumpTree = false;
    double px = 40;
    std::string font, latex, corpus, outDir, filter;
    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i];
        auto next = [&]() -> std::string {
            if (i + 1 >= argc) {
                usage();
                std::exit(2);
            }
            return argv[++i];
        };
        if (a == "--inline") display = false;
        else if (a == "--font") font = next();
        else if (a == "--px") px = std::atof(next().c_str());
        else if (a == "--debug") debug = true;
        else if (a == "--diag") diag = true;
        else if (a == "--dump") dumpTree = true;
        else if (a == "--corpus") corpus = next();
        else if (a == "--out") outDir = next();
        else if (a == "--filter") filter = next();
        else if (a == "-h" || a == "--help") {
            usage();
            return 0;
        } else latex = a;
    }
    if (dumpTree) {
        mathset::ParseResult r = mathset::parse(latex);
        std::cout << mathset::dump(*r.root) << "\n";
        if (r.tag) std::cout << "tag: " << mathset::dump(*r.tag) << "\n";
        for (const auto &d : r.diagnostics) std::cerr << "diagnostic: " << d.message << "\n";
        return 0;
    }
    mathset::FontConfig cfg;
    cfg.mathFont = font;
    std::string error;
    auto fonts = mathset::FontSet::load(cfg, &error);
    if (!fonts) {
        std::cerr << "mathset-render: " << error << "\n";
        return 1;
    }
    if (!corpus.empty()) {
        if (outDir.empty()) {
            usage();
            return 2;
        }
        return renderCorpus(*fonts, corpus, outDir, filter, px);
    }
    if (latex.empty()) {
        usage();
        return 2;
    }
    mathset::TypesetOptions opt;
    opt.display = display;
    mathset::Formula f = mathset::typeset(*fonts, latex, opt);
    mathset::SvgOptions so;
    so.pixelsPerEm = px;
    so.debugBoxes = debug;
    std::cout << mathset::toSvg(*fonts, f, so);
    if (diag) {
        std::cerr << "width " << f.list.width << " height " << f.list.height << " depth " << f.list.depth << " em\n";
        for (const auto &d : f.diagnostics) std::cerr << "diagnostic: " << d.message << "\n";
    }
    return 0;
}
