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

    CoreRequests core{Process(1),
                      {.request = reinterpret_cast<uint64_t>(&box), .reply = reinterpret_cast<uint64_t>(&reply)}};

    [[nodiscard]] RequestFile open() { return {core, {.request = path, .reply = replyPath}}; }
    void ask(const char *text) const { CHECK(replaceFile(path, text)); }
    [[nodiscard]] bool isFileThere() const { return std::filesystem::exists(path); }
};

} // namespace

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
    CHECK_EQUAL(place.box.count, 1U); /* waits for the answer to the one before */
    place.reply.request = 1;
    file.poll();
    CHECK_EQUAL(place.box.count, 2U);
    CHECK_EQUAL(place.box.hasHeight, 0U);
}

TEST(writesTheAnswerOnce) {
    Place place;
    RequestFile file = place.open();
    place.ask("page 1 -\n");
    file.poll();
    CHECK(!std::filesystem::exists(place.replyPath));
    place.reply.request = 1;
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
