#pragma once

#include "core/request_box.hpp"

namespace ol {

/* Shows a page to another program, or uses one of its rows first. Returns whether settings may have changed. */
bool answerMenuRequest(const RequestBox &request, ReplyBox &reply);

/* Answers a request that shows no page. `problem` is why it was not done, or nullptr. */
void answerWithoutPage(const RequestBox &request, ReplyBox &reply, const char *problem);

} // namespace ol
