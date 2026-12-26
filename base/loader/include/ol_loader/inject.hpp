#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>

#include "ol_loader/game.hpp"

/* The steps that put the core into the game, in order. Each logs what it did or what went wrong. There is another way
 * for a game that hides its code. */

namespace ol::loader {

/*
 * Allocates memory in the game near `hint`, which must be close enough to the game's code for a call.
 * A small stub in unused code space makes the game's own thread run mmap once, through the frame
 * hook; both are restored afterwards. Returns the address.
 */
std::optional<uint64_t> allocateInGame(const Game &game, uint64_t hint, size_t size);

/* Where the parts of the core are in the game. */
struct LoadedCore {
    static constexpr size_t trampolinesSize = 0x400;

    uint64_t trampolines; /* room for them */
    uint64_t codeHooks;   /* and for those of CodeHooks */
    uint64_t shared;      /* the SharedBlock */
    uint64_t tick;        /* the functions for the hooks */
    uint64_t pad;
    uint64_t render;
    uint64_t image;
    uint64_t sound;
    size_t runnableSize = 0; /* from the trampolines on, when only this part may be run */
};

/* Puts the core, its host table and the images in new memory inside the game. */
std::optional<LoadedCore> loadCore(const Game &game);

/* Points the game's frame, controller, render, image and sound calls at the core. If one fails, those
 * already in place are undone. */
bool installHooks(const Game &game, const LoadedCore &core);

/*
 * For a game that hides its code. The host table, the images and all that changes hands with the loader are in memory
 * that both have, so the loader does not have to write to the game while it runs. The code of the core cannot be run
 * yet.
 */
std::optional<LoadedCore> loadCoreBesideHidden(Game &game);

/* Lets the core run, and points the game's script, controller, render, image and sound calls at it. These are addresses
 * in the game's data. If one fails, those already in place are undone. */
bool installDataHooks(const Game &game, const LoadedCore &core);

} // namespace ol::loader
