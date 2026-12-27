#include "core/outside_request.hpp"

#include "core/host.hpp"
#include "ol/game.hpp"
#include "ol/player.hpp"

namespace ol {

namespace {

uint32_t seen;

} // namespace

void resetOutsideRequests() {
    seen = host()->shared->request.count;
}

void updateOutsideRequests() {
    const RequestBox &box = host()->shared->request;
    const uint32_t count = __atomic_load_n(&box.count, __ATOMIC_ACQUIRE);
    if (count == seen) {
        return;
    }
    seen = count;
    if (isInPlay() && areKnown(needs<Player::teleportNeeds>)) {
        Player::teleport(box.place, box.hasHeight != 0 ? Arrival::Exact : Arrival::Ground);
    }
}

} // namespace ol
