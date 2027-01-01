#include "worker.h"

#include <utility>

Worker::~Worker()
{
    if (!thread.joinable()) return;
    {
        const std::lock_guard lock(mutex);
        isStopping = true;
    }
    changed.notify_all();
    thread.join();
}

void Worker::add(Task task)
{
    {
        const std::lock_guard lock(mutex);
        tasks.push_back(std::move(task));
    }
    if (!thread.joinable()) thread = std::thread(&Worker::run, this);
    changed.notify_all();
}

void Worker::run()
{
    std::unique_lock lock(mutex);
    while (true)
    {
        changed.wait(lock, [this]() { return isStopping || !tasks.empty(); });
        if (tasks.empty()) return;
        const Task task = tasks.front();
        lock.unlock();
        Result result = task();
        lock.lock();
        tasks.pop_front();
        if (result) results.push_back(std::move(result));
        changed.notify_all();
    }
}

void Worker::applyResults()
{
    std::vector<Result> ready;
    {
        const std::lock_guard lock(mutex);
        ready.swap(results);
    }
    for (const Result &result : ready) result();
}

void Worker::wait()
{
    {
        std::unique_lock lock(mutex);
        changed.wait(lock, [this]() { return tasks.empty(); });
    }
    applyResults();
}

bool Worker::isBusy()
{
    const std::lock_guard lock(mutex);
    return !tasks.empty();
}
