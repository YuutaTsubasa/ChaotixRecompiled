// See vs_crew.h.
#include "frontend/vs_crew.h"

#include <utility>

namespace chaotix::vs_race {

void Crew::start(int threads) {
    stop();
    for (int i = 0; i < threads; ++i) {
        hands_.push_back(std::make_unique<Hand>());
        Hand* h = hands_.back().get();
        h->thread = std::thread([h] {
            std::unique_lock<std::mutex> lock(h->mu);
            for (;;) {
                h->cv.wait(lock, [h] { return h->quit || h->job; });
                if (!h->job) return;
                lock.unlock();
                h->job();
                lock.lock();
                h->job = nullptr;
                h->cv.notify_all();
            }
        });
    }
}

void Crew::stop() {
    for (auto& h : hands_) {
        {
            std::lock_guard<std::mutex> lock(h->mu);
            h->quit = true;
        }
        h->cv.notify_all();
        h->thread.join();
    }
    hands_.clear();
}

void Crew::run(int i, std::function<void()> job) {
    if (i < 0 || i >= size()) {
        job();
        return;
    }
    Hand& h = *hands_[size_t(i)];
    {
        std::unique_lock<std::mutex> lock(h.mu);
        h.cv.wait(lock, [&h] { return !h.job; });
        h.job = std::move(job);
    }
    h.cv.notify_all();
}

void Crew::wait() {
    for (auto& h : hands_) {
        std::unique_lock<std::mutex> lock(h->mu);
        h->cv.wait(lock, [&h] { return !h->job; });
    }
}

} // namespace chaotix::vs_race
