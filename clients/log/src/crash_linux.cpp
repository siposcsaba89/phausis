#include "log/crash.h"

#include <array>
#include <atomic>
#include <chrono>
#include <csignal>
#include <cstdint>
#include <cstdlib>
#include <ctime>
#include <exception>
#include <span>
#include <string>
#include <string_view>
#include <dlfcn.h>
#include <execinfo.h>
#include <fcntl.h>
#include <ucontext.h>
#include <unistd.h>
#ifdef __ANDROID__
#include <unwind.h>
#endif
#include "catch_crashes.h"
#include "log/log.h"
#include "log/log_files.h"

namespace fs = std::filesystem;

namespace logging
{
namespace
{
constexpr std::array SIGNALS = {SIGSEGV, SIGBUS, SIGFPE, SIGILL, SIGABRT};

/// All that a crash needs is made before, because then not even memory can be asked for.
struct Prepared
{
    std::string log;
    std::string crash_file;
    std::chrono::seconds from_utc{0};
    std::atomic<pid_t> thread = 0;
};
Prepared * prepared = nullptr;

class Text
{
public:
    Text & operator<<(std::string_view text)
    {
        for (const char c : text)
            if (m_size < m_text.size())
                m_text[m_size++] = c;
        return *this;
    }
    Text & number(uint64_t value, unsigned base = 10, size_t digits = 1)
    {
        std::array<char, 20> text;
        size_t start = text.size();
        do
            text[--start] = "0123456789abcdef"[value % base];
        while ((value /= base) > 0 || text.size() - start < digits);
        return *this << std::string_view(text.data() + start, text.size() - start);
    }
    void writeTo(int file) const
    {
        for (size_t done = 0; done < m_size;)
        {
            const ssize_t count = ::write(file, m_text.data() + done, m_size - done);
            if (count <= 0)
                return;
            done += size_t(count);
        }
    }
private:
    std::array<char, 1024> m_text;
    size_t m_size = 0;
};

void addTime(Text & text)
{
    using namespace std::chrono;
    timespec now;
    ::clock_gettime(CLOCK_REALTIME, &now);
    const sys_seconds time{seconds(now.tv_sec) + prepared->from_utc};
    const year_month_day day(floor<days>(time));
    const hh_mm_ss clock(time - floor<days>(time));
    text.number(uint64_t(int(day.year())), 10, 4) << "-";
    text.number(unsigned(day.month()), 10, 2) << "-";
    text.number(unsigned(day.day()), 10, 2) << " ";
    text.number(uint64_t(clock.hours().count()), 10, 2) << ":";
    text.number(uint64_t(clock.minutes().count()), 10, 2) << ":";
    text.number(uint64_t(clock.seconds().count()), 10, 2) << ".";
    text.number(uint64_t(now.tv_nsec / 1'000'000), 10, 3);
}

void addCause(Text & text, int signal, const siginfo_t & info)
{
    switch (signal)
    {
    case SIGSEGV: text << "access violation"; break;
    case SIGBUS: text << "a file in use could not be read"; break;
    case SIGFPE: text << "wrong calculation, such as a division by zero"; break;
    case SIGILL: text << "unknown processor instruction"; break;
    case SIGABRT: text << "std::terminate() or abort()"; break;
    }
    if ((signal == SIGSEGV || signal == SIGBUS) && info.si_code > 0) // otherwise another program has sent it
        (text << ", address 0x").number(reinterpret_cast<uintptr_t>(info.si_addr), 16);
    (text << " (signal ").number(uint64_t(signal)) << ")";
}

/// The name of the file without its folder, which could be private.
void addPlace(Text & text, const void * address)
{
    Dl_info module;
    if (::dladdr(address, &module) && module.dli_fname)
    {
        const std::string_view path = module.dli_fname;
        (text << path.substr(path.rfind('/') + 1) << "+0x").number(
            reinterpret_cast<uintptr_t>(address) - reinterpret_cast<uintptr_t>(module.dli_fbase), 16);
    }
    else
        (text << "0x").number(reinterpret_cast<uintptr_t>(address), 16);
}

const void * placeOf(const void * context)
{
    [[maybe_unused]] const mcontext_t & machine = static_cast<const ucontext_t *>(context)->uc_mcontext;
#if defined(__x86_64__)
    return reinterpret_cast<const void *>(machine.gregs[REG_RIP]);
#elif defined(__aarch64__)
    return reinterpret_cast<const void *>(machine.pc);
#else
    return nullptr;
#endif
}

#ifdef __ANDROID__
int readStackBefore33(std::span<void *> stack)
{
    struct Read
    {
        std::span<void *> stack;
        size_t count;
    } read{stack, 0};
    _Unwind_Backtrace([](_Unwind_Context * context, void * data) {
        Read & to = *static_cast<Read *>(data);
        if (to.count == to.stack.size())
            return _URC_END_OF_STACK;
        to.stack[to.count++] = reinterpret_cast<void *>(_Unwind_GetIP(context));
        return _URC_NO_REASON;
    }, &read);
    return int(read.count);
}
#endif

int readStack(std::span<void *> stack)
{
#ifdef __ANDROID__
    if (__builtin_available(android 33, *))
        return ::backtrace(stack.data(), int(stack.size()));
    return readStackBefore33(stack);
#else
    return ::backtrace(stack.data(), int(stack.size()));
#endif
}

void writeStack(int file, const void * place)
{
    std::array<void *, 100> stack;
    const int count = readStack(stack);
    int first = 0; // without the frames of this handler
    while (first < count && stack[size_t(first)] != place)
        ++first;
    for (int i = first < count ? first : 0; i < count; ++i)
    {
        Text line;
        addPlace(line, stack[size_t(i)]);
        (line << "\n").writeTo(file);
    }
}

void onCrash(int signal, siginfo_t * info, void * context)
{
    const pid_t own = ::gettid();
    pid_t first = 0;
    if (!prepared->thread.compare_exchange_strong(first, own) && first != own)
        for (;;)
            ::pause();
    std::signal(signal, SIG_DFL);
    if (first != own)
    {
        const void * place = placeOf(context);
        Text line;
        addTime(line);
        addCause(line << " error   The program crashed: ", signal, *info);
        addPlace(line << " at ", place);
        line << "\n";
        if (const int log = ::open(prepared->log.c_str(), O_WRONLY | O_APPEND | O_CLOEXEC); log >= 0)
        {
            line.writeTo(log);
            ::close(log);
        }
        if (const int file = ::open(prepared->crash_file.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600); file >= 0)
        {
            line.writeTo(file);
            writeStack(file, place);
            ::close(file);
        }
    }
    ::raise(signal); // waits until the return from here, then the system ends the program and can keep its own core file
}

[[noreturn]] void giveUp()
{
    try
    {
        if (const std::exception_ptr thrown = std::current_exception())
            std::rethrow_exception(thrown);
    }
    catch (const std::exception & thrown)
    {
        error("Unhandled exception: {}", thrown.what());
    }
    catch (...)
    {
    }
    std::abort();
}

std::chrono::seconds fromUtc()
{
    const std::time_t now = std::time(nullptr);
    std::tm local{};
    ::localtime_r(&now, &local);
    return std::chrono::seconds(local.tm_gmtoff);
}
}

void catchCrashes(const fs::path & log)
{
    keepNewest(log.parent_path(), CRASH_ENDING, {}, MOST_CRASHES - 1);
    prepared = new Prepared{log.native(), fs::path(log).replace_extension(CRASH_ENDING).native(), fromUtc()};
    std::array<void *, 1> stack;
    readStack(stack); // the first call loads a library

    static std::array<char, 64 << 10> own_stack; // for a crash that has used up the normal one
    const stack_t place{.ss_sp = own_stack.data(), .ss_flags = 0, .ss_size = own_stack.size()};
    ::sigaltstack(&place, nullptr);
    struct sigaction action{};
    action.sa_sigaction = onCrash;
    action.sa_flags = SA_SIGINFO | SA_ONSTACK;
    for (const int signal : SIGNALS)
        ::sigaction(signal, &action, nullptr);
    std::set_terminate(giveUp);
}

std::optional<int> writeCrashFile()
{
    return std::nullopt;
}
}
