#pragma once

/* What other programs ask of the menu, through the RequestBox. */

namespace ol {

void resetOutsideRequests();

/* Call once per game frame, also outside of play: what is asked there is too late afterwards. Returns whether
 * settings may have changed. */
bool updateOutsideRequests();

} // namespace ol
