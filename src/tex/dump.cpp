// S-expression dump of the AST, used by unit tests.
#include "mathset/ast.h"
#include "utf8.h"

#include <cstdio>

namespace mathset {

const char *atomClassName(AtomClass c)
{
    switch (c) {
    case AtomClass::Ord: return "ord";
    case AtomClass::Op: return "op";
    case AtomClass::Bin: return "bin";
    case AtomClass::Rel: return "rel";
    case AtomClass::Open: return "open";
    case AtomClass::Close: return "close";
    case AtomClass::Punct: return "punct";
    case AtomClass::Inner: return "inner";
    case AtomClass::None: return "none";
    }
    return "?";
}

namespace {

const char *variantName(MathVariant v)
{
    switch (v) {
    case MathVariant::Default: return "";
    case MathVariant::Normal: return "rm";
    case MathVariant::Italic: return "it";
    case MathVariant::Bold: return "bf";
    case MathVariant::BoldItalic: return "bfit";
    case MathVariant::DoubleStruck: return "bb";
    case MathVariant::Script: return "scr";
    case MathVariant::Calligraphic: return "cal";
    case MathVariant::Fraktur: return "frak";
    case MathVariant::BoldFraktur: return "bffrak";
    case MathVariant::BoldScript: return "bfscr";
    case MathVariant::SansSerif: return "sf";
    case MathVariant::SansSerifBold: return "bfsf";
    case MathVariant::SansSerifItalic: return "sfit";
    case MathVariant::SansSerifBoldItalic: return "bfsfit";
    case MathVariant::Monospace: return "tt";
    }
    return "?";
}

std::string num(double v)
{
    char buf[32];
    std::snprintf(buf, sizeof buf, "%g", v);
    return buf;
}

std::string dimen(const Dimen &d) { return num(d.value) + (d.unit == Dimen::Unit::Mu ? "mu" : "em"); }

std::string delim(char32_t c) { return c ? utf8::encode(c) : "."; }

std::string colorStr(const Color &c)
{
    char buf[16];
    std::snprintf(buf, sizeof buf, "#%02x%02x%02x", c.r, c.g, c.b);
    return buf;
}

void dumpTo(std::string &o, const Node *n);

void dumpOpt(std::string &o, const char *label, const Node *n)
{
    if (!n) return;
    o += ' ';
    o += label;
    dumpTo(o, n);
}

void dumpTo(std::string &o, const Node *n)
{
    if (!n) {
        o += "null";
        return;
    }
    switch (n->kind) {
    case NodeKind::MathList: {
        auto *l = static_cast<const MathListNode *>(n);
        o += l->cdVArrow ? "[cd" : l->transparent ? "[~" : "[";
        bool first = !l->transparent && !l->cdVArrow;
        for (const auto &it : l->items) {
            if (!first) o += ' ';
            first = false;
            dumpTo(o, it.get());
        }
        o += "]";
        return;
    }
    case NodeKind::Symbol: {
        auto *s = static_cast<const SymbolNode *>(n);
        o += atomClassName(s->cls);
        o += ':';
        o += utf8::encode(s->cp);
        if (s->variant != MathVariant::Default) {
            o += '/';
            o += variantName(s->variant);
        }
        return;
    }
    case NodeKind::Atom: {
        auto *a = static_cast<const AtomNode *>(n);
        o += "(";
        o += atomClassName(a->cls);
        o += ' ';
        dumpTo(o, a->body.get());
        o += ")";
        return;
    }
    case NodeKind::Scripts: {
        auto *s = static_cast<const ScriptsNode *>(n);
        o += "(scripts ";
        dumpTo(o, s->base.get());
        dumpOpt(o, "^", s->sup.get());
        dumpOpt(o, "_", s->sub.get());
        dumpOpt(o, "pre^", s->preSup.get());
        dumpOpt(o, "pre_", s->preSub.get());
        if (s->limits == LimitsMode::Limits) o += " limits";
        if (s->limits == LimitsMode::NoLimits) o += " nolimits";
        o += ")";
        return;
    }
    case NodeKind::Fraction: {
        auto *f = static_cast<const FractionNode *>(n);
        o += "(frac ";
        dumpTo(o, f->num.get());
        o += ' ';
        dumpTo(o, f->den.get());
        if (f->thickness) o += " thick=" + dimen(*f->thickness);
        if (f->leftDelim || f->rightDelim) o += " delims=" + delim(f->leftDelim) + delim(f->rightDelim);
        if (f->style) o += " style=" + std::to_string(static_cast<int>(*f->style));
        if (f->continued) o += " cfrac";
        if (f->cls == AtomClass::Inner) o += " inner";
        o += ")";
        return;
    }
    case NodeKind::Radical: {
        auto *r = static_cast<const RadicalNode *>(n);
        o += "(sqrt ";
        dumpTo(o, r->radicand.get());
        dumpOpt(o, "index=", r->index.get());
        o += ")";
        return;
    }
    case NodeKind::Accent: {
        auto *a = static_cast<const AccentNode *>(n);
        o += a->under ? "(underaccent " : "(accent ";
        o += utf8::encode(a->accent);
        if (a->stretchy) o += " wide";
        o += ' ';
        dumpTo(o, a->base.get());
        o += ")";
        return;
    }
    case NodeKind::Overline: {
        auto *a = static_cast<const OverlineNode *>(n);
        o += a->under ? "(underline " : "(overline ";
        dumpTo(o, a->body.get());
        o += ")";
        return;
    }
    case NodeKind::LeftRight: {
        auto *lr = static_cast<const LeftRightNode *>(n);
        o += "(left " + delim(lr->left) + " ";
        dumpTo(o, lr->body.get());
        o += " " + delim(lr->right) + ")";
        return;
    }
    case NodeKind::Middle: o += "(middle " + delim(static_cast<const MiddleNode *>(n)->delim) + ")"; return;
    case NodeKind::BigDelim: {
        auto *b = static_cast<const BigDelimNode *>(n);
        o += "(big" + std::to_string(b->size) + " " + atomClassName(b->cls) + " " + delim(b->delim) + ")";
        return;
    }
    case NodeKind::ExtArrow: {
        auto *a = static_cast<const ExtArrowNode *>(n);
        o += "(xarrow " + utf8::encode(a->arrow);
        dumpOpt(o, "over=", a->over.get());
        dumpOpt(o, "under=", a->under.get());
        o += ")";
        return;
    }
    case NodeKind::Array: {
        auto *a = static_cast<const ArrayNode *>(n);
        o += "(array " + a->env;
        if (!a->columns.empty()) {
            o += " cols=";
            for (const auto &c : a->columns) {
                for (int i = 0; i < c.rulesBefore; ++i) o += '|';
                o += c.align == ColumnSpec::Align::Left ? 'l' : c.align == ColumnSpec::Align::Right ? 'r' : 'c';
            }
            for (int i = 0; i < a->rulesAfterLast; ++i) o += '|';
        }
        for (const auto &row : a->rows) {
            o += " (row";
            for (int i = 0; i < row.linesAbove; ++i) o += " hline";
            for (const auto &c : row.cells) {
                o += ' ';
                dumpTo(o, c.get());
            }
            if (row.tag) {
                o += " tag=";
                dumpTo(o, row.tag.get());
            }
            if (row.gap) o += " gap=" + dimen(*row.gap);
            o += ")";
        }
        for (int i = 0; i < a->linesBelow; ++i) o += " hline";
        o += ")";
        return;
    }
    case NodeKind::Space: o += "(space " + dimen(static_cast<const SpaceNode *>(n)->width) + ")"; return;
    case NodeKind::StyleChange:
        o += "(style " + std::to_string(static_cast<int>(static_cast<const StyleChangeNode *>(n)->style)) + ")";
        return;
    case NodeKind::Color: {
        auto *c = static_cast<const ColorNode *>(n);
        o += "(color " + colorStr(c->color) + " ";
        dumpTo(o, c->body.get());
        o += ")";
        return;
    }
    case NodeKind::Text: {
        auto *t = static_cast<const TextNode *>(n);
        o += "(text";
        for (const auto &it : t->items) {
            o += ' ';
            dumpTo(o, it.get());
        }
        o += ")";
        return;
    }
    case NodeKind::TextRun: {
        auto *r = static_cast<const TextRunNode *>(n);
        o += "\"" + r->text + "\"";
        if (r->style.bold) o += "/b";
        if (r->style.italic) o += "/i";
        if (r->style.family == TextStyle::Family::Sans) o += "/sf";
        if (r->style.family == TextStyle::Family::Mono) o += "/tt";
        return;
    }
    case NodeKind::Phantom: {
        auto *p = static_cast<const PhantomNode *>(n);
        o += p->keepWidth && p->keepHeight ? "(phantom " : p->keepWidth ? "(hphantom " : "(vphantom ";
        dumpTo(o, p->body.get());
        o += ")";
        return;
    }
    case NodeKind::Smash: {
        auto *s = static_cast<const SmashNode *>(n);
        o += "(smash ";
        dumpTo(o, s->body.get());
        o += ")";
        return;
    }
    case NodeKind::Lap: {
        auto *l = static_cast<const LapNode *>(n);
        o += "(lap " + std::to_string(l->align) + " ";
        dumpTo(o, l->body.get());
        o += ")";
        return;
    }
    case NodeKind::Boxed: {
        auto *b = static_cast<const BoxedNode *>(n);
        o += "(boxed";
        if (b->background) o += " bg=" + colorStr(*b->background);
        if (b->frame) o += " frame=" + colorStr(*b->frame);
        o += ' ';
        dumpTo(o, b->body.get());
        o += ")";
        return;
    }
    case NodeKind::Cancel: {
        auto *c = static_cast<const CancelNode *>(n);
        static const char *names[] = {"cancel", "bcancel", "xcancel", "cancelto"};
        o += "(";
        o += names[static_cast<int>(c->type)];
        o += ' ';
        dumpTo(o, c->body.get());
        dumpOpt(o, "to=", c->to.get());
        o += ")";
        return;
    }
    case NodeKind::Rule: {
        auto *r = static_cast<const RuleNode *>(n);
        o += "(rule " + dimen(r->width) + " " + dimen(r->height) + ")";
        return;
    }
    case NodeKind::Not: o += "(not "; dumpTo(o, static_cast<const NotNode *>(n)->body.get()); o += ")"; return;
    case NodeKind::Choice: {
        auto *c = static_cast<const ChoiceNode *>(n);
        o += "(choice ";
        dumpTo(o, c->display.get());
        o += ' ';
        dumpTo(o, c->text.get());
        o += ' ';
        dumpTo(o, c->script.get());
        o += ' ';
        dumpTo(o, c->scriptScript.get());
        o += ")";
        return;
    }
    case NodeKind::Size: {
        auto *z = static_cast<const SizeNode *>(n);
        o += "(size " + num(z->factor) + " ";
        dumpTo(o, z->body.get());
        o += ")";
        return;
    }
    case NodeKind::Error: o += "(error \"" + static_cast<const ErrorNode *>(n)->source + "\")"; return;
    case NodeKind::MakeBox: {
        auto *m = static_cast<const MakeBoxNode *>(n);
        o += "(makebox";
        if (m->width) o += " " + dimen(*m->width);
        o += " ";
        dumpTo(o, m->body.get());
        o += ")";
        return;
    }
    case NodeKind::AdjustLimits: {
        auto *a = static_cast<const AdjustLimitsNode *>(n);
        o += "(adjustlimits ";
        dumpTo(o, a->op1.get());
        o += " ";
        dumpTo(o, a->lim1.get());
        o += " ";
        dumpTo(o, a->op2.get());
        o += " ";
        dumpTo(o, a->lim2.get());
        o += ")";
        return;
    }
    }
}

}  // namespace

std::string dump(const Node &node)
{
    std::string o;
    dumpTo(o, &node);
    return o;
}

}  // namespace mathset
