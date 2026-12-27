#include "fake_process.hpp"

#include "ol_loader/log.hpp"
#include "ol_loader/process.hpp"

#include <algorithm>
#include <cstring>

#include <unistd.h>

/* The game is this program, or a FakeGame. */

using namespace ol::loader;

FakeGame *FakeGame::current = nullptr;

void FakeGame::map(uint64_t address, size_t size) {
    blocks[address].resize(size);
}

uint8_t *FakeGame::find(uint64_t address) {
    const auto next = blocks.upper_bound(address);
    if (next == blocks.begin()) {
        return nullptr;
    }
    auto &[start, bytes] = *std::prev(next);
    return address - start < bytes.size() ? &bytes[address - start] : nullptr;
}

bool Process::readBytes(uint64_t address, std::span<uint8_t> out) const {
    if (!FakeGame::current) {
        std::memcpy(out.data(), reinterpret_cast<const void *>(address), out.size());
        return true;
    }
    for (uint8_t &byte : out) {
        const uint8_t *const from = FakeGame::current->find(address++);
        byte = from ? *from : 0; /* as the debugger of the console does */
    }
    return true;
}

bool Process::write(uint64_t address, Bytes bytes) const {
    if (!FakeGame::current) {
        std::memcpy(reinterpret_cast<void *>(address), bytes.data(), bytes.size());
        return true;
    }
    return std::ranges::all_of(bytes, [&address](uint8_t byte) {
        uint8_t *const to = FakeGame::current->find(address++);
        if (to) {
            *to = byte;
        }
        return to != nullptr;
    });
}

bool Process::writeVerified(uint64_t address, Bytes bytes) const {
    return write(address, bytes);
}

bool Process::patch(uint64_t address, Bytes bytes) const {
    return write(address, bytes);
}

std::vector<MemoryRange> Process::memory() const {
    std::vector<MemoryRange> ranges;
    if (FakeGame::current->isMemoryListed) {
        for (const auto &[start, bytes] : FakeGame::current->blocks) {
            ranges.push_back({.start = start, .end = start + bytes.size()});
        }
    }
    return ranges;
}

bool Process::isGone() const {
    return FakeGame::current->isGone;
}

uint64_t Process::systemFunction(const char * /*name*/) const {
    return FakeGame::systemFunction;
}

/* No time passes here, but the game gets its turn. */
extern "C" int usleep(useconds_t /*time*/) {
    if (FakeGame::current) {
        FakeGame::current->runFrame();
    }
    return 0;
}

void ol::loader::detail::logLine(const char *line) {
    if (FakeGame::current) {
        FakeGame::current->log.emplace_back(line);
    }
}
