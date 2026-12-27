#include "ol_loader/request_file.hpp"

#include <utility>

#include <unistd.h>

#include "ol_loader/files.hpp"
#include "ol_loader/log.hpp"

namespace ol::loader {

RequestFile::RequestFile(CoreRequests &core, Paths paths) : core_(core), paths_(std::move(paths)) {
    unlink(paths_.request.c_str());
    unlink(paths_.reply.c_str());
}

void RequestFile::poll() {
    passReply();
    passRequest();
}

void RequestFile::passRequest() {
    if (access(paths_.request.c_str(), F_OK) != 0 || !core_.isFree()) {
        return;
    }
    const std::string text = readFile(paths_.request.c_str()).value_or("");
    unlink(paths_.request.c_str());
    const std::optional<RequestBox> request = parseRequest(text);
    if (!request) {
        log("request: not understood");
        return;
    }
    ticket_ = core_.send(*request);
    if (ticket_ != 0 && request->kind == RequestKind::Teleport) {
        log("request: teleport");
    }
}

void RequestFile::passReply() {
    if (ticket_ == 0) {
        return;
    }
    const std::optional<std::string> text = core_.answerTo(ticket_);
    if (!text) {
        return;
    }
    ticket_ = 0;
    if (!replaceFile(paths_.reply, *text)) {
        log("request: could not write ", paths_.reply);
    }
}

} // namespace ol::loader
