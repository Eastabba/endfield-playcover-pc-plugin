#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <cmath>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

#if defined(__APPLE__)
#include <pthread.h>
#include <sys/qos.h>
#endif

// Product-only display pacing.  The queue is deliberately independent from
// Metal objects: tests can drive Scheduler::step() with a virtual clock, while
// the product callback performs the real-layer nextDrawable/present operation
// on this class' dedicated thread.
namespace UFRFramePacerV1 {

struct TimingSummary {
    double p50=0,p95=0,p99=0,maximum=0;
    size_t sampleCount=0;
    uint64_t totalValid=0,missing=0;
};

// Fixed-size recent sample window. Callers own any synchronization needed for
// their containing state. Lifetime counts remain available after old samples
// rotate out.
struct FixedTimingWindow {
    static constexpr size_t kCapacity=240;
    std::array<double,kCapacity> samples{};
    size_t count=0,next=0;
    uint64_t totalValid=0,missing=0;

    void add(double value) {
        if(!std::isfinite(value)) {++missing;return;}
        samples[next]=value;
        next=(next+1)%kCapacity;
        if(count<kCapacity)++count;
        ++totalValid;
    }

    TimingSummary summary() const {
        TimingSummary result;
        result.sampleCount=count;
        result.totalValid=totalValid;
        result.missing=missing;
        if(!count)return result;
        std::array<double,kCapacity> sorted=samples;
        std::sort(sorted.begin(),sorted.begin()+count);
        const auto percentile=[&](double value) {
            return sorted[std::min(count-1,size_t(std::ceil(value*count)-1))];
        };
        result.p50=percentile(.50);
        result.p95=percentile(.95);
        result.p99=percentile(.99);
        result.maximum=sorted[count-1];
        return result;
    }
};

struct Entry {
    uint64_t ordinal = 0;
    std::shared_ptr<void> payload;
    std::shared_ptr<std::atomic<bool>> fiReady;
    double queuedAt = 0;
    bool candidate = false;
    bool generatedDone = false;
};

class Scheduler final {
public:
    using Present = std::function<bool(const std::shared_ptr<void>&, bool, double)>;
    using Drop = std::function<void(const std::shared_ptr<void>&)>;
    using OnQueuePop = std::function<void()>;

    static constexpr size_t kMaximumEntries = 4;
    // Independent FI completes after the source command buffer. Give one
    // additional output slot for that completion to become visible before
    // declaring the candidate starved. A single-slot timeout turns normal
    // GPU jitter near the 16.67-ms budget into systematic generated drops.
    static constexpr double kCandidateReadyWindowPeriods = 2.0;
    static constexpr double kSubmissionLeadPeriods = 2.0;

    Scheduler(double period, double anchor, Present present, Drop drop = {},
              double submissionLeadPeriods = kSubmissionLeadPeriods,
              OnQueuePop onQueuePop = {})
        : period_(period > 0 ? period : 1.0 / 120.0),
          nextGrid_(anchor > 0 ? anchor : 0),
          submissionLeadPeriods_(std::isfinite(submissionLeadPeriods) &&
                                 submissionLeadPeriods >= 1.0 &&
                                 submissionLeadPeriods <= 2.5
                                     ? submissionLeadPeriods
                                     : kSubmissionLeadPeriods),
          present_(std::move(present)), drop_(std::move(drop)), onQueuePop_(std::move(onQueuePop)) {}

    // A product stop may be requested by a presentation callback while the
    // worker is blocked in the producer/present callback. The callback path
    // must never wait for that worker; destruction on the owning thread joins
    // it and prevents std::thread from terminating the process.
    ~Scheduler() { stopAndDrain(); }

    bool enqueue(Entry entry) {
        bool overflow = false;
        {
            std::lock_guard<std::recursive_mutex> lock(queueMutex_);
            if (terminal_ || !entry.payload || (entry.candidate && !entry.fiReady)) return false;
            overflow = queue_.size() >= kMaximumEntries;
            if (overflow) {
                ++sourceOverflowDrops_;
                if (entry.candidate && !entry.generatedDone) ++generatedDropped_;
            } else {
                if (!entry.queuedAt) entry.queuedAt = nextGrid_;
                queue_.push_back(std::move(entry));
                queuedCount_.store(queue_.size(), std::memory_order_release);
            }
        }
        // Preserve the queued pairs and resolve only the incoming overflow.
        // Drop callbacks can take the presenter lock.
        if (overflow) {
            if (drop_) drop_(entry.payload);
        } else {
            notify();
        }
        return true;
    }

