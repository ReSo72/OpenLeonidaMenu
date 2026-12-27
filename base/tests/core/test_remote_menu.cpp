#include "check.hpp"
#include "game.hpp"
#include "menu.hpp"

#include "ol/hash.hpp"

#include <string_view>

using namespace ol;

namespace {

/* The page "Inner Page" is behind the first row, and the quick wheel, whose rows change, behind the fourth. */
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
    CHECK(has(test::game.reply, R"("changes":true}],"next":0})"));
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
