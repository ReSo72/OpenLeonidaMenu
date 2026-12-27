#include "check.hpp"

#include "common/page_room.hpp"

/* The room that pages with much on them share. */

namespace {

struct Numbers {
    int32_t values[4] = {1, 2, 3, 4};
};

struct Letters {
    char text[16] = "abc";
};

} // namespace

TEST(aPageFindsItsRoomAsItLeftIt) {
    pageRoomFor<Numbers>().values[2] = 9;
    CHECK_EQUAL(pageRoomFor<Numbers>().values[2], 9);
}

TEST(theRoomStartsAsNewAfterAnotherPage) {
    pageRoomFor<Numbers>().values[2] = 9;
    CHECK_EQUAL(pageRoomFor<Letters>().text[1], 'b');
    CHECK_EQUAL(pageRoomFor<Numbers>().values[2], 3);
    CHECK_EQUAL(pageRoomFor<Numbers>().values[3], 4);
}
