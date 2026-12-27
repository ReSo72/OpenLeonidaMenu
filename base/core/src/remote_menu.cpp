#include "core/remote_menu.hpp"

#include "core/nav.hpp"
#include "core/page_tree.hpp"
#include "ol/feature.hpp"
#include "ol/game.hpp"
#include "ol/hash.hpp"

namespace ol {

namespace {

/* The label may come from the game, so it can have anything in it. */
void writeQuoted(TextWriter &out, const char *text) {
    out.append('"');
    for (; text && *text != '\0'; text++) {
        if (*text == '"' || *text == '\\') {
            out.append('\\');
        }
        out.append(static_cast<uint8_t>(*text) < ' ' ? ' ' : *text);
    }
    out.append('"');
}

struct OpenedPage {
    const Page *page = nullptr;
    bool isSteady = true;          /* the same rows each time, so it can be shown again and again */
    const char *problem = nullptr; /* why there is no page */
};

/* Goes there like the menu does. Pages may share the room for their rows, so those that the player looks at stay as
 * they are. */
OpenedPage openPage(const RequestBox &request) {
    const Page *page = &menuDefinition.firstPage;
    bool isSteady = true;
    for (int32_t depth = 0;; depth++) {
        if (page->opened) {
            isSteady = false;
            if (isMenuOpen() && !hasSameRows(*page)) {
                return {.problem = "Close the menu on the TV first."};
            }
            page->opened(*page);
        }
        if (depth >= request.stepCount || depth >= RequestBox::mostSteps) {
            return {.page = page, .isSteady = isSteady};
        }
        const int32_t row = request.steps[depth];
        if (!page->items.contains(row) || page->items[row].kind() != ItemKind::Submenu ||
            !page->items[row].isAvailable()) {
            return {.problem = "This page is not there any more."};
        }
        page = &page->items[row].page();
    }
}

void setRow(const Item &item, double value) {
    switch (item.kind()) {
    case ItemKind::Toggle:
        item.toggle() = value != 0.0;
        break;
    case ItemKind::Number: {
        const auto &[number, range, unit] = item.number();
        *number = static_cast<int32_t>(clamp(value, double{1} * range->min, double{1} * range->max));
        break;
    }
    case ItemKind::Decimal: {
        const auto &[number, range, unit] = item.decimal();
        *number = clamp(static_cast<float>(value), range->min, range->max);
        break;
    }
    case ItemKind::Choice: {
        const auto &[index, names, icons] = item.choice();
        const int32_t size = names.size();
        if (value < 0.0 || value >= static_cast<double>(size)) {
            return;
        }
        *index = static_cast<int32_t>(value);
        break;
    }
    default:
        return;
    }
    item.changeFunction()(item);
}

/* Returns why it was not used, or nullptr. */
const char *useRow(const Page &page, const RequestBox &request) {
    if (!page.items.contains(request.row) || textKeyOf(page.items[request.row].label()) != request.label) {
        return "The rows changed. Try again.";
    }
    const Item &item = page.items[request.row];
    if (!item.isAvailable()) {
        return "This does not work in this version of the game.";
    }
    if (request.kind == RequestKind::SetRow) {
        setRow(item, request.value);
    } else {
        useItem(item);
    }
    return nullptr;
}

const char *kindOf(const Item &item) {
    switch (item.kind()) {
    case ItemKind::Section:
        return "section";
    case ItemKind::Action:
        return "action";
    case ItemKind::Toggle:
        return "toggle";
    case ItemKind::Number:
    case ItemKind::Decimal:
        return "number";
    case ItemKind::Choice:
        return "choice";
    case ItemKind::Submenu:
        return item.confirmFunction() ? "action" : "page";
    case ItemKind::Info:
        return "info";
    }
    return "info";
}

void writeNames(TextWriter &out, const Names &names) {
    out.append(",\"names\":[");
    for (int32_t i = 0; names[i]; i++) {
        if (i > 0) {
            out.append(',');
        }
        writeQuoted(out, names[i]);
    }
    out.append(']');
}

void writeValue(TextWriter &out, const Item &item, bool withNames) {
    switch (item.kind()) {
    case ItemKind::Toggle:
        out.append(",\"value\":", item.toggle() ? 1 : 0);
        break;
    case ItemKind::Number: {
        const auto &[value, range, unit] = item.number();
        out.append(",\"value\":", *value, ",\"min\":", range->min, ",\"max\":", range->max, ",\"step\":", range->step);
        out.append(",\"unit\":");
        writeQuoted(out, unit);
        break;
    }
    case ItemKind::Decimal: {
        const auto &[value, range, unit] = item.decimal();
        out.append(",\"value\":").appendFixed(*value, range->decimals);
        out.append(",\"min\":").appendFixed(range->min, range->decimals);
        out.append(",\"max\":").appendFixed(range->max, range->decimals);
        out.append(",\"step\":").appendFixed(range->step, range->decimals);
        out.append(",\"decimals\":", range->decimals, ",\"unit\":");
        writeQuoted(out, unit);
        break;
    }
    case ItemKind::Choice: {
        const auto &[index, names, icons] = item.choice();
        out.append(",\"value\":", *index, ",\"count\":", names.size());
        if (withNames) {
            writeNames(out, names);
        }
        break;
    }
    case ItemKind::Info: {
        char text[256];
        TextWriter value(text);
        writeItemValue(item, value);
        out.append(",\"value\":");
        writeQuoted(out, value.text());
        break;
    }
    default:
        break;
    }
}

void writeRow(TextWriter &out, const Item &item, bool withNames) {
    out.append(R"({"kind":")", kindOf(item), R"(","label":)");
    writeQuoted(out, item.label());
    out.append(",\"key\":", textKeyOf(item.label()));
    if (item.explanation()) {
        out.append(",\"about\":");
        writeQuoted(out, item.explanation());
    }
    if (item.isAvailable()) {
        writeValue(out, item, withNames);
    } else {
        out.append(",\"missing\":true");
    }
    if (item.kind() == ItemKind::Submenu && !hasSameRows(item.page())) {
        out.append(",\"changes\":true");
    }
    if (item.confirmFunction() && item.kind() != ItemKind::Submenu) {
        out.append(",\"use\":true");
    }
    out.append('}');
}

/* As many rows as fit. "next" is the first one that did not, or 0. A list of names that is too long even for an answer
 * of its own is left out. */
void writeRows(TextWriter &out, const Page &page, int32_t first) {
    constexpr size_t endSize = 32;
    int32_t next = 0;
    out.append(",\"first\":", first, ",\"rows\":[");
    for (int32_t row = first; row < page.items.size(); row++) {
        const size_t before = out.length();
        const auto fits = [&](bool withNames) {
            out.cutTo(before);
            if (row > first) {
                out.append(',');
            }
            writeRow(out, page.items[row], withNames);
            return out.length() + endSize <= ReplyBox::capacity;
        };
        if (!fits(true) && (row > first || !fits(false))) {
            out.cutTo(before);
            next = row;
            break;
        }
    }
    out.append("],\"next\":", next);
}

/* The loader may read at any moment, also the answer before this one. */
template <typename WriteRest>
void writeReply(const RequestBox &request, ReplyBox &reply, const char *problem, const WriteRest &writeRest) {
    const uint32_t sequence = reply.sequence;
    __atomic_store_n(&reply.sequence, sequence + 1, __ATOMIC_SEQ_CST);
    TextWriter out(reply.text);
    out.append("{\"id\":", request.id, ",\"problem\":");
    writeQuoted(out, problem);
    writeRest(out);
    out.append('}');
    reply.length = static_cast<uint32_t>(out.length());
    reply.request = request.count;
    __atomic_store_n(&reply.sequence, sequence + 2, __ATOMIC_RELEASE);
}

} // namespace

bool answerMenuRequest(const RequestBox &request, ReplyBox &reply) {
    const bool wantsUse = request.kind != RequestKind::ShowPage;
    OpenedPage opened = isInPlay() ? openPage(request) : OpenedPage{.problem = "Get into the game world first."};
    const char *problem = opened.problem;
    bool used = false;
    if (opened.page && wantsUse) {
        problem = useRow(*opened.page, request);
        used = !problem;
        opened = openPage(request); /* the row may have changed others */
    }

    writeReply(request, reply, problem, [&](TextWriter &out) {
        if (opened.page) {
            out.append(",\"title\":");
            writeQuoted(out, opened.page->title);
            out.append(",\"steady\":", opened.isSteady ? "true" : "false");
            writeRows(out, *opened.page, wantsUse || request.row < 0 ? 0 : request.row);
        }
    });
    return used;
}

void answerWithoutPage(const RequestBox &request, ReplyBox &reply, const char *problem) {
    writeReply(request, reply, problem, [](TextWriter & /*out*/) {});
}

} // namespace ol
