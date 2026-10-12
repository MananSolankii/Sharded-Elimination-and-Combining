#pragma once
// Independent implementation of the SEC design by Singh, Metaxakis and
// Fatourou (PPoPP 2026). See CITATION.cff and docs/PAPER_MAPPING.md.
#include "epoch_domain.hpp"
#include <atomic>
#include <cassert>
#include <cstddef>
#include <memory>
#include <optional>
#include <stdexcept>
#include <thread>
#include <type_traits>

namespace sec {
template<class T> class SecStack {
    static_assert(std::is_trivially_copyable<T>::value &&
                  std::is_nothrow_copy_constructible<T>::value,
                  "SecStack requires a trivially copyable, nothrow-copyable value");
    struct Node {
        const T value;
        std::atomic<Node*> next{nullptr};
        explicit Node(const T& v) : value(v) {}
    };
    struct alignas(64) Batch {
        std::atomic<std::size_t> pushes{0}, pops{0};
        std::size_t frozen_pushes = 0, frozen_pops = 0;
        std::atomic<bool> freezer{false}, applied{false};
        std::atomic<Node*> removed{nullptr};
        std::unique_ptr<std::atomic<Node*>[]> exchange;
        explicit Batch(std::size_t capacity) : exchange(new std::atomic<Node*>[capacity]) {
            for (std::size_t i = 0; i < capacity; ++i) exchange[i].store(nullptr);
        }
    };
    struct alignas(64) Aggregator { std::atomic<Batch*> batch{nullptr}; };
    const std::size_t threads_, aggregators_, capacity_;
    const unsigned backoff_yields_;
    EpochDomain epochs_;
    std::unique_ptr<Aggregator[]> shards_;
    alignas(64) std::atomic<Node*> top_{nullptr};

    static std::size_t positive(std::size_t x) {
        if (!x) throw std::invalid_argument("thread and aggregator counts must be positive");
        return x;
    }
    Aggregator& shard(std::size_t tid) { return shards_[tid / capacity_]; }
    static void pause() { std::this_thread::yield(); }
    Node* published(Batch* b, std::size_t index) {
        Node* node;
        while (!(node = b->exchange[index].load())) pause();
        return node;
    }
    void freeze_or_wait(Aggregator& a, Batch* b, std::size_t seq, std::size_t tid) {
        bool expected = false;
        if (seq == 0 && b->freezer.compare_exchange_strong(expected, true)) {
            auto next = std::make_unique<Batch>(capacity_);
            for (unsigned i = 0; i < backoff_yields_; ++i) pause();
            // Paper Algorithm 1, lines 29-30: preserve this snapshot order.
            b->frozen_pops = b->pops.load();
            b->frozen_pushes = b->pushes.load();
            a.batch.store(next.release());
            // Equal counts: no combiner exists. The freezer retires the batch.
            if (b->frozen_pops == b->frozen_pushes) epochs_.retire(tid, b);
        } else {
            while (a.batch.load() == b) pause();
        }
    }
    void combine_pushes(Batch* b) {
        Node* chain = nullptr;
        Node* bottom = nullptr;
        for (std::size_t i = b->frozen_pops; i < b->frozen_pushes; ++i) {
            Node* node = published(b, i);
            if (!bottom) bottom = node;
            node->next.store(chain);
            chain = node;
        }
        assert(bottom);
        auto old = top_.load();
        do { bottom->next.store(old); }
        while (!top_.compare_exchange_weak(old, chain));
    }
    void combine_pops(Batch* b) {
        const auto count = b->frozen_pops - b->frozen_pushes;
        auto old = top_.load();
        for (;;) {
            auto after = old;
            for (std::size_t i = 0; i < count && after; ++i) after = after->next.load();
            if (top_.compare_exchange_weak(old, after)) {
                b->removed.store(old);
                return;
            }
            // old has been refreshed by CAS; restart traversal and count.
        }
    }
    void finish_combining(Batch* b, std::size_t tid) {
        b->applied.store(true);
        epochs_.retire(tid, b);
    }
    static void await_combiner(Batch* b) {
        while (!b->applied.load()) pause();
    }
public:
    // At most one simultaneous caller per tid; tids may migrate only after join.
    explicit SecStack(std::size_t threads, std::size_t aggregators = 2,
                      unsigned backoff_yields = 1)
        : threads_(positive(threads)), aggregators_(positive(aggregators)),
          capacity_(threads_ / aggregators_ + (threads_ % aggregators_ != 0)),
          backoff_yields_(backoff_yields), epochs_(threads_),
          shards_(new Aggregator[aggregators_]) {
        // Temporary ownership makes partial construction exception-safe.
        std::vector<std::unique_ptr<Batch>> batches;
        for (std::size_t i = 0; i < aggregators_; ++i)
            batches.emplace_back(new Batch(capacity_));
        for (std::size_t i = 0; i < aggregators_; ++i) shards_[i].batch.store(batches[i].release());
    }
    SecStack(const SecStack&) = delete;
    SecStack& operator=(const SecStack&) = delete;
    ~SecStack() { // all workers must already be joined
        auto node = top_.load();
        while (node) { auto next = node->next.load(); delete node; node = next; }
        for (std::size_t i = 0; i < aggregators_; ++i) delete shards_[i].batch.load();
        // EpochDomain destructor deletes retired nodes and obsolete batches.
    }
    void push(std::size_t tid, const T& value) {
        EpochDomain::Guard guard(epochs_, tid);
        // Allocation failure after announcement cannot be recovered safely:
        // fail fast instead of leaving other participants waiting forever.
        try {
            auto node = new Node(value);
            auto& a = shard(tid);
            for (;;) {
                auto b = a.batch.load();
                const auto seq = b->pushes.fetch_add(1);
                assert(seq < capacity_);
                b->exchange[seq].store(node);
                freeze_or_wait(a, b, seq, tid);
                if (seq >= b->frozen_pushes) continue;
                if (seq < b->frozen_pops) return;
                if (seq == b->frozen_pops) {
                    combine_pushes(b);
                    finish_combining(b, tid);
                } else await_combiner(b);
                return;
            }
        } catch (...) { std::terminate(); }
    }
    std::optional<T> pop(std::size_t tid) {
        EpochDomain::Guard guard(epochs_, tid);
        try {
            auto& a = shard(tid);
            for (;;) {
                auto b = a.batch.load();
                const auto seq = b->pops.fetch_add(1);
                assert(seq < capacity_);
                freeze_or_wait(a, b, seq, tid);
                if (seq >= b->frozen_pops) continue;
                Node* node = nullptr;
                if (seq < b->frozen_pushes) node = published(b, seq);
                else {
                    if (seq == b->frozen_pushes) {
                        combine_pops(b);
                        finish_combining(b, tid);
                    } else await_combiner(b);
                    node = b->removed.load();
                    for (std::size_t i = 0; i < seq - b->frozen_pushes && node; ++i)
                        node = node->next.load();
                }
                if (!node) return std::nullopt;
                T value = node->value;
                // Elimination nodes and removed-prefix nodes have one pop owner.
                epochs_.retire(tid, node);
                return value;
            }
        } catch (...) { std::terminate(); }
    }
    std::optional<T> peek(std::size_t tid) {
        EpochDomain::Guard guard(epochs_, tid);
        auto node = top_.load();
        return node ? std::optional<T>(node->value) : std::nullopt;
    }
    void reclaim_quiescent() { epochs_.reclaim_all_quiescent(); }
};
} // namespace sec
