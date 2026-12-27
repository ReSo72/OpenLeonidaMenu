#include "core/outside_request.hpp"

#include "core/host.hpp"
#include "core/remote_menu.hpp"
#include "ol/game.hpp"
#include "ol/player.hpp"

namespace ol {

namespace {

uint32_t seen;

} // namespace

void resetOutsideRequests() {
    seen = host()->shared->request.count;
}

bool updateOutsideRequests() {
    SharedBlock &shared = *host()->shared;
    const RequestBox &box = shared.request;
    const uint32_t count = __atomic_load_n(&box.count, __ATOMIC_ACQUIRE);
    if (count == seen) {
        return false;
    }
    seen = count;
    if (box.kind != RequestKind::Teleport) {
        return answerMenuRequest(box, shared.reply);
    }
    if (isInPlay() && areKnown(needs<Player::teleportNeeds>)) {
        Player::teleport(box.place, box.hasHeight != 0 ? Arrival::Exact : Arrival::Ground);
    }
    return false;
}

} // namespace ol
