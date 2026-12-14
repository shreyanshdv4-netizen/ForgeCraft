// Forge Engine - background job system (worker thread pool) and object pool.
#pragma once
#include <atomic>
#include <condition_variable>
#include <deque>
#include <functional>
#include <mutex>
#include <thread>
#include <vector>

namespace forge {

// Fixed-size worker pool. Jobs carry a priority (lower = sooner); the queue is
// re-sorted lazily so the closest chunks are generated first.
class JobSystem {
public:
    using Job = std::function<void()>;
    explicit JobSystem(int workers);
    ~JobSystem();
    void submit(Job job, float priority = 0.f);
    // Drop all jobs that have not started yet.
    void clearPending();
    int pending();
    int workerCount() const { return (int)threads_.size(); }
    // Blocks until all queued and running jobs are finished (used by tests/save).
    void waitIdle();

private:
    struct Entry { float priority; Job job; };
    void workerLoop();
    std::vector<std::thread> threads_;
    std::vector<Entry> queue_;
    std::mutex mutex_;
    std::condition_variable cv_, idleCv_;
    int running_ = 0;
    bool quit_ = false;
};

// Simple free-list object pool for frequently created objects (particles, entities).
template <typename T>
class ObjectPool {
public:
    explicit ObjectPool(size_t capacity) : storage_(capacity), alive_(capacity, false) {
        free_.reserve(capacity);
        for (size_t i = capacity; i-- > 0;) free_.push_back(i);
    }
    T* acquire() {
        if (free_.empty()) return nullptr;
        size_t i = free_.back();
        free_.pop_back();
        alive_[i] = true;
        storage_[i] = T();
        return &storage_[i];
    }
    void release(T* p) {
        size_t i = (size_t)(p - storage_.data());
        if (i < storage_.size() && alive_[i]) { alive_[i] = false; free_.push_back(i); }
    }
    template <typename F> void forEach(F&& f) {
        for (size_t i = 0; i < storage_.size(); i++) if (alive_[i]) f(storage_[i]);
    }
    // Calls pred(obj); if it returns true the object is released.
    template <typename F> void releaseIf(F&& pred) {
        for (size_t i = 0; i < storage_.size(); i++)
            if (alive_[i] && pred(storage_[i])) { alive_[i] = false; free_.push_back(i); }
    }
    void clear() {
        free_.clear();
        for (size_t i = storage_.size(); i-- > 0;) { alive_[i] = false; free_.push_back(i); }
    }
    size_t aliveCount() const { return storage_.size() - free_.size(); }
    size_t capacity() const { return storage_.size(); }

private:
    std::vector<T> storage_;
    std::vector<bool> alive_;
    std::vector<size_t> free_;
};

}  // namespace forge
