#include "check.hpp"

#include "ol_loader/files.hpp"
#include "ol_loader/request_file.hpp"

#include <cstdlib>
#include <filesystem>

using namespace ol;
using namespace ol::loader;

namespace {

struct Place {
    std::string path = (std::filesystem::temp_directory_path() / "ol_test_request").string();
    RequestBox box = {};

    [[nodiscard]] RequestFile open() { return {Process(1), reinterpret_cast<uint64_t>(&box), path}; }
    void ask(const char *text) const { CHECK(replaceFile(path, text)); }
    [[nodiscard]] bool isFileThere() const { return std::filesystem::exists(path); }
};

} // namespace

TEST(readsWhereToGo) {
    const auto ground = parseRequest("teleport -1200.5 700\n");
    CHECK(ground.has_value());
    CHECK_EQUAL(ground->place.x, -1200.5F);
    CHECK_EQUAL(ground->place.y, 700.0F);
    CHECK(!ground->hasHeight);
    const auto exact = parseRequest("teleport 1 2 30.25");
    CHECK(exact.has_value());
    CHECK_EQUAL(exact->place.z, 30.25F);
    CHECK(exact->hasHeight);
}

TEST(refusesWhatIsNoPlace) {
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
