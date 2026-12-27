#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <vector>

/* A game with memory of its own, at the addresses of the console. While there is one, Process reaches it. */
struct FakeGame {
    static constexpr uint64_t systemFunction = 0x800001230;
    static FakeGame *current;

    FakeGame() { current = this; }
    ~FakeGame() { current = nullptr; }
    FakeGame(const FakeGame &) = delete;
    FakeGame &operator=(const FakeGame &) = delete;

    void map(uint64_t address, size_t size);

    /* Where a byte of the game is, or nullptr. */
    uint8_t *find(uint64_t address);

    std::map<uint64_t, std::vector<uint8_t>> blocks;
    std::vector<std::string> log;
    std::function<void()> runFrame = [] {};
    bool isMemoryListed = true;
    bool isGone = false;
};
