// Qt adapter tests: draws the corpus offscreen and compares a few formulas
// pixel-wise against the SVG writer (rendered by QSvgRenderer).
#include "mathset/mathset.h"
#include "mathset/qt/renderer.h"
#include "mathset/svg.h"

#include <QGuiApplication>
#include <QImage>
#include <QPainter>
#include <QSvgRenderer>

#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace fs = std::filesystem;

static int failures = 0;
#define EXPECT(cond, ...)                                  \
    do {                                                   \
        if (!(cond)) {                                     \
            ++failures;                                    \
            std::fprintf(stderr, "FAIL %s:%d: ", __FILE__, __LINE__); \
            std::fprintf(stderr, __VA_ARGS__);             \
            std::fprintf(stderr, "\n");                    \
        }                                                  \
    } while (0)

static QImage drawWithQt(const mathset::qt::Renderer &r, const mathset::Formula &f, double px, double pad, QSize size,
                         const QColor &color = Qt::black)
{
    QImage img(size, QImage::Format_ARGB32_Premultiplied);
    img.fill(Qt::white);
    QPainter p(&img);
    r.drawFormula(p, f, QPointF(pad * px, (pad + f.list.height) * px), px, color);
    p.end();
    return img;
}

static QImage drawSvg(const std::string &svg, QSize size)
{
    QSvgRenderer sr(QByteArray::fromStdString(svg));
    QImage img(size, QImage::Format_ARGB32_Premultiplied);
    img.fill(Qt::white);
    QPainter p(&img);
    // Render at the SVG's own scale (its size is not an integer pixel count).
    sr.render(&p, QRectF(QPointF(0, 0), sr.viewBoxF().size()));
    p.end();
    return img;
}

/// Mean absolute grey difference in [0, 255] and the number of ink pixels.
static double meanDiff(const QImage &a, const QImage &b, long *inkA = nullptr, long *inkB = nullptr)
{
    double sum = 0;
    long ia = 0, ib = 0;
    for (int y = 0; y < a.height(); ++y)
        for (int x = 0; x < a.width(); ++x) {
            const int ga = qGray(a.pixel(x, y)), gb = qGray(b.pixel(x, y));
            sum += std::abs(ga - gb);
            ia += ga < 128;
            ib += gb < 128;
        }
    if (inkA) *inkA = ia;
    if (inkB) *inkB = ib;
    return sum / (double(a.width()) * a.height());
}

