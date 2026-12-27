#pragma once

#include "ol/types.hpp"

namespace ol {

/* Where another program wants the player to be. The loader reads it from a file, writes the place and then counts one
 * up. The core only reads. */
struct RequestBox {
    volatile uint32_t count;
    uint32_t hasHeight; /* 0 to stand on the ground there */
    Vec3 place;
};

} // namespace ol
