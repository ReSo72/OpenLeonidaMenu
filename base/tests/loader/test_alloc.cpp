#include "check.hpp"
#include "fake_process.hpp"

#include "ol_loader/inject.hpp"
#include "ol_loader/verify.hpp"

#include <algorithm>
#include <cstring>
#include <memory>

using namespace ol;
using namespace ol::loader;

namespace {

constexpr uint64_t base = 0x400000;
constexpr uint64_t hook = 0x500000;
constexpr uint64_t lockAcquire = 0x401050;
constexpr uint64_t codeEnd = 0x50a2dc;
constexpr uint64_t hint = 0x10000000;
constexpr size_t size = 0x33d000;

/* A game whose thread comes by the frame hook once in each frame, and gets memory from `mmap`, or 0. */
struct Place {
    FakeGame fake;
    std::unique_ptr<Build> build = std::make_unique<Build>();
    std::function<uint64_t(uint64_t at, size_t size)> mmap;
    int runs = 0;

    Place() {
        build->imageBase = base;
        build->value[addresses::codeEnd.index] = codeEnd;
        build->value[addresses::frameHook.index] = hook;
        build->value[addresses::lockAcquire.index] = lockAcquire;
        fake.map(base, 0x10c000);
        static_cast<void>(Process(1).write(hook, encodeCall(hook, lockAcquire)));
        fake.runFrame = [this] { passHook(); };
    }

    void passHook() {
        const auto code = Process(1).read<CallCode>(hook);
        if (isCall(*code, hook, lockAcquire)) {
            return;
        }
        int32_t distance = 0;
        std::memcpy(&distance, &(*code)[1], sizeof distance);
        const uint64_t stub = hook + sizeof(CallCode) + distance;
        const uint64_t wanted = Process(1).read<uint64_t>(stub + 3).value_or(0);
        const size_t length = Process(1).read<uint64_t>(stub + 13).value_or(0);
        runs++;
        if (const uint64_t address = mmap(wanted, length)) {
            fake.map(address, length);
            static_cast<void>(Process(1).write(address, bytesOf(address)));
        }
    }

    std::optional<uint64_t> allocate() {
        const Game game = {.process = Process(1), .title = "", .build = build.get(), .base = base};
        return allocateInGame(game, hint, size);
    }

    /* Whether the game's code is as it was. */
    [[nodiscard]] bool isRestored() const {
        const auto call = Process(1).read<CallCode>(hook);
        const auto room = Process(1).read<std::array<uint8_t, 0x50c000 - codeEnd>>(codeEnd);
        return isCall(*call, hook, lockAcquire) && std::ranges::count(*room, 0) == std::ssize(*room);
    }
};

} // namespace

TEST(allocatesAtTheHint) {
    Place place;
    place.mmap = [](uint64_t at, size_t) { return at; };
    CHECK(place.allocate() == hint);
    CHECK_EQUAL(place.runs, 1);
    CHECK_EQUAL(place.fake.log.back(), "alloc: mapped 0x33d000 bytes at 0x10000000");
    CHECK(place.isRestored());
}

TEST(saysThatTheMemoryIsElsewhere) {
    Place place;
    place.mmap = [&place](uint64_t, size_t) { return place.runs == 1 ? 0x880000000 : 0; };
    CHECK(!place.allocate());
    CHECK_EQUAL(place.fake.log.back(), "alloc: mmap gave 0x880000000 instead of 0x10000000");
    CHECK(place.isRestored());
}

TEST(saysThatTheGameHasTooLittleMemory) {
    Place place;
    place.mmap = [](uint64_t at, size_t length) { return length < size ? at : 0; };
    CHECK(!place.allocate());
    CHECK_EQUAL(place.fake.log.size(), 1);
    CHECK_EQUAL(place.fake.log.back(), "alloc: the game's thread runs the stub and got 0x4000 bytes, but not 0x33d000; "
                                       "most likely the game has too little memory left");
    CHECK(place.isRestored());
}

TEST(saysThatTheStubDidNotRun) {
    Place place;
    place.fake.runFrame = [] {};
    CHECK(!place.allocate());
    CHECK_EQUAL(place.fake.log.back(), "alloc: the game's thread did not run the stub, or mmap gives it no memory at "
                                       "all, not even 0x4000 bytes");
    CHECK(place.isRestored());
}

TEST(asksForNoMoreWhenTheMemoryIsNotKnown) {
    Place place;
    place.fake.isMemoryListed = false;
    size_t least = size;
    place.mmap = [&least](uint64_t, size_t length) {
        least = std::min(least, length);
        return 0;
    };
    CHECK(!place.allocate());
    CHECK_EQUAL(least, size);
    CHECK_EQUAL(place.fake.log.back(), "alloc: no memory came from the game's thread, and the game's memory is not "
                                       "known well enough to tell why");
}

TEST(saysThatTheGameClosed) {
    Place place;
    place.mmap = [&place](uint64_t, size_t) {
        place.fake.isGone = true;
        return 0;
    };
    CHECK(!place.allocate());
    CHECK_EQUAL(place.runs, 1);
    CHECK_EQUAL(place.fake.log.back(), "alloc: the game closed before its thread got memory");
}