int main(int argc, char **argv)
{
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QGuiApplication app(argc, argv);
    std::string err;
    std::shared_ptr<mathset::FontSet> fonts = mathset::FontSet::load({}, &err);
    if (!fonts) {
        std::fprintf(stderr, "[skip] no math font: %s\n", err.c_str());
        return 0;
    }
    mathset::qt::Renderer renderer(fonts);

    // 1. Every corpus formula draws without crashing, at two scales.
    int drawn = 0;
    for (const auto &e : fs::directory_iterator(fs::path(MATHSET_SOURCE_DIR) / "tests/corpus")) {
        std::ifstream in(e.path());
        std::string line;
        while (std::getline(in, line)) {
            if (line.empty() || line[0] == '#') continue;
            bool display = true;
            if (line.rfind("@inline ", 0) == 0) {
                display = false;
                line = line.substr(8);
            }
            mathset::TypesetOptions opt;
            opt.display = display;
            mathset::Formula f = mathset::typeset(*fonts, line, opt);
            for (double px : {12.0, 37.5}) {
                const int w = std::clamp(int((f.list.width + 4) * px), 1, 4000);
                const int h = std::clamp(int((f.list.height + f.list.depth + 1) * px), 1, 4000);
                drawWithQt(renderer, f, px, 0.5, QSize(w, h));
            }
            ++drawn;
        }
    }
    EXPECT(drawn > 800, "only %d formulas drawn", drawn);

    // 2. Pixel comparison against the SVG writer.
    const char *formulas[] = {
        "x^2+\\frac{a}{b}=\\sqrt{y_i}",
        "\\sum_{n=1}^\\infty \\frac{1}{n^2}=\\frac{\\pi^2}{6}",
        "\\left(\\begin{matrix}a&b\\\\c&d\\end{matrix}\\right)\\xrightarrow{f}\\boxed{\\hat{x}}",
        "\\text{if } x \\in \\mathbb{R} \\cancel{y}",
    };
    for (const char *src : formulas) {
        mathset::Formula f = mathset::typeset(*fonts, src);
        mathset::SvgOptions so;
        so.pixelsPerEm = 40;
        so.padding = 0.1;
        const std::string svg = mathset::toSvg(*fonts, f, so);
        const QSize size(int(std::ceil((f.list.width + 0.2) * 40)), int(std::ceil((f.list.height + f.list.depth + 0.2) * 40)));
        QImage a = drawWithQt(renderer, f, 40, 0.1, size);
        QImage b = drawSvg(svg, size);
        long inkA = 0, inkB = 0;
        const double d = meanDiff(a, b, &inkA, &inkB);
        EXPECT(d < 3.0, "'%s': mean grey difference %.2f vs SVG", src, d);
        EXPECT(inkA > 50 && std::abs(inkA - inkB) < 0.05 * inkB + 20, "'%s': ink %ld vs %ld", src, inkA, inkB);
        std::fprintf(stderr, "  %-60s diff %.2f ink %ld/%ld\n", src, d, inkA, inkB);
        // MATHSET_QT_DUMP; OTMATH_QT_DUMP is accepted for one release.
        const QString dump = qEnvironmentVariableIsSet("MATHSET_QT_DUMP") ? qEnvironmentVariable("MATHSET_QT_DUMP")
                             : qEnvironmentVariableIsSet("OTMATH_QT_DUMP") ? qEnvironmentVariable("OTMATH_QT_DUMP")
                                                                           : QString();
        if (!dump.isEmpty()) {
            static int n = 0;
            a.save(QString("%1/qt-%2.png").arg(dump).arg(n));
            b.save(QString("%1/svg-%2.png").arg(dump).arg(n++));
        }
    }

    // 3. Scale independence: the same layout at 2x is the 1x drawing scaled.
    {
        mathset::Formula f = mathset::typeset(*fonts, "\\int_0^1 x\\,dx");
        const QSize s1(int((f.list.width + 0.2) * 30), int((f.list.height + f.list.depth + 0.2) * 30));
        QImage small = drawWithQt(renderer, f, 30, 0.1, s1);
        QImage big = drawWithQt(renderer, f, 60, 0.1, s1 * 2).scaled(s1, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
        const double d = meanDiff(small, big);
        EXPECT(d < 6.0, "scale independence: diff %.2f", d);
    }

    // 4. Colour: default-coloured items take the paint-time colour, explicit
    //    \color stays.
    {
        mathset::Formula f = mathset::typeset(*fonts, "x\\color{#00ff00}{y}");
        const QSize s(int((f.list.width + 0.2) * 40), int((f.list.height + f.list.depth + 0.2) * 40));
        QImage img = drawWithQt(renderer, f, 40, 0.1, s, QColor(255, 0, 0));
        long red = 0, green = 0;
        for (int y = 0; y < img.height(); ++y)
            for (int x = 0; x < img.width(); ++x) {
                QColor c = img.pixelColor(x, y);
                if (c.red() > 200 && c.green() < 60) ++red;
                if (c.green() > 200 && c.red() < 60) ++green;
            }
        EXPECT(red > 30 && green > 30, "colour substitution: red %ld green %ld", red, green);
    }

    // 5. Error colour is chosen at draw time, without re-typesetting.
    {
        mathset::Formula f = mathset::typeset(*fonts, "a\\undefinedmacro b");
        bool flagged = false;
        for (const auto &it : f.list.items)
            if (it.usesErrorColor) flagged = true;
        EXPECT(flagged, "error items are not flagged");
        const QSize s(int((f.list.width + 0.4) * 48), int((f.list.height + f.list.depth + 0.4) * 48));
        QImage redImg = drawWithQt(renderer, f, 48, 0.2, s);
        QImage img(s, QImage::Format_ARGB32_Premultiplied);
        img.fill(Qt::white);
        QPainter p(&img);
        renderer.drawFormula(p, f, QPointF(0.2 * 48, (0.2 + f.list.height) * 48), 48, Qt::black, -1,
                             QColor(0, 0, 255));
        p.end();
        long redPx = 0, bluePx = 0, blackPx = 0;
        for (int y = 0; y < img.height(); ++y)
            for (int x = 0; x < img.width(); ++x) {
                QColor c = img.pixelColor(x, y);
                if (c.blue() > 180 && c.red() < 40) ++bluePx;
                if (c.red() > 150 && c.green() < 50 && c.blue() < 50) ++redPx;
                if (c.red() < 40 && c.green() < 40 && c.blue() < 40 && c.alpha() > 200) ++blackPx;
            }
        long redDefault = 0;
        for (int y = 0; y < redImg.height(); ++y)
            for (int x = 0; x < redImg.width(); ++x) {
                QColor c = redImg.pixelColor(x, y);
                if (c.red() > 150 && c.green() < 50 && c.blue() < 50) ++redDefault;
            }
        EXPECT(redDefault > 20, "default error ink %ld", redDefault);
        EXPECT(bluePx > 20 && redPx == 0, "paint-time error colour: blue %ld red %ld", bluePx, redPx);
        EXPECT(blackPx > 10, "surrounding text stayed black (%ld)", blackPx);
    }

    std::fprintf(stderr, "qt tests: %d formulas drawn, %d failures\n", drawn, failures);
    return failures == 0 ? 0 : 1;
}
