#pragma once
#include "pch.h"

namespace NAT {

class ThreadPool {
public:
    explicit ThreadPool(size_t threads = std::thread::hardware_concurrency());
    ~ThreadPool();

    void Enqueue(std::function<void()> task);
    void WaitAll();
    size_t GetThreadCount() const { return workers.size(); }

private:
    std::vector<std::thread> workers;
    std::queue<std::function<void()>> tasks;
    std::mutex queueMutex;
    std::condition_variable condition;
    std::atomic<bool> stop;
    std::atomic<int> activeTasks;
    std::condition_variable allDone;
};

} // namespace NAT
