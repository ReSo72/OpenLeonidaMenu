#include "check.hpp"

#include "ol_loader/core_requests.hpp"

#include <chrono>
#include <cstring>
#include <thread>

using namespace ol;
using namespace ol::loader;

TEST(readsWhereToGo) {
    const auto ground = parseRequest("teleport -1200.5 700\n");
    CHECK(ground.has_value());
    CHECK(ground->kind == RequestKind::Teleport);
    CHECK_EQUAL(ground->place.x, -1200.5F);
    CHECK_EQUAL(ground->place.y, 700.0F);
    CHECK_EQUAL(ground->hasHeight, 0U);
    const auto exact = parseRequest("teleport 1 2 30.25");
    CHECK(exact.has_value());
    CHECK_EQUAL(exact->place.z, 30.25F);
    CHECK_EQUAL(exact->hasHeight, 1U);
}

TEST(readsWhatToDoInTheMenu) {
    const auto first = parseRequest("page 9 -\n");
    CHECK(first.has_value());
    CHECK(first->kind == RequestKind::ShowPage);
    CHECK_EQUAL(first->id, 9U);
    CHECK_EQUAL(first->stepCount, 0);
    CHECK_EQUAL(parseRequest("page 9 0.12 40")->row, 40);

    const auto set = parseRequest("set 10 0.12.3 5 4294967295 -1.5\n");
    CHECK(set.has_value());
    CHECK(set->kind == RequestKind::SetRow);
    CHECK_EQUAL(set->stepCount, 3);
    CHECK_EQUAL(set->steps[1], 12);
    CHECK_EQUAL(set->row, 5);
    CHECK_EQUAL(set->label, 4294967295U);
    CHECK_EQUAL(set->value, -1.5);
    CHECK(parseRequest("use 11 - 5 77")->kind == RequestKind::UseRow);
}

TEST(refusesWhatItDoesNotKnow) {
    constexpr const char *texts[] = {
        "",
        "teleport",
        "teleport 1",
        "teleport a b",
        "teleport 1 2 x",
        "teleport 1 2 3 4",
        "teleport nan 2",
        "teleport 1 inf",
        "teleport 1 2 -inf",
        "teleport 1e9 2",
        "jump 1 2",
        "page",
        "page 1",
        "page x -",
        "page 1 0.x",
        "page 1 0.1.2.3.4.5.6.7.8",
        "page 1 99999999999",
        "page 1 - 2 3",
        "use 1 0 5",
        "use 1 0 5 77 1",
        "set 1 0 5 77",
        "set 1 0 5 77 nan",
        "drop 1 0 5 77",
    };
    for (const char *const text : texts) {
        CHECK(!parseRequest(text));
    }
    CHECK(!parseRequest("teleport 1 2" + std::string(200, ' ')));
}

TEST(waitsForTheAnswerToTheOneBefore) {
    RequestBox box = {};
    ReplyBox reply = {};
    CoreRequests core(Process(1),
                      {.request = reinterpret_cast<uint64_t>(&box), .reply = reinterpret_cast<uint64_t>(&reply)},
                      std::chrono::milliseconds(20));
    CHECK(core.isFree());
    const uint32_t first = core.send({.kind = RequestKind::ShowPage});
    CHECK(!core.isFree());
    CHECK(!core.answerTo(first));
    std::strcpy(reply.text, "{}");
    reply.length = 2;
    reply.request = first;
    reply.sequence = 2;
    CHECK(core.isFree());
    CHECK(core.answerTo(first) == "{}");

    const uint32_t second = core.send({.kind = RequestKind::ShowPage});
    CHECK(!core.answerTo(second)); /* that one is for the first */
    CHECK(!core.isFree());
    std::this_thread::sleep_for(std::chrono::milliseconds(30));
    CHECK(core.isFree());

    CHECK(core.send({.kind = RequestKind::UseRow}) != 0);
    core.withdraw();
    CHECK(box.kind == RequestKind::Nothing);
    CHECK_EQUAL(box.count, 4U);
    CHECK(core.isFree());
}
