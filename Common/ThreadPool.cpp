#include "pch.h"
#include "ThreadPool.h"

namespace NAT {

ThreadPool::ThreadPool(size_t threads) : stop(false), activeTasks(0) {
    for (size_t i = 0; i < threads; ++i) {
        workers.emplace_back([this] {
            while (true) {
                std::function<void()> task;

                {
                    std::unique_lock<std::mutex> lock(queueMutex);
                    condition.wait(lock, [this] {
                        return stop || !tasks.empty();
                    });

                    if (stop && tasks.empty()) return;

                    task = std::move(tasks.front());
                    tasks.pop();
                }

                ++activeTasks;
                task();
                --activeTasks;
                allDone.notify_one();
            }
        });
    }
}

ThreadPool::~ThreadPool() {
    {
        std::unique_lock<std::mutex> lock(queueMutex);
        stop = true;
    }
    condition.notify_all();
    for (auto& worker : workers) {
        worker.join();
    }
}

void ThreadPool::Enqueue(std::function<void()> task) {
    {
        std::unique_lock<std::mutex> lock(queueMutex);
        tasks.emplace(std::move(task));
    }
    condition.notify_one();
}

void ThreadPool::WaitAll() {
    std::unique_lock<std::mutex> lock(queueMutex);
    allDone.wait(lock, [this] {
        return tasks.empty() && activeTasks == 0;
    });
}

} // namespace NAT
