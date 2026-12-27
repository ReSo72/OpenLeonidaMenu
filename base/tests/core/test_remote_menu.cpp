#include "check.hpp"
#include "game.hpp"
#include "menu.hpp"

#include "ol/hash.hpp"

#include <string_view>
#include <vector>

using namespace ol;

namespace {

/* The page "Inner Page" is behind the first row, the quick wheel, whose rows change, behind the fourth, and the long
 * page behind the fifth. */
RequestBox request(RequestKind kind, int32_t row = 0, const char *label = "", double value = 0.0) {
    static uint32_t count;
    count++;
    return {.count = count,
            .kind = kind,
            .id = 7,
            .stepCount = 1,
            .steps = {0},
            .row = row,
            .label = textKeyOf(label),
            .value = value};
}

const std::string &ask(const RequestBox &box) {
    test::game.request = box;
    test::frame();
    return test::game.reply;
}

bool has(const std::string &text, std::string_view part) {
    return text.find(part) != std::string::npos;
}

const std::string &askLong(int32_t first) {
    RequestBox box = request(RequestKind::ShowPage, first);
    box.steps[0] = 4;
    return ask(box);
}

int32_t nextIn(const std::string &reply) {
    return std::stoi(reply.substr(reply.rfind(':') + 1));
}

/* Names for one choice, with the end. */
struct NameList {
    std::vector<const char *> names;

    NameList(size_t count, const char *name) : names(count, name) { names.push_back(nullptr); }
};

} // namespace

TEST(showsAPageToAnotherProgram) {
    test::start("speed=4\n");
    const std::string &reply = ask(request(RequestKind::ShowPage));
    CHECK(has(reply, R"({"id":7,"problem":"","title":"Inner Page","steady":true,"first":0,"rows":[{"kind":"toggle")"));
    CHECK(has(reply, R"("label":"Speed")"));
    CHECK(has(reply, R"("value":4,"min":0,"max":10,"step":1,"unit":"x"})"));
    CHECK(has(reply, R"(],"next":0})"));

    RequestBox first = request(RequestKind::ShowPage);
    first.stepCount = 0;
    CHECK(has(ask(first), R"("title":"Main Page")"));
    CHECK(has(test::game.reply, R"({"kind":"page","label":"Inner")"));
    CHECK(has(test::game.reply, R"("label":"Wheel","key":)"));
    CHECK(has(test::game.reply, R"("changes":true},{"kind":"page","label":"Long")"));
}

TEST(setsARowForAnotherProgramAndSavesIt) {
    test::start();
    CHECK(has(ask(request(RequestKind::SetRow, 1, "Speed", 8.0)), R"("value":8)"));
    CHECK_EQUAL(test::speed, 8);
    CHECK(test::game.saved.find("speed=8") != std::string::npos);
    ask(request(RequestKind::SetRow, 1, "Speed", 1e300));
    CHECK_EQUAL(test::speed, 10);
    ask(request(RequestKind::SetRow, 1, "Speed", -5.0));
    CHECK_EQUAL(test::speed, 0);

    const bool before = test::flag;
    ask(request(RequestKind::UseRow, 0, "Flag"));
    CHECK_EQUAL(test::flag, !before);
    ask(request(RequestKind::SetRow, 0, "Flag", 1.0));
    ask(request(RequestKind::SetRow, 0, "Flag", 1.0));
    CHECK(test::flag);
}

TEST(answersARequestOnce) {
    test::start();
    ask(request(RequestKind::UseRow, 0, "Flag"));
    const bool after = test::flag;
    test::frames(5);
    CHECK_EQUAL(test::flag, after);
}

TEST(refusesARowThatIsAnotherOne) {
    test::start();
    test::speed = 3;
    CHECK(has(ask(request(RequestKind::SetRow, 0, "Speed", 8.0)), "The rows changed"));
    CHECK(has(ask(request(RequestKind::SetRow, 99, "Speed", 8.0)), "The rows changed"));
    CHECK(has(ask(request(RequestKind::SetRow, -1, "Speed", 8.0)), "The rows changed"));
    CHECK_EQUAL(test::speed, 3);
    RequestBox nowhere = request(RequestKind::ShowPage);
    nowhere.steps[0] = 1; /* a number, not a page */
    CHECK(has(ask(nowhere), "not there any more"));
    nowhere = request(RequestKind::ShowPage);
    nowhere.steps[0] = -1;
    CHECK(has(ask(nowhere), "not there any more"));
}