    // Advances at most one display grid point.  This is the deterministic
    // surface used by the CPU fixture and by the real pacing thread.
    bool step(double now) {
        Entry item;double target=0;bool generated=false;
        {
            std::lock_guard<std::recursive_mutex> lock(queueMutex_);
            if (terminal_ || inFlightPayload_ || !std::isfinite(now)) return false;
            if (!nextGrid_) nextGrid_ = now > 0 ? now : 1.0 / 120.0;
            if (now + period_ * submissionLeadPeriods_ < nextGrid_) return false;

            // Keep the tested production submission lead after a stall.
            if (now > nextGrid_ + period_ * .05) nextGrid_ = now + period_;
            target = nextGrid_;
            nextGrid_ += period_;
            if (queue_.empty()) {
                ++repeatOrMissedVsyncs_;
                return false;
            }

            Entry& front = queue_.front();
            if (front.candidate && !front.generatedDone) {
                generated = front.fiReady->load(std::memory_order_acquire);
                if (!generated) {
                    if (now - front.queuedAt <= period_ * (kCandidateReadyWindowPeriods + .05)) {
                        ++repeatOrMissedVsyncs_;
                        return false;
                    }
                    front.generatedDone = true;
                    ++generatedDropped_;
                    ++candidateTimeoutDrops_;
                    candidateTimeoutAgeMs_.add((now-front.queuedAt)*1000.0);
                }
            }
            item = front;
            inFlightPayload_ = item.payload;
            inFlightOrdinal_ = item.ordinal;
        }
        const bool presented=present_ && present_(item.payload, generated, target);
        std::shared_ptr<void> dropAfter;
        bool popped = false;
        {
            std::lock_guard<std::recursive_mutex> lock(queueMutex_);
            if (inFlightPayload_ && inFlightPayload_.get()==item.payload.get()) inFlightPayload_.reset();
            if (terminal_) {
                if (!queue_.empty()&&queue_.front().ordinal==item.ordinal) {
                    dropAfter=queue_.front().payload;queue_.pop_front();++drained_;popped=true;
                }
            } else if (presented) {
                ++pacerPresented_;
                if (!queue_.empty()&&queue_.front().ordinal==item.ordinal) {
                    if (generated) queue_.front().generatedDone = true;
                    else { queue_.pop_front(); popped = true; }
                }
            }
            queuedCount_.store(queue_.size(), std::memory_order_release);
        }
        if (popped && onQueuePop_) onQueuePop_();
        if(dropAfter&&drop_)drop_(dropAfter);
        return presented;
    }

    void requestStop() {
        std::vector<std::shared_ptr<void>> dropped;
        {
            std::lock_guard<std::recursive_mutex> lock(queueMutex_);
            terminal_ = true;
            running_.store(false, std::memory_order_release);
            std::deque<Entry> keep;
            while (!queue_.empty()) {
                Entry item=std::move(queue_.front());queue_.pop_front();
                if(inFlightPayload_&&item.ordinal==inFlightOrdinal_&&keep.empty()) keep.push_back(std::move(item));
                else {dropped.push_back(std::move(item.payload));++drained_;}
            }
            queue_=std::move(keep);
            queuedCount_.store(queue_.size(), std::memory_order_release);
        }
        cv_.notify_all();
        if (onQueuePop_) onQueuePop_();
        if(drop_)for(const auto& payload:dropped)drop_(payload);
    }

    void stopAndDrain() {
        requestStop();
        // Stop may be requested concurrently by a presentation callback and
        // the owning/render thread.  Moving the worker out while holding a
        // lifecycle mutex gives exactly one caller ownership of join(); a
        // second caller observes a non-joinable thread instead of racing
        // std::thread::join() and terminating the process with system_error.
        std::thread joiner;
        {
            std::lock_guard<std::mutex> lock(lifecycleMutex_);
            if (thread_.joinable() && thread_.get_id() != std::this_thread::get_id())
                joiner = std::move(thread_);
        }
        if (joiner.joinable()) joiner.join();
        // requestStop drains queued items. The in-flight callback retains its
        // item and resolves it after returning, even during another join.
    }

