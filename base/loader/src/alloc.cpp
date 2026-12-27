#include "ol_loader/inject.hpp"

#include <array>
#include <vector>

#include <unistd.h>

#include "ol_loader/log.hpp"
#include "ol_loader/stub.hpp"
#include "ol_loader/verify.hpp"

namespace ol::loader {

namespace {

/* The unused code space for the stub. */
using Cave = std::array<uint8_t, 0x80>;

/* Looks for it between the end of the game's code and the end of the page. Returns 0 when there is none. */
uint64_t findCave(const Game &game) {
    constexpr uint64_t mappedPage = 0x4000; /* the console maps files in larger pages than the processor's */
    const uint64_t codeEnd = game.address(addresses::codeEnd);
    const uint64_t start = (codeEnd + sizeof(Cave)) / sizeof(Cave) * sizeof(Cave);
    const uint64_t end = (codeEnd + mappedPage - 1) / mappedPage * mappedPage;
    std::vector<uint8_t> room(end - start);
    if (!game.process.readBytes(start, room)) {
        return 0;
    }
    const std::optional<size_t> place = findUnusedRoom(room, sizeof(Cave));
    return place ? start + *place : 0;
}

/* Waits for the game's thread to store the address of the new memory at its start. */
std::optional<uint64_t> waitForAddress(const Process &process, uint64_t hint) {
    constexpr int mostTries = 500;
    constexpr useconds_t pause = 10'000;
    for (int i = 0; i < mostTries && !process.isGone(); i++) {
        if (const uint64_t address = process.read<uint64_t>(hint).value_or(0)) {
            return address;
        }
        usleep(pause);
    }
    return std::nullopt;
}

/* Where the stub goes, and what it needs there. */
struct Site {
    uint64_t hook;
    CallCode original;
    uint64_t cave;
    uint64_t mmap;
    uint64_t lockAcquire;
};

enum class Outcome : uint8_t {
    Mapped,
    Elsewhere, /* the memory came, but not at the hint */
    NoAnswer,  /* the stub only writes to memory that it got, so this is all there is to see */
    Stopped,   /* the log has the reason */
};

struct Result {
    Outcome outcome;
    uint64_t address = 0;
};

/* Lets the game's thread run the stub, in place of the call at the frame hook. */
Outcome runStub(const Process &process, const Site &site, uint64_t hint) {
    if (!process.patch(site.hook, encodeCall(site.hook, site.cave))) {
        log("alloc: could not patch the frame hook site");
        return Outcome::Stopped;
    }
    const std::optional<uint64_t> address = waitForAddress(process, hint);
    const bool isRestored = process.patch(site.hook, site.original);
    if (!isRestored) {
        log("alloc: could not restore the frame hook site ", Hex{site.hook});
    }
    if (!address) {
        return isRestored ? Outcome::NoAnswer : Outcome::Stopped;
    }
    if (*address != hint) { /* the stub stores the address there, so anything else is not from it */
        log("alloc: found ", Hex{*address}, " at ", Hex{hint}, ", which is not from our mmap");
        return Outcome::Stopped;
    }
    return Outcome::Mapped;
}

/* Puts the stub into the cave for one run, and looks where the memory went if it is not at the hint. */
Result runMmap(const Process &process, const Site &site, uint64_t hint, size_t size) {
    const MachineCode stub = allocationStub(site.mmap, hint, size, site.lockAcquire);
    if (stub.size() > sizeof(Cave)) {
        log("alloc: stub does not fit in the code cave");
        return {.outcome = Outcome::Stopped};
    }
    const std::vector<MemoryRange> before = process.memory();
    Outcome outcome = Outcome::Stopped;
    if (process.patch(site.cave, stub)) {
        outcome = runStub(process, site, hint);
    } else {
        log("alloc: could not write the stub");
    }
    /* Any thread that is still in the stub gets time to leave it. */
    usleep(20'000);
    if (!process.patch(site.cave, Cave{})) {
        log("alloc: could not clear the code cave at ", Hex{site.cave});
    }
    if (outcome != Outcome::NoAnswer || before.empty()) {
        return {.outcome = outcome, .address = hint};
    }
    const auto isFromStub = [&process](uint64_t at) {
        return process.read<std::array<uint64_t, 2>>(at) == std::array<uint64_t, 2>{at, 0};
    };
    const std::optional<uint64_t> found = findNewRegion(before, process.memory(), size, isFromStub);
    if (!found) {
        return {.outcome = Outcome::NoAnswer};
    }
    return {.outcome = *found == hint ? Outcome::Mapped : Outcome::Elsewhere, .address = *found}; /* or just late */
}

/* Logs why the game's thread got no memory. It cannot leave an error code, as no place in the game is known to be free
 * for one. Asking for a single page in the same way tells whether it runs the stub at all. The game keeps such pages
 * until it closes, so this is only for a start that has failed. */
void explainNoAnswer(const Game &game, const Site &site, size_t size) {
    constexpr size_t onePage = 0x4000;
    const Process &process = game.process;
    const std::vector<MemoryRange> used = process.memory();
    const std::optional<uint64_t> place =
        isInside(used, game.base) ? chooseRegion(game.base, onePage, used) : std::nullopt;
    Outcome outcome = Outcome::NoAnswer;
    if (place && !process.isGone()) {
        outcome = runMmap(process, site, *place, onePage).outcome;
    }
    if (process.isGone()) {
        log("alloc: the game closed before its thread got memory");
    } else if (!place) {
        log("alloc: no memory came from the game's thread, and the game's memory is not known well enough to tell why");
    } else if (outcome == Outcome::NoAnswer) {
        log("alloc: the game's thread did not run the stub, or mmap gives it no memory at all, not even ", Hex{onePage},
            " bytes");
    } else if (outcome != Outcome::Stopped) {
        log("alloc: the game's thread runs the stub and got ", Hex{onePage}, " bytes, but not ", Hex{size},
            "; most likely the game has too little memory left");
    }
}

} // namespace

std::optional<uint64_t> allocateInGame(const Game &game, uint64_t hint, size_t size) {
    const Process &process = game.process;
    const uint64_t hook = game.address(addresses::frameHook);
    const uint64_t lockAcquire = game.address(addresses::lockAcquire);
    const uint64_t cave = findCave(game);
    if (cave == 0) {
        log("alloc: no unused room after the game's code at ", Hex{game.address(addresses::codeEnd)});
        return std::nullopt;
    }
    if (!isReachable(hook, cave)) {
        log("alloc: cave ", Hex{cave}, " is out of reach of ", Hex{hook});
        return std::nullopt;
    }

    uint64_t mmap = process.systemFunction("mmap");
    if (mmap == 0) {
        mmap = process.systemFunction("sceKernelMmap");
    }
    if (mmap == 0) {
        log("alloc: could not find mmap in pid ", process.id());
        return std::nullopt;
    }

    const auto original = process.read<CallCode>(hook);
    if (!original || !isCall(*original, hook, lockAcquire)) {
        log("alloc: frame hook site ", Hex{hook}, " is not the expected lock call");
        return std::nullopt;
    }
    const Site site = {.hook = hook, .original = *original, .cave = cave, .mmap = mmap, .lockAcquire = lockAcquire};
    const Result result = runMmap(process, site, hint, size);
    switch (result.outcome) {
    case Outcome::Mapped:
        log("alloc: mapped ", Hex{size}, " bytes at ", Hex{hint});
        return hint;
    case Outcome::Elsewhere:
        log("alloc: mmap gave ", Hex{result.address}, " instead of ", Hex{hint});
        break;
    case Outcome::NoAnswer:
        explainNoAnswer(game, site, size);
        break;
    case Outcome::Stopped:
        break;
    }
    return std::nullopt;
}

} // namespace ol::loader
