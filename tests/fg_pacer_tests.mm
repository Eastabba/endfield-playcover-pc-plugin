#include <cstdio>
#include <cstdlib>
#include <memory>
#include <string>
#include <thread>
#include <vector>
#include "UFRFramePacer.hpp"

namespace P = UFRFramePacerV1;
static void require(bool value, const char *message) {
    if (!value) { std::fprintf(stderr, "FAIL: %s\n", message); std::exit(1); }
}
static std::shared_ptr<std::atomic<bool>> ready(bool value) {
    return std::make_shared<std::atomic<bool>>(value);
}

int main() {
    std::vector<std::string> order;
    auto present = [&order](const std::shared_ptr<void>&, bool generated, double) {
        order.push_back(generated ? "generated" : "real"); return true;
    };
    P::Scheduler scheduler(0.01, 1.0, present);
    auto candidate = std::make_shared<int>(1);
    auto candidateReady = ready(false);
    require(scheduler.enqueue({1, candidate, candidateReady, 1.0, true, false}), "candidate enqueued");
    require(!scheduler.step(1.0), "FI gate blocks first grid point");
    require(scheduler.repeatOrMissedVsyncs() == 1, "blocked grid is counted");
    scheduler.notify();
    scheduler.step(1.009);
    require(order.empty(), "exact one-period boundary does not drop generation");
    require(!scheduler.step(1.02), "one delayed grid still waits for FI completion");
    require(scheduler.generatedDropped() == 0, "one delayed grid is not counted as a drop");
    // The test flag is shared with the queued entry, as it is in production
    // when the independent FI command buffer completes.
    candidateReady->store(true, std::memory_order_release);
    require(scheduler.step(1.03), "delayed FI is presented once it completes");
    require(order.size() == 1 && order[0] == "generated", "delayed candidate keeps generated-first ordering");
    require(scheduler.step(1.04), "the real half follows the delayed generated frame");
    require(order.size() == 2 && order[1] == "real", "delayed pair presents its real half");

    bool independentGPUCompleted=false;
    unsigned waitEncodes=0,dropsOnStop=0;
    auto eventSubmitted=ready(false);
    P::Scheduler eventPacer(.01,1.0,[&](const std::shared_ptr<void>&,bool generated,double) {
        require(generated&&!independentGPUCompleted,"event-backed copy submits before FI CPU completion");
        ++waitEncodes;
        return true;
    },[&](const std::shared_ptr<void>&){++dropsOnStop;});
    require(eventPacer.enqueue({1,candidate,eventSubmitted,1.0,true,false}),"event candidate enqueues");
    eventSubmitted->store(true,std::memory_order_release); // FI commit, with GPU signal encoded
    require(eventPacer.step(1.0)&&waitEncodes==1,"first grid submits the event wait without a completion round trip");
    independentGPUCompleted=true; // an error then stops scheduling and drops the remaining half
    eventPacer.requestStop();
    require(!eventPacer.step(1.01)&&waitEncodes==1&&dropsOnStop==1,"error stops submissions and drains the queued half");

    P::Scheduler lateDrop(0.01, 1.0, present);
    auto lateCandidate = ready(false);
    lateDrop.enqueue({3, std::make_shared<int>(3), lateCandidate, 1.0, true, false});
    lateDrop.step(1.0);lateDrop.step(1.01);lateDrop.step(1.02);lateDrop.step(1.03);
    require(lateDrop.generatedDropped() == 1 && lateDrop.candidateTimeoutDrops() == 1 &&
            lateDrop.sourceOverflowDrops() == 0, "FI starvation is counted separately from overflow");
    const auto timeoutAge=lateDrop.candidateTimeoutAgeSummary();
    require(timeoutAge.sampleCount==1&&timeoutAge.totalValid==1&&timeoutAge.missing==0,
            "timeout age records one valid sample");
    require(timeoutAge.p50>=29.9&&timeoutAge.p50<=30.1,
            "timeout age is the actual scheduler step age");
    P::FixedTimingWindow boundedAge;
    for(unsigned i=0;i<300;i++)boundedAge.add(double(i));
    const auto boundedSummary=boundedAge.summary();
    require(boundedSummary.sampleCount==240&&boundedSummary.totalValid==300&&boundedSummary.missing==0,
            "fixed timing window retains bounded samples and lifetime count");
    std::vector<std::string> boundaryOrder;
    P::Scheduler boundary(.5, 1.0, [&boundaryOrder](const std::shared_ptr<void>&, bool generated, double) {
        boundaryOrder.push_back(generated ? "generated" : "real"); return true;
    });
    boundary.enqueue({9, std::make_shared<int>(9), ready(false), 1.0, true, false});
    boundary.step(1.5);
    require(boundaryOrder.empty(), "exact one-period timeout is not a drop");

    order.clear();
    P::Scheduler alternating(0.01, 2.0, present);
    auto pair = std::make_shared<int>(2);auto flag = ready(true);
    require(alternating.enqueue({2, pair, flag, 2.0, true, false}), "ready candidate enqueued");
    require(alternating.enqueue({3, std::make_shared<int>(3), {}, 2.0, false, false}), "real-only enqueued");
    alternating.step(2.0);alternating.step(2.01);alternating.step(2.02);
    require(order.size() == 3 && order[0] == "generated" && order[1] == "real" && order[2] == "real",
            "generated then Real ordering is strict");

    P::Scheduler empty(0.01, 3.0, present);empty.step(3.0);empty.step(3.01);
    require(empty.repeatOrMissedVsyncs() == 2, "empty queue counts every skipped grid");
    std::vector<double> recoveredTargets;
    P::Scheduler recovered(0.01, 10.0,
        [&recoveredTargets](const std::shared_ptr<void>&, bool, double target) {
            recoveredTargets.push_back(target); return true;
        });
    require(recovered.enqueue({10, std::make_shared<int>(10), {}, 10.0, false, false}),
            "late-grid real frame enqueued");
    require(recovered.step(10.0), "initial grid presents");
    require(recovered.enqueue({11, std::make_shared<int>(11), {}, 10.0, false, false}),
            "late-grid recovery frame enqueued");
    require(recovered.step(10.05), "late grid still presents after recovery");
    require(recoveredTargets.size() == 2 && recoveredTargets[1] >= 10.05,
            "scheduler reanchors a stale grid before submitting an overdue drawable");
    std::vector<double> mildlyLateTargets;
    P::Scheduler mildlyLate(0.01, 11.0,
        [&mildlyLateTargets](const std::shared_ptr<void>&, bool, double target) {
            mildlyLateTargets.push_back(target); return true;
        });
    mildlyLate.enqueue({12, std::make_shared<int>(12), {}, 11.0, false, false});
    require(mildlyLate.step(11.0), "mildly late test initial grid presents");
    mildlyLate.enqueue({13, std::make_shared<int>(13), {}, 11.0, false, false});
    require(mildlyLate.step(11.011), "mildly overdue grid still presents");
    require(mildlyLateTargets.size() == 2 && mildlyLateTargets[1] >= 11.011,
            "scheduler does not submit even a mildly stale target");
    order.clear();
    std::vector<int> overflowed;
    P::Scheduler bounded(0.01, 4.0, present, [&overflowed](const std::shared_ptr<void>& payload) {
        overflowed.push_back(*std::static_pointer_cast<int>(payload));
    });
    for (int i = 0; i < 5; ++i)
        require(bounded.enqueue({static_cast<uint64_t>(i), std::make_shared<int>(i), ready(true), 4.0, true, false}),
                "bounded candidate enqueue");
    require(overflowed == std::vector<int>{4} && bounded.size() == 4 && bounded.generatedDropped() == 1,
            "overflow drops and counts only the incoming candidate");
    require(bounded.enqueue({5, std::make_shared<int>(5), {}, 4.0, false, false}),
            "bounded real-only enqueue");
    require(overflowed == std::vector<int>({4, 5}) && bounded.generatedDropped() == 1 &&
            bounded.sourceOverflowDrops() == 2 && bounded.candidateTimeoutDrops() == 0,
            "overflow does not attribute a real-only drop to FI");
    require(bounded.step(4.0) && order == std::vector<std::string>{"generated"},
            "overflow leaves the oldest queued candidate intact");
    P::Scheduler drained(0.01, 5.0, present);
    drained.enqueue({5, std::make_shared<int>(5), ready(false), 5.0, true, false});
    drained.stopAndDrain();require(drained.drained() == 1 && drained.size() == 0, "stop drains queued work");
    require(!drained.enqueue({6, std::make_shared<int>(6), ready(false), 5.0, true, false}),
            "stopped scheduler rejects new work");

    std::atomic<bool> callbackEntered{false}, callbackReturned{false};
    std::unique_ptr<P::Scheduler> selfStopping;
    selfStopping=std::make_unique<P::Scheduler>(0.001, 6.0,
        [&](const std::shared_ptr<void>&, bool, double) {
            callbackEntered.store(true, std::memory_order_release);
            selfStopping->stopAndDrain();
            callbackReturned.store(true, std::memory_order_release);
            return false;
        });
    selfStopping->enqueue({7, std::make_shared<int>(7), {}, 6.0, false, false});
    selfStopping->start(^double{return 6.0;});
    for(unsigned i=0;i<100&&!callbackReturned.load(std::memory_order_acquire);++i)
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    require(callbackEntered.load(std::memory_order_acquire)&&callbackReturned.load(std::memory_order_acquire),
            "self-stop callback returns without terminating the worker");
    selfStopping.reset();
    std::atomic<bool> concurrentEntered{false}, concurrentRelease{false};
    std::atomic<unsigned> concurrentDrops{0}, prematureDrops{0};
    P::Scheduler concurrent(.001, 7.0,
        [&](const std::shared_ptr<void>&, bool, double) {
            concurrentEntered.store(true, std::memory_order_release);
            while (!concurrentRelease.load(std::memory_order_acquire))
                std::this_thread::yield();
            return false;
        },
        [&](const std::shared_ptr<void>&) {
            if (!concurrentRelease.load(std::memory_order_acquire))
                prematureDrops.fetch_add(1, std::memory_order_relaxed);
            concurrentDrops.fetch_add(1, std::memory_order_relaxed);
        });
    concurrent.enqueue({8, std::make_shared<int>(8), {}, 7.0, false, false});
    concurrent.start(^double{return 7.0;});
    for(unsigned i=0;i<100&&!concurrentEntered.load(std::memory_order_acquire);++i)
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    require(concurrentEntered.load(std::memory_order_acquire), "concurrent stop reached an in-flight present callback");
    std::thread stopA([&]{concurrent.stopAndDrain();});
    std::thread stopB([&]{concurrent.stopAndDrain();});
    std::this_thread::sleep_for(std::chrono::milliseconds(2));
    concurrentRelease.store(true, std::memory_order_release);
    stopA.join();stopB.join();
    require(concurrent.size()==0&&concurrentDrops.load()==1&&prematureDrops.load()==0,
            "concurrent stops drop the in-flight payload once after its callback returns");
    {
        std::vector<double> tightTargets;
        P::Scheduler tight(0.01, 20.0,
            [&tightTargets](const std::shared_ptr<void>&, bool, double target) {
                tightTargets.push_back(target); return true;
            }, {}, 1.0);
        require(tight.submissionLeadPeriods() == 1.0, "custom submission lead 1.0 is preserved");
        tight.enqueue({20, std::make_shared<int>(20), {}, 19.98, false, false});
        require(!tight.step(19.985), "1.0-period lead does not submit 1.5 periods early");
        require(tight.step(19.99) && tightTargets.size() == 1 && tightTargets[0] == 20.0,
                "1.0-period lead submits at exact 1.0-period boundary");
        P::Scheduler invalidLow(0.01, 20.0, present, {}, 0.5);
        P::Scheduler invalidHigh(0.01, 20.0, present, {}, 3.0);
        require(invalidLow.submissionLeadPeriods() == P::Scheduler::kSubmissionLeadPeriods &&
                invalidHigh.submissionLeadPeriods() == P::Scheduler::kSubmissionLeadPeriods,
                "out-of-range submission lead falls back to default");

        // Lock-free queuedCount and OnQueuePop callback (for experimental maxQueued=0/1/2 backpressure).
        int popCount = 0;
        size_t observedCountOnPop = 999;
        P::Scheduler bp(0.01, 30.0, present, {}, 2.0, [&] {
            ++popCount;
            observedCountOnPop = bp.queuedCount();
        });
        require(bp.queuedCount() == 0, "empty pacer reports queuedCount == 0 (maxQueued=0 admits immediately)");
        auto bpReady = std::make_shared<std::atomic<bool>>(true);
        require(bp.enqueue({1, std::make_shared<int>(1), bpReady, 29.97, true, false}) && bp.queuedCount() == 1,
                "enqueue increments lock-free queuedCount to 1");
        require(bp.step(29.985) && bp.queuedCount() == 1 && popCount == 0,
                "generated half keeps pair queued without firing OnQueuePop");
        require(bp.step(29.995) && bp.queuedCount() == 0 && popCount == 1 && observedCountOnPop == 0,
                "real half pops pair, drops queuedCount to 0, and fires OnQueuePop outside lock");
    }
    std::puts("PASS FG pacer: grid, FI gate, alternation, timeout drop, empty count, bound, stop drain");
    return 0;
}
