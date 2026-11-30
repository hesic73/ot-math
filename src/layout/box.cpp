#include "box.h"

#include <algorithm>

namespace mathset::layout {

void BoxBuilder::add(double x, double y, BoxPtr b)
{
    if (b) box_->children.push_back({x, y, std::move(b)});
}

std::shared_ptr<Box> BoxBuilder::finish(double width)
{
    double h = 0, d = 0;
    for (const auto &c : box_->children) {
        h = std::max(h, c.box->height - c.y);
        d = std::max(d, c.box->depth + c.y);
    }
    box_->width = width;
    box_->height = h;
    box_->depth = d;
    return std::move(box_);
}

std::shared_ptr<Box> BoxBuilder::finishExact(double width, double height, double depth)
{
    box_->width = width;
    box_->height = height;
    box_->depth = depth;
    return std::move(box_);
}

BoxPtr makeKern(double width)
{
    auto b = std::make_shared<Box>();
    b->width = width;
    return b;
}

BoxPtr makeRule(double width, double height, double depth)
{
    auto b = std::make_shared<Box>();
    b->kind = Box::Kind::Rule;
    b->width = width;
    b->height = height;
    b->depth = depth;
    return b;
}

BoxPtr makeEmpty(double width, double height, double depth)
{
    auto b = std::make_shared<Box>();
    b->width = width;
    b->height = height;
    b->depth = depth;
    return b;
}

std::shared_ptr<Box> hbox(const std::vector<BoxPtr> &items)
{
    BoxBuilder bb;
    double x = 0;
    for (const BoxPtr &b : items) {
        if (!b) continue;
        if (b->kind == Box::Kind::Container && b->children.empty() && !b->color && b->height == 0 && b->depth == 0) {
            x += b->width;  // pure kern
            continue;
        }
        bb.add(x, 0, b);
        x += b->width;
    }
    return bb.finish(x);
}

std::shared_ptr<Box> shift(BoxPtr b, double dy)
{
    BoxBuilder bb;
    const double w = b->width;
    bb.add(0, dy, std::move(b));
    return bb.finish(w);
}

std::shared_ptr<Box> withColor(BoxPtr b, Color c)
{
    auto out = std::make_shared<Box>();
    out->width = b->width;
    out->height = b->height;
    out->depth = b->depth;
    out->italic = b->italic;
    out->topAccent = b->topAccent;
    out->isChar = b->isChar;
    out->mathFont = b->mathFont;
    out->mathGlyph = b->mathGlyph;
    out->mathScale = b->mathScale;
    out->color = c;
    out->children.push_back({0, 0, std::move(b)});
    return out;
}

std::shared_ptr<Box> withErrorColor(BoxPtr b, Color c)
{
    auto out = withColor(std::move(b), c);
    out->usesErrorColor = true;
    return out;
}

std::shared_ptr<Box> resized(BoxPtr b, double width, double height, double depth, double dx)
{
    auto out = std::make_shared<Box>();
    out->width = width;
    out->height = height;
    out->depth = depth;
    out->children.push_back({dx, 0, std::move(b)});
    return out;
}

}  // namespace mathset::layout
