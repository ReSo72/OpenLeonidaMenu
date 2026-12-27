#pragma once

#include "core/request_box.hpp"

namespace ol {

/* Shows a page to another program, or uses one of its rows first. Returns whether settings may have changed. */
bool answerMenuRequest(const RequestBox &request, ReplyBox &reply);

} // namespace ol
