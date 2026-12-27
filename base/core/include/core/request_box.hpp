#pragma once

#include "ol/types.hpp"

namespace ol {

/* What another program can ask for. */
enum class RequestKind : uint32_t { Teleport, ShowPage, UseRow, SetRow, Nothing /* the last one was withdrawn */ };

/* What another program wants from the menu. The loader writes it here and then counts one up. The core only reads. */
struct RequestBox {
    static constexpr int32_t mostSteps = 8;

    volatile uint32_t count;
    RequestKind kind;

    /* For a teleport. */
    uint32_t hasHeight; /* 0 to stand on the ground there */
    Vec3 place;

    /* For the others. */
    uint32_t id;              /* comes back in the answer */
    int32_t stepCount;        /* 0 for the first page */
    int32_t steps[mostSteps]; /* the rows that lead to the page */
    int32_t row;              /* on that page, or the first one to show */
    uint32_t label;           /* textKeyOf the row's label, in case the rows changed */
    double value;
};

/* The answer, as JSON. A long page takes several, so this only has to fit the longest row: a choice with the names of
 * all 64 parts that fit a car, about 4.5 KB. */
struct ReplyBox {
    static constexpr int32_t capacity = 0x2000;

    volatile uint32_t sequence; /* odd while the core is writing */
    uint32_t request;           /* the count of the request that this answers */
    uint32_t length;
    char text[capacity];
};

} // namespace ol
