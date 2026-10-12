#pragma once
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <memory>
#include <stdexcept>
#include <vector>

namespace sec {
// A deliberately simple epoch domain, not DEBRA. Each tid has one owner.
// All participating atomics (including the stack) use sequential consistency.
class EpochDomain {
    static constexpr std::uint64_t inactive = std::numeric_limits<std::uint64_t>::max();
    struct Retired {
        void* pointer;
        void (*destroy)(void*);
        std::uint64_t epoch;
    };
    struct alignas(64) Slot {
        std::atomic<std::uint64_t> announced{inactive};
        std::vector<Retired> retired; // accessed only by this slot's owner
        std::size_t operations = 0;
    };
    const std::size_t size_;
    std::unique_ptr<Slot[]> slots_;
    std::atomic<std::uint64_t> epoch_{0};

    void enter(std::size_t tid) {
        // Announce BEFORE reading any stack/batch pointer. Retry if a collector
        // advanced the epoch during the announcement window.
        for (;;) {
            auto e = epoch_.load();
            slots_[tid].announced.store(e);
            if (epoch_.load() == e) return;
        }
    }
    void leave(std::size_t tid) noexcept {
        slots_[tid].announced.store(inactive);
        if (++slots_[tid].operations % 64 == 0) collect(tid);
    }
public:
    explicit EpochDomain(std::size_t size) : size_(size), slots_(new Slot[size]) {}
    EpochDomain(const EpochDomain&) = delete;
    EpochDomain& operator=(const EpochDomain&) = delete;
    ~EpochDomain() { // no active workers allowed
        for (std::size_t i = 0; i < size_; ++i)
            for (auto& r : slots_[i].retired) r.destroy(r.pointer);
    }
    class Guard {
        EpochDomain& domain_;
        std::size_t tid_;
    public:
        Guard(EpochDomain& domain, std::size_t tid) : domain_(domain), tid_(tid) {
            if (tid >= domain.size_) throw std::out_of_range("thread id out of range");
            domain_.enter(tid_);
        }
        ~Guard() { domain_.leave(tid_); }
        Guard(const Guard&) = delete;
        Guard& operator=(const Guard&) = delete;
    };
    template<class T> void retire(std::size_t tid, T* pointer) {
        slots_[tid].retired.push_back({pointer, [](void* p) {
            delete static_cast<T*>(p);
        }, epoch_.load()});
    }
    // Call only outside an operation, using the same exclusive owner of tid.
    // A stalled active worker may prevent collection indefinitely.
    void collect(std::size_t tid) noexcept {
        const auto boundary = epoch_.fetch_add(1) + 1;
        auto minimum = boundary;
        for (std::size_t i = 0; i < size_; ++i) {
            const auto active = slots_[i].announced.load();
            if (active < minimum) minimum = active;
        }
        auto& list = slots_[tid].retired;
        std::size_t keep = 0;
        for (std::size_t i = 0; i < list.size(); ++i) {
            if (list[i].epoch < minimum) list[i].destroy(list[i].pointer);
            else list[keep++] = list[i];
        }
        list.resize(keep);
    }
    // Requires complete quiescence. Useful after joining all workers.
    void reclaim_all_quiescent() {
        for (std::size_t i = 0; i < size_; ++i)
            if (slots_[i].announced.load() != inactive)
                throw std::logic_error("active operation during quiescent collection");
        for (std::size_t i = 0; i < size_; ++i) {
            for (auto& r : slots_[i].retired) r.destroy(r.pointer);
            slots_[i].retired.clear();
        }
    }
};
} // namespace sec
