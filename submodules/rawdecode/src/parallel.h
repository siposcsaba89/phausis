#pragma once

#include <algorithm>
#include <atomic>
#include <exception>
#include <system_error>
#include <thread>
#include <vector>

namespace rawdecode
{

/// Calls work(0) to work(count - 1) on several threads. An exception ends it early and is thrown again.
template <typename F>
void forEachInParallel(size_t count, size_t most_threads, F work)
{
    std::vector<std::exception_ptr> failures(count);
    std::atomic<size_t> next = 0;
    std::atomic<bool> has_failed = false;
    const auto run = [&]() {
        for (size_t i; !has_failed && (i = next++) < count;)
            try
            {
                work(i);
            }
            catch (...)
            {
                failures[i] = std::current_exception();
                has_failed = true;
            }
    };
    {
        const size_t wanted = std::min({count, most_threads, size_t(std::max(std::thread::hardware_concurrency(), 1u))});
        std::vector<std::jthread> threads;
        threads.reserve(wanted);
        try
        {
            while (threads.size() + 1 < wanted)
                threads.emplace_back(run);
        }
        catch (const std::system_error &)
        {
            /// Fewer threads do the same work.
        }
        run();
    }
    for (const std::exception_ptr & failure : failures)
        if (failure)
            std::rethrow_exception(failure);
}

}