TEST(leavesPagesThatChangeToTheOpenMenu) {
    test::start();
    const auto askWheel = [] {
        RequestBox wheel = request(RequestKind::ShowPage);
        wheel.steps[0] = 3;
        return ask(wheel);
    };
    CHECK(has(askWheel(), R"("title":"Quick wheel","steady":false)"));
    test::openMenu();
    CHECK(has(askWheel(), "Close the menu on the TV first."));
    CHECK(has(ask(request(RequestKind::ShowPage)), R"("title":"Inner Page")"));
}

TEST(showsTheRestOfALongPage) {
    test::start();
    RequestBox rest = request(RequestKind::ShowPage, 1);
    const std::string &reply = ask(rest);
    CHECK(has(reply, R"("first":1)"));
    CHECK(!has(reply, R"("label":"Flag")"));
    CHECK(has(ask(request(RequestKind::ShowPage, 50)), R"("rows":[],"next":0)"));
}

TEST(showsALongPageInParts) {
    test::start();
    constexpr int32_t most = 400;
    std::vector<std::string> labels;
    std::vector<Item> items;
    for (int32_t i = 0; i < most; i++) {
        labels.push_back("Row \"" + std::to_string(i) + "\" with a name of usual length");
    }
    for (const std::string &label : labels) {
        items.push_back(Toggle(label.c_str(), test::flag));
    }
    test::longPage.items = {items.data(), most};

    int32_t row = 0;
    int32_t parts = 0;
    do {
        const std::string reply = askLong(row);
        CHECK(reply.size() < ReplyBox::capacity);
        CHECK(has(reply, "\"first\":" + std::to_string(row) + ",\"rows\":[{"));
        CHECK(reply.ends_with("}"));
        const int32_t next = nextIn(reply);
        for (const int32_t end = next > 0 ? next : most; row < end; row++) {
            CHECK(has(reply, "Row \\\"" + std::to_string(row) + "\\\" with"));
        }
        CHECK(!has(reply, "Row \\\"" + std::to_string(row) + "\\\" with"));
        row = next;
        parts++;
    } while (row > 0 && parts < most);
    CHECK_EQUAL(row, 0);
    CHECK(parts > 1);
    test::longPage.items = {};
}

TEST(keepsTheNamesOfALongChoice) {
    test::start();
    int32_t chosen = 0;
    const std::string longest(63, 'n'); /* like a car part, of which there are 64 at most */
    const NameList parts(65, longest.c_str());
    const NameList tooMany(500, longest.c_str());
    const Item items[] = {
        Choice("Bumper", chosen, parts.names.data()),
        Choice("Bonnet", chosen, parts.names.data()),
        Choice("Shirt", chosen, tooMany.names.data()),
        Toggle("Flag", test::flag),
    };
    test::longPage.items = items;

    CHECK(has(askLong(0), R"("count":65,"names":["nnn)"));
    CHECK(has(test::game.reply, R"(n"]}],"next":1})"));
    CHECK(has(askLong(1), R"("label":"Bonnet")"));
    CHECK(has(test::game.reply, R"(n"]}],"next":2})"));
    CHECK(has(askLong(2), R"("value":0,"count":500},{"kind":"toggle","label":"Flag")"));
    CHECK(has(test::game.reply, R"(],"next":0})"));
    test::longPage.items = {};
}

TEST(stopsAtARowThatIsTooLong) {
    test::start();
    const std::string endless(ReplyBox::capacity, 'n');
    const Item items[] = {Toggle("Flag", test::flag), Toggle(endless.c_str(), test::flag)};
    test::longPage.items = items;
    test::flag = false;
    CHECK(has(askLong(0), R"("label":"Flag",)"));
    CHECK(has(test::game.reply, R"("value":0}],"next":1})"));
    CHECK(has(askLong(1), R"("first":1,"rows":[],"next":1})"));
    test::longPage.items = {};
}

TEST(leavesAWithdrawnRequest) {
    test::start("");
    const std::string before = ask(request(RequestKind::ShowPage));
    CHECK(ask(request(RequestKind::Nothing)) == before);
}
