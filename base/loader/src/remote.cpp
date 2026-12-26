#include "ol_loader/remote.hpp"

#include <array>
#include <cerrno>

#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

#include "ol_loader/log.hpp"

namespace ol::loader::remote {

namespace {

/* The numbers of the system calls. */
enum class Call : uint64_t {
    Close = 6,
    GetProcessId = 20,
    Protect = 74,
    Lock = 203,
    Map = 477,
    OpenShared = 482,
};

using Arguments = std::array<uint64_t, 6>;

struct Answer {
    uint64_t value = 0;
    int error = 0;

    [[nodiscard]] bool isGood() const { return error == 0; }
    [[nodiscard]] bool isAddress() const {
        constexpr uint64_t lowest = 0x10000;
        constexpr uint64_t highest = 0x800000000000;
        return isGood() && value >= lowest && value < highest && value % pageSize == 0;
    }
};

/* A system call with a number that no library has a function for. */
Answer systemCall(uint64_t number, uint64_t first = 0, uint64_t second = 0, uint64_t third = 0) {
    register uint64_t fourth __asm__("r10") = 0;
    register uint64_t fifth __asm__("r8") = 0;
    register uint64_t sixth __asm__("r9") = 0;
    uint64_t value = 0;
    bool hasFailed = false;
    __asm__ volatile("syscall"
                     : "=a"(value), "=@ccc"(hasFailed), "+r"(fourth), "+r"(fifth), "+r"(sixth)
                     : "a"(number), "D"(first), "S"(second), "d"(third)
                     : "rcx", "r11", "memory");
    return {.value = value, .error = hasFailed ? static_cast<int>(value) : 0};
}

Answer callIn(pid_t process, Call call, const Arguments &arguments = {}) {
    constexpr uint64_t callInProcess = 0x500000027;
    return systemCall(callInProcess, static_cast<uint32_t>(process), static_cast<uint64_t>(call),
                      reinterpret_cast<uint64_t>(arguments.data()));
}

} // namespace

bool isAvailable(pid_t process) {
    /* The system itself only looks at the lower half, and takes it for getppid, which is never 0. */
    constexpr uint64_t areYouThere = 0xffffffff00000027;
    const Answer presence = systemCall(areYouThere);
    if (!presence.isGood() || presence.value != 0) {
        return false;
    }
    const Answer id = callIn(process, Call::GetProcessId);
    return id.isGood() && id.value == static_cast<uint64_t>(process);
}

bool protect(pid_t process, uint64_t address, size_t size, int protection) {
    const Answer answer =
        callIn(process, Call::Protect, {address, wholePages(size), static_cast<uint64_t>(protection)});
    if (!answer.isGood()) {
        log("remote: could not give ", Hex{address}, " the protection ", protection, ": error ", answer.error);
    }
    return answer.isGood();
}

bool lock(pid_t process, uint64_t address, size_t size) {
    const Answer answer = callIn(process, Call::Lock, {address, wholePages(size)});
    if (!answer.isGood()) {
        log("remote: could not lock ", Hex{size}, " bytes at ", Hex{address}, ": error ", answer.error);
    }
    return answer.isGood();
}

std::optional<uint64_t> allocate(pid_t process, size_t size) {
    constexpr uint64_t noFile = ~uint64_t{0};
    const Answer memory =
        callIn(process, Call::Map, {0, wholePages(size), PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, noFile});
    if (!memory.isAddress()) {
        log("remote: pid ", process, " got no ", Hex{size}, " bytes: ", Hex{memory.value}, ", error ", memory.error);
        return std::nullopt;
    }
    return lock(process, memory.value, size) ? std::optional(memory.value) : std::nullopt;
}

std::optional<SharedMemory> share(pid_t process, size_t size) {
    SharedMemory memory = {.size = wholePages(size)};
    std::array<char, 64> name;
    TextWriter(name.data(), name.size()).append("/openleonida-", int{getpid()});
    const int file = shm_open(name.data(), O_RDWR | O_CREAT | O_EXCL, 0666);
    if (file < 0) {
        log("remote: no shared memory: error ", errno);
        return std::nullopt;
    }
    /* The game runs as another user. */
    void *const here = fchmod(file, 0666) == 0 && ftruncate(file, static_cast<off_t>(memory.size)) == 0
                           ? mmap(nullptr, memory.size, PROT_READ | PROT_WRITE, MAP_SHARED, file, 0)
                           : MAP_FAILED;
    close(file);
    if (here == MAP_FAILED) {
        log("remote: could not use the shared memory: error ", errno);
        shm_unlink(name.data());
        return std::nullopt;
    }
    memory.here = static_cast<uint8_t *>(here);

    const Answer opened = callIn(process, Call::OpenShared, {reinterpret_cast<uint64_t>(name.data()), O_RDWR});
    if (opened.isGood()) {
        const Answer there =
            callIn(process, Call::Map, {0, memory.size, PROT_READ | PROT_WRITE, MAP_SHARED, opened.value});
        callIn(process, Call::Close, {opened.value});
        memory.there = there.isAddress() ? there.value : 0;
    }
    shm_unlink(name.data());
    if (memory.there == 0) {
        log("remote: pid ", process, " could not get the shared memory: error ", opened.error);
        munmap(here, memory.size);
        return std::nullopt;
    }
    return memory;
}

} // namespace ol::loader::remote
