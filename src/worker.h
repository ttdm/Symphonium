// A thread for what is too long for the interface. The tasks are done one by one, in the order.

#ifndef WORKER_H
#define WORKER_H

#include <condition_variable>
#include <deque>
#include <functional>
#include <mutex>
#include <thread>
#include <vector>

class Worker
{
public:
    using Result = std::function<void()>;  // run by the thread of the interface. Can be empty
    using Task = std::function<Result()>;  // run by the worker, must not use anything of the interface

    Worker() = default;
    ~Worker(); // does the remaining tasks first, but forgets their results

    void add(Task task);
    void applyResults(); // never waits
    void wait();         // until every task is done, then apply the results
    bool isBusy();       // false once the results can be applied

private:
    void run();
    std::thread thread; // started by the first task
    std::mutex mutex;
    std::condition_variable changed;
    std::deque<Task> tasks; // the first one is the current one
    std::vector<Result> results;
    bool isStopping = false;
};

#endif // WORKER_H
