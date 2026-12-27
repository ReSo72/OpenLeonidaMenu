#include "check.hpp"

#include "ol_loader/stub.hpp"

#include <algorithm>
#include <array>

#include <sys/mman.h>

/* The trampolines, byte for byte as they are known to work in the game. The two addresses are easy to find in them. */

using namespace ol::loader;

namespace {

constexpr uint64_t first = 0x1122334455667788;
constexpr uint64_t second = 0x99aabbccddeeff00;

std::string hex(const MachineCode &code) {
    std::string text;
    for (const uint8_t byte : code) {
        text += "0123456789abcdef"[byte >> 4];
        text += "0123456789abcdef"[byte & 0xf];
    }
    return text;
}

} // namespace

TEST(theFrameTrampoline) {
    CHECK_EQUAL(hex(frameTrampoline(first, second)), "4883ec0848b8"
                                                     "8877665544332211"
                                                     "ffd048b8"
                                                     "00ffeeddccbbaa99"
                                                     "ffd04883c408c3");
}

TEST(thePadTrampoline) {
    CHECK_EQUAL(hex(padTrampoline(first, second)),
                "53415441554889f348b8"
                "8877665544332211"
                "ffd04189c585c0753a8b3b0fb6730483ee800fb6530583ea800fb64b0683e980440fb643074183e88048b8"
                "00ffeeddccbbaa99"
                "ffd089c1f7d1210b48c1e820668943064489e8415d415c5bc3");
}

TEST(theRenderTrampoline) {
    CHECK_EQUAL(hex(renderTrampoline(first, second)), "5341544883ec084889fb48b8"
                                                      "8877665544332211"
                                                      "ffd04989c44889df48b8"
                                                      "00ffeeddccbbaa99"
                                                      "ffd04c89e04883c408415c5bc3");
}

TEST(theImageTrampoline) {
    CHECK_EQUAL(hex(imageTrampoline(first, second)),
                "4883ec3848893c244889742408488954241048894c24184c894424204c894c242848b8"
                "00ffeeddccbbaa99"
                "ffd04885c07529488b3c24488b742408488b542410488b4c24184c8b4424204c8b4c242848b8"
                "8877665544332211"
                "ffd04883c438c3");
}

TEST(theSoundTrampoline) {
    CHECK_EQUAL(hex(soundTrampoline(first, second)), "5341544883ec084889fb48b8"
                                                     "8877665544332211"
                                                     "ffd04989c44889df0fb6f048b8"
                                                     "00ffeeddccbbaa99"
                                                     "ffd04c89e04883c408415c5bc3");
}

TEST(theCodeTrampoline) {
    constexpr uint8_t replaced[] = {0x55, 0x48, 0x89, 0xe5, 0x41, 0x57};
    const std::string restored = "415f415e415d415c415b415a415941585f5e5d5b5a59589d488da42480000000";
    CHECK_EQUAL(hex(codeTrampoline(first, replaced, second)),
                "488d6424809c50515253555657415041514152415341544155415641574889e34889e74883e4f04881ec00020000"
                "480fae0424fc48b8"
                "8877665544332211"
                "ffd0480fae0c244889dc84c07521" +
                    restored + "c3" + restored +
                    "554889e54157"
                    "ff2500000000"
                    "00ffeeddccbbaa99");
}

TEST(theAllocationStub) {
    CHECK_EQUAL(hex(allocationStub(first, 0x10000000, 0x18a000, second)),
                "5748bf000000100000000048be00a0180000000000ba07000000b90210000049c7c0ffffffff4531c948b8"
                "8877665544332211"
                "ffd0483d00f0ffff73034889005f48b8"
                "00ffeeddccbbaa99"
                "ffe0");
}

#ifdef __x86_64__

namespace {

/* What the stub called, in place of the console's mmap and the game's lock. */
struct Calls {
    std::array<uint64_t, 6> mmap;
    uint64_t result; /* of mmap */
    uint64_t lock;
    int count;
    bool isAligned;
};

Calls calls;

bool isStackAligned() {
    return reinterpret_cast<uintptr_t>(__builtin_frame_address(0)) % 16 == 0;
}

uint64_t recordMmap(uint64_t address, uint64_t size, uint64_t protection, uint64_t flags, uint64_t file, uint64_t at) {
    calls.mmap = {address, size, protection, flags, file, at};
    calls.isAligned = isStackAligned();
    calls.count++;
    return calls.result;
}

void recordLock(uint64_t lock) {
    calls.lock = lock;
    calls.isAligned = calls.isAligned && isStackAligned();
    calls.count++;
}

/* Runs the stub here with a result for its mmap. */
void runAllocationStub(uint64_t hint, uint64_t result) {
    constexpr size_t page = 0x4000;
    constexpr size_t start = 0x40;
    void *const memory = mmap(nullptr, page, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANON, -1, 0);
    CHECK(memory != MAP_FAILED);
    const MachineCode stub =
        allocationStub(reinterpret_cast<uint64_t>(recordMmap), hint, 0x18a000, reinterpret_cast<uint64_t>(recordLock));
    std::ranges::copy(stub, static_cast<uint8_t *>(memory) + start);
    calls = {.mmap = {}, .result = result, .lock = 0, .count = 0, .isAligned = false};
    reinterpret_cast<void (*)(uint64_t)>(static_cast<uint8_t *>(memory) + start)(0x1234);
    munmap(memory, page);
    CHECK((calls.mmap == std::array<uint64_t, 6>{hint, 0x18a000, 7, 0x1002, ~uint64_t{0}, 0}));
    CHECK_EQUAL(calls.lock, 0x1234);
    CHECK_EQUAL(calls.count, 2);
    CHECK(calls.isAligned);
}

} // namespace

TEST(theAllocationStubWritesOnlyToItsMemory) {
    std::array<uint64_t, 2> hint = {};
    std::array<uint64_t, 2> other = {};
    const auto at = reinterpret_cast<uint64_t>(hint.data());
    const auto elsewhere = reinterpret_cast<uint64_t>(other.data());
    for (const uint64_t failure : {~uint64_t{0}, ~uint64_t{0} - 11, ~uint64_t{0xfff}}) {
        runAllocationStub(at, failure);
        CHECK_EQUAL(hint[0], 0);
    }
    runAllocationStub(at, elsewhere);
    CHECK_EQUAL(hint[0], 0);
    CHECK((other == std::array<uint64_t, 2>{elsewhere, 0}));
    runAllocationStub(at, at);
    CHECK((hint == std::array<uint64_t, 2>{at, 0}));
}

#endif
