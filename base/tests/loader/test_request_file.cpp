#include "check.hpp"

#include "ol_loader/files.hpp"
#include "ol_loader/request_file.hpp"

#include <cstring>
#include <filesystem>

using namespace ol;
using namespace ol::loader;

namespace {

struct Place {
    std::string path = (std::filesystem::temp_directory_path() / "ol_test_request").string();
    std::string replyPath = path + "_reply";
    RequestBox box = {};
    ReplyBox reply = {};

    [[nodiscard]] RequestFile open() {
        return {Process(1),
                {.request = reinterpret_cast<uint64_t>(&box), .reply = reinterpret_cast<uint64_t>(&reply)},
                {.request = path, .reply = replyPath}};
    }
    void ask(const char *text) const { CHECK(replaceFile(path, text)); }
    [[nodiscard]] bool isFileThere() const { return std::filesystem::exists(path); }
};

} // namespace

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

TEST(handsTheRequestToTheCoreOnce) {
    Place place;
    RequestFile file = place.open();
    file.poll();
    CHECK_EQUAL(place.box.count, 0U);
    place.ask("teleport 10 20 30\n");
    file.poll();
    CHECK_EQUAL(place.box.count, 1U);
    CHECK_EQUAL(place.box.place.y, 20.0F);
    CHECK_EQUAL(place.box.hasHeight, 1U);
    CHECK(!place.isFileThere());
    file.poll();
    CHECK_EQUAL(place.box.count, 1U);
    place.ask("teleport 11 21\n");
    file.poll();
    CHECK_EQUAL(place.box.count, 2U);
    CHECK_EQUAL(place.box.hasHeight, 0U);
}

TEST(writesTheAnswerOnce) {
    Place place;
    RequestFile file = place.open();
    file.poll();
    CHECK(!std::filesystem::exists(place.replyPath));
    std::strcpy(place.reply.text, "{\"id\":1}");
    place.reply.length = 8;
    place.reply.sequence = 1; /* the core is still writing */
    file.poll();
    CHECK(!std::filesystem::exists(place.replyPath));
    place.reply.sequence = 2;
    file.poll();
    CHECK(readFile(place.replyPath.c_str()) == "{\"id\":1}");
    std::filesystem::remove(place.replyPath);
    file.poll();
    CHECK(!std::filesystem::exists(place.replyPath));
}

TEST(dropsWhatItCannotUse) {
    Place place;
    place.ask("teleport 1 2\n");
    RequestFile file = place.open();
    CHECK(!place.isFileThere()); /* from before the menu was there */
    place.ask("dance\n");
    file.poll();
    CHECK(!place.isFileThere());
    CHECK_EQUAL(place.box.count, 0U);
}
