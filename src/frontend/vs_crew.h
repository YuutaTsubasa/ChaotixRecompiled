// The other games of a VS RACE on one screen (issue #203), each run on a
// thread of its own beside player 1's: a frame is started for each, and
// waited for before anything of theirs is read. What a game touches is its
// own (its Machine, RecompState and recorder); whoever gives one a job sees to
// that.
#pragma once
#include <condition_variable>
#include <functional>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

namespace chaotix::vs_race {

class Crew {
public:
    Crew() = default;
    ~Crew() { stop(); }
    Crew(const Crew&) = delete;
    Crew& operator=(const Crew&) = delete;

    // So many threads (none: run() does the job itself).
    void start(int threads);
    void stop();
    int size() const { return int(hands_.size()); }
    // Has thread `i` do `job` (its last one is done: wait()).
    void run(int i, std::function<void()> job);
    void wait();

private:
    struct Hand {
        std::mutex mu;
        std::condition_variable cv;
        std::function<void()> job;   // null: idle
        bool quit = false;
        std::thread thread;
    };
    std::vector<std::unique_ptr<Hand>> hands_;
};

} // namespace chaotix::vs_race
