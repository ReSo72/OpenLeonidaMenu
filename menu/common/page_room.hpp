#pragma once

#include "ol/ol.hpp"

/* Room for what a page needs only while it is open, such as the names of its rows. All pages with much of that share
 * it, as only one of them is open at a time. Each fills it in `opened`, which also runs when the player comes back to
 * the page. A page with keepsRows or hasFixedRows must not use it, as a search opens those too, and neither must a
 * feature in its frames. */
struct PageRoom {
    static constexpr size_t capacity = 104'448;

    alignas(16) uint8_t bytes[capacity];
    const void *owner; /* stands for the type of what is there */
};

extern PageRoom pageRoom;

inline void *operator new(size_t /*size*/, PageRoom &room) noexcept {
    return room.bytes;
}

template <typename T> inline char pageRoomTag;

/* What a page keeps there. It starts as new after another page had the room. */
template <typename T> T &pageRoomFor() {
    static_assert(sizeof(T) <= PageRoom::capacity && alignof(T) <= alignof(PageRoom), "make the room larger");
    if (pageRoom.owner != &pageRoomTag<T>) {
        pageRoom.owner = &pageRoomTag<T>;
        return *new (pageRoom) T();
    }
    return *reinterpret_cast<T *>(pageRoom.bytes);
}
