// Public entry points: parse + layout + flatten into a display list.
#include "layout.h"

#include <stdexcept>

namespace mathset {

namespace {

using layout::Box;
using layout::BoxPtr;

struct Flattener {
    DisplayList &out;
    size_t maxItems;

    void emit(DisplayItem item)
    {
        if (out.items.size() >= maxItems) throw std::length_error("Formula produces too many items");
        out.items.push_back(item);
    }

    void walk(const Box &b, double x, double y, Color color, bool inherit, bool error)
    {
        if (b.color && b.color->a != 0) {
            color = *b.color;
            // An explicit \color (or a placeholder) replaces an error colour
            // wrapped around it, and an error colour replaces a default one.
            error = b.usesErrorColor;
            inherit = false;
        }
        switch (b.kind) {
        case Box::Kind::Glyph: {
            DisplayItem it;
            it.type = DisplayItem::Type::Glyph;
            it.font = b.font;
            it.glyph = b.glyph;
            it.x = static_cast<float>(x);
            it.y = static_cast<float>(y);
            it.size = static_cast<float>(b.size);
            it.color = color;
            it.inheritsColor = inherit;
            it.usesErrorColor = error;
            emit(it);
            break;
        }
        case Box::Kind::Rule: {
            if (b.width <= 0 || b.height + b.depth <= 0) break;
            DisplayItem it;
            it.type = DisplayItem::Type::Rect;
            it.x = static_cast<float>(x);
            it.y = static_cast<float>(y - b.height);
            it.w = static_cast<float>(b.width);
            it.h = static_cast<float>(b.height + b.depth);
            it.color = color;
            it.inheritsColor = inherit;
            it.usesErrorColor = error;
            emit(it);
            break;
        }
        case Box::Kind::Line: {
            DisplayItem it;
            it.type = DisplayItem::Type::Line;
            it.x = static_cast<float>(x);
            it.y = static_cast<float>(y);
            it.w = static_cast<float>(b.x2);
            it.h = static_cast<float>(b.y2);
            it.thickness = static_cast<float>(b.thickness);
            it.dashed = b.dashed;
            it.color = color;
            it.inheritsColor = inherit;
            it.usesErrorColor = error;
            emit(it);
            break;
        }
        case Box::Kind::Frame: {
            DisplayItem it;
            it.type = DisplayItem::Type::FrameRect;
            it.x = static_cast<float>(x);
            it.y = static_cast<float>(y - b.height);
            it.w = static_cast<float>(b.width);
            it.h = static_cast<float>(b.height + b.depth);
            it.thickness = static_cast<float>(b.thickness);
            it.color = color;
            it.inheritsColor = inherit;
            it.usesErrorColor = error;
            emit(it);
            break;
        }
        case Box::Kind::Container: break;
        }
        for (const auto &c : b.children) walk(*c.box, x + c.x, y + c.y, color, inherit, error);
    }
};

DisplayList flatten(const Box &b, const TypesetOptions &opt)
{
    DisplayList dl;
    dl.width = b.width;
    dl.height = b.height;
    dl.depth = b.depth;
    Flattener f{dl, opt.maxItems};
    f.walk(b, 0, 0, opt.color, true, false);
    return dl;
}

DisplayList errorList(FontSet::Impl &fonts, const std::string &message, const TypesetOptions &opt)
{
    TypesetOptions o = opt;
    o.maxItems = 100000;
    layout::Layouter l(fonts, o);
    BoxPtr b = l.textRun(message, TextStyle{}, 1.0, opt.errorColor, true);
    return flatten(*b, o);
}

}  // namespace

bool Formula::hasErrors() const
{
    for (const auto &d : diagnostics)
        if (d.severity != Diagnostic::Severity::Warning) return true;
    return false;
}

Formula layoutParsed(const FontSet &fonts, const ParseResult &parsed, const TypesetOptions &options)
{
    Formula result;
    result.diagnostics = parsed.diagnostics;
    result.labels = parsed.labels;
    result.equationsUsed = parsed.equationsUsed;
    FontSet::Impl &impl = fonts.impl();
    try {
        layout::Layouter l(impl, options);
        BoxPtr root = l.layoutRoot(*parsed.root, options.display);
        result.list = flatten(*root, options);
        if (parsed.tag) {
            BoxPtr t = l.layoutTag(*parsed.tag);
            result.tags.push_back({flatten(*t, options), 0});
        }
        for (const auto &rt : l.rowTags) {
            BoxPtr t = l.layoutTag(*rt.tag);
            result.tags.push_back({flatten(*t, options), rt.baseline});
        }
    } catch (const std::exception &e) {
        result.diagnostics.push_back({Diagnostic::Severity::Fatal, e.what(), {}});
        result.tags.clear();
        try {
            result.list = errorList(impl, e.what(), options);
        } catch (...) {
            result.list = DisplayList{};
        }
    }
    return result;
}

Formula typeset(const FontSet &fonts, std::string_view latex, const TypesetOptions &options)
{
    ParseOptions po;
    po.display = options.display;
    po.limits = options.limits;
    po.macros = options.macros;
    po.resolveLabel = options.resolveLabel;
    po.equationNumber = options.equationNumber;
    ParseResult parsed = parse(latex, po);
    return layoutParsed(fonts, parsed, options);
}

}  // namespace mathset
