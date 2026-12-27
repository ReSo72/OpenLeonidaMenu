#include "core/outside_request.hpp"

#include "core/host.hpp"
#include "core/remote_menu.hpp"
#include "ol/game.hpp"
#include "ol/player.hpp"

namespace ol {

namespace {

uint32_t seen;

/* Returns why the player stays, or nullptr. */
const char *teleport(const RequestBox &box) {
    if (!isInPlay()) {
        return "Get into the game world first.";
    }
    if (!areKnown(needs<Player::teleportNeeds>)) {
        return "This does not work in this version of the game.";
    }
    const bool isOnTheWay = Player::teleport(box.place, box.hasHeight != 0 ? Arrival::Exact : Arrival::Ground);
    return isOnTheWay ? nullptr : "The player cannot teleport now.";
}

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
    switch (box.kind) {
    case RequestKind::Teleport:
        answerWithoutPage(box, shared.reply, teleport(box));
        return false;
    case RequestKind::Nothing:
        return false;
    default:
        return answerMenuRequest(box, shared.reply);
    }
}

} // namespace ol