    uint64_t generatedDropped() const { std::lock_guard<std::recursive_mutex> lock(queueMutex_);return generatedDropped_; }
    size_t queuedCount() const { return queuedCount_.load(std::memory_order_acquire); }
    uint64_t sourceOverflowDrops() const { std::lock_guard<std::recursive_mutex> lock(queueMutex_);return sourceOverflowDrops_; }
    uint64_t candidateTimeoutDrops() const { std::lock_guard<std::recursive_mutex> lock(queueMutex_);return candidateTimeoutDrops_; }
    TimingSummary candidateTimeoutAgeSummary() const {
        std::lock_guard<std::recursive_mutex> lock(queueMutex_);
        return candidateTimeoutAgeMs_.summary();
    }
    uint64_t pacerPresented() const { std::lock_guard<std::recursive_mutex> lock(queueMutex_);return pacerPresented_; }
    uint64_t repeatOrMissedVsyncs() const { std::lock_guard<std::recursive_mutex> lock(queueMutex_);return repeatOrMissedVsyncs_; }
    uint64_t drained() const { std::lock_guard<std::recursive_mutex> lock(queueMutex_);return drained_; }
    double gridHz() const { return period_ > 0 ? 1.0 / period_ : 0; }
    double submissionLeadPeriods() const { return submissionLeadPeriods_; }
    size_t size() const { std::lock_guard<std::recursive_mutex> lock(queueMutex_);return queue_.size(); }

    void start(double (^nowBlock)(void), double lastPositivePresented = 0) {
        if (running_.exchange(true, std::memory_order_acq_rel)) return;
        const double anchor = lastPositivePresented > 0 ? lastPositivePresented : (nowBlock ? nowBlock() : 0);
        {
            std::lock_guard<std::recursive_mutex> lock(queueMutex_);
            terminal_ = false;
            nextGrid_ = anchor > 0 ? anchor : period_;
        }
        now_ = [nowBlock]() { return nowBlock ? nowBlock() : 0; };
        {
            std::lock_guard<std::mutex> lock(lifecycleMutex_);
            thread_ = std::thread([this] { run(); });
        }
    }

    void notify() {
        {
            std::lock_guard<std::recursive_mutex> lock(queueMutex_);
            ++wakeGeneration_;
        }
        cv_.notify_all();
    }

private:
    void run() {
#if defined(__APPLE__)
        pthread_set_qos_class_self_np(QOS_CLASS_USER_INTERACTIVE, 0);
#endif
        while (running_.load(std::memory_order_acquire)) {
            {
                std::unique_lock<std::recursive_mutex> lock(queueMutex_);
                const double wake = nextGrid_ - submissionLeadPeriods_ * period_;
                const double now = now_ ? now_() : 0;
                const double waitSeconds = std::max(0.0, wake - now);
                const auto generation = wakeGeneration_;
                cv_.wait_for(lock, std::chrono::microseconds(static_cast<int64_t>(waitSeconds * 1.e6)), [&] {
                    return !running_.load(std::memory_order_acquire) || wakeGeneration_ != generation;
                });
            }
            if (!running_.load(std::memory_order_acquire)) break;
            step(now_ ? now_() : 0);
        }
    }

    double period_ = 1.0 / 120.0;
    double nextGrid_ = 0;
    double submissionLeadPeriods_ = kSubmissionLeadPeriods;
    Present present_;
    Drop drop_;
    OnQueuePop onQueuePop_;
    std::deque<Entry> queue_;
    std::atomic<size_t> queuedCount_{0};
    std::shared_ptr<void> inFlightPayload_;
    uint64_t inFlightOrdinal_=0;
    std::function<double()> now_;
    std::thread thread_;
    std::mutex lifecycleMutex_;
    std::atomic<bool> running_{false};
    mutable std::recursive_mutex queueMutex_;
    std::condition_variable_any cv_;
    uint64_t wakeGeneration_ = 0;
    bool terminal_ = false;
    uint64_t generatedDropped_ = 0;
    uint64_t sourceOverflowDrops_ = 0;
    uint64_t candidateTimeoutDrops_ = 0;
    FixedTimingWindow candidateTimeoutAgeMs_;
    uint64_t pacerPresented_ = 0;
    uint64_t repeatOrMissedVsyncs_ = 0;
    uint64_t drained_ = 0;
};

} // namespace UFRFramePacerV1
