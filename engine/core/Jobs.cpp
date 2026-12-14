#include "Jobs.h"

#include <algorithm>

namespace forge {

JobSystem::JobSystem(int workers) {
    if (workers < 1) workers = 1;
    for (int i = 0; i < workers; i++) threads_.emplace_back([this] { workerLoop(); });
}

JobSystem::~JobSystem() {
    {
        std::lock_guard<std::mutex> lk(mutex_);
        quit_ = true;
        queue_.clear();
    }
    cv_.notify_all();
    for (auto& t : threads_) t.join();
}

void JobSystem::submit(Job job, float priority) {
    {
        std::lock_guard<std::mutex> lk(mutex_);
        queue_.push_back({priority, std::move(job)});
    }
    cv_.notify_one();
}

void JobSystem::clearPending() {
    std::lock_guard<std::mutex> lk(mutex_);
    queue_.clear();
    if (running_ == 0) idleCv_.notify_all();
}

int JobSystem::pending() {
    std::lock_guard<std::mutex> lk(mutex_);
    return (int)queue_.size() + running_;
}

void JobSystem::waitIdle() {
    std::unique_lock<std::mutex> lk(mutex_);
    idleCv_.wait(lk, [this] { return queue_.empty() && running_ == 0; });
}

void JobSystem::workerLoop() {
    for (;;) {
        Job job;
        {
            std::unique_lock<std::mutex> lk(mutex_);
            cv_.wait(lk, [this] { return quit_ || !queue_.empty(); });
            if (quit_) return;
            // pick lowest priority value (closest work first)
            size_t best = 0;
            for (size_t i = 1; i < queue_.size(); i++)
                if (queue_[i].priority < queue_[best].priority) best = i;
            job = std::move(queue_[best].job);
            queue_[best] = std::move(queue_.back());
            queue_.pop_back();
            running_++;
        }
        job();
        {
            std::lock_guard<std::mutex> lk(mutex_);
            running_--;
            if (running_ == 0 && queue_.empty()) idleCv_.notify_all();
        }
    }
}

}  // namespace forge
