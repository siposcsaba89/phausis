#pragma once

#include <atomic>
#include <chrono>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include "app/update_tasks.h"

namespace desktop::dev
{
struct UpdateAnswers
{
    std::atomic<int> asked = 0;
    std::mutex mutex;
    model::Result<std::string> next;
    std::chrono::milliseconds delay{0};
};

inline UpdateSource simulatedUpdates(std::shared_ptr<UpdateAnswers> answers)
{
    return {.installed = {"1.0.0-beta.2", "linux", "https://example.org/latest.json"},
        .read = [answers = std::move(answers)](const std::string &) {
            ++answers->asked;
            std::unique_lock lock(answers->mutex);
            const auto delay = answers->delay;
            const auto next = answers->next;
            lock.unlock();
            std::this_thread::sleep_for(delay);
            return next;
        },
        .first_check_after = std::chrono::milliseconds(0),
        .question_after = std::chrono::milliseconds(1000)};
}
}
