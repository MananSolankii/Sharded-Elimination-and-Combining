#include "sec/sec_stack.hpp"
#include <algorithm>
#include <cstdlib>
#include <iostream>
#include <random>
#include <vector>

void check(bool ok, const char* message) {
    if (!ok) { std::cerr << "FAIL: " << message << '\n'; std::abort(); }
}
void sequential(std::size_t agg) {
    sec::SecStack<int> s(1, agg, 0);
    check(!s.pop(0) && !s.peek(0), "empty results");
    s.push(0, -1); check(s.pop(0) == -1, "no reserved sentinel");
    for (int i = 0; i < 1000; ++i) s.push(0, i);
    check(s.peek(0) == 999 && s.peek(0) == 999, "peek preserves top");
    for (int i = 999; i >= 0; --i) check(s.pop(0) == i, "sequential LIFO");
    check(!s.pop(0), "empty after drain");
    bool caught = false;
    try { s.push(1, 1); } catch (const std::out_of_range&) { caught = true; }
    check(caught, "invalid tid");
    s.reclaim_quiescent();
    s.push(0, 7); // exercise destructor with non-empty main stack
}
void conservation(int workers, std::size_t agg, bool mixed) {
    constexpr int rounds = 1500;
    sec::SecStack<int> s(workers, agg);
    std::vector<std::vector<int>> output(workers);
    std::vector<std::thread> threads;
    std::atomic<int> ready{0};
    std::atomic<bool> start{false};
    for (int t = 0; t < workers; ++t) threads.emplace_back([&, t] {
        ++ready;
        while (!start.load()) std::this_thread::yield();
        for (int i = 0; i < rounds; ++i) {
            s.push(t, t * rounds + i);
            if (mixed) {
                if (auto v = s.pop(t)) output[t].push_back(*v);
                (void)s.peek(t);
            }
        }
    });
    while (ready.load() != workers) std::this_thread::yield();
    start.store(true);
    for (auto& t : threads) t.join();
    threads.clear();
    for (int t = 0; t < workers; ++t) threads.emplace_back([&, t] {
        while (auto v = s.pop(t)) output[t].push_back(*v);
    });
    for (auto& t : threads) t.join();
    std::vector<int> all;
    for (auto& v : output) all.insert(all.end(), v.begin(), v.end());
    std::sort(all.begin(), all.end());
    check(all.size() == static_cast<std::size_t>(workers * rounds), "value count");
    for (int i = 0; i < workers * rounds; ++i) check(all[i] == i, "unique values conserved");
    s.reclaim_quiescent();
}

struct Op { int kind, value; unsigned begin = 0, end = 0; std::optional<int> result; };
// Exhaustive search of sequential stack histories consistent with real-time
// precedence. Checks a bounded observed history, not all possible executions.
bool linearizable(const std::vector<Op>& h, unsigned done, std::vector<int>& model) {
    if (done == (1u << h.size()) - 1) return true;
    for (std::size_t i = 0; i < h.size(); ++i) {
        if (done & (1u << i)) continue;
        bool enabled = true;
        for (std::size_t j = 0; j < h.size(); ++j)
            if (!(done & (1u << j)) && h[j].end < h[i].begin) enabled = false;
        if (!enabled) continue;
        auto next = model;
        if (h[i].kind == 0) next.push_back(h[i].value);
        else {
            std::optional<int> expected;
            if (!next.empty()) expected = next.back();
            if (expected != h[i].result) continue;
            if (h[i].kind == 1 && !next.empty()) next.pop_back();
        }
        if (linearizable(h, done | (1u << i), next)) return true;
    }
    return false;
}
void histories(std::size_t agg) {
    std::mt19937 rng(20261012);
    for (int run = 0; run < 100; ++run) {
        sec::SecStack<int> s(3, agg, run % 3);
        std::vector<Op> h(9);
        for (int i = 0; i < 9; ++i) { h[i].kind = rng() % 3; h[i].value = i; }
        std::atomic<unsigned> clock{0};
        std::atomic<int> ready{0};
        std::atomic<bool> start{false};
        std::vector<std::thread> threads;
        for (int t = 0; t < 3; ++t) threads.emplace_back([&, t] {
            ++ready;
            while (!start.load()) std::this_thread::yield();
            for (int k = 0; k < 3; ++k) {
                auto& op = h[t * 3 + k];
                op.begin = ++clock;
                if (op.kind == 0) s.push(t, op.value);
                else if (op.kind == 1) op.result = s.pop(t);
                else op.result = s.peek(t);
                op.end = ++clock;
            }
        });
        while (ready.load() != 3) std::this_thread::yield();
        start.store(true);
        for (auto& t : threads) t.join();
        std::vector<int> model;
        check(linearizable(h, 0, model), "bounded push/pop/peek linearizability");
    }
}
struct Counted { int& destroyed; ~Counted() { ++destroyed; } };
void reclamation() {
    int destroyed = 0;
    sec::EpochDomain domain(2);
    {
        sec::EpochDomain::Guard reader(domain, 0);
        { sec::EpochDomain::Guard writer(domain, 1);
          domain.retire(1, new Counted{destroyed}); }
        for (int i = 0; i < 5; ++i) domain.collect(1);
        check(destroyed == 0, "active old epoch pins retired object");
    }
    domain.collect(1);
    check(destroyed == 1, "object reclaimed after reader exits");
}
int main() {
    bool caught = false;
    try { sec::SecStack<int> s(0); } catch (const std::invalid_argument&) { caught = true; }
    check(caught, "zero threads rejected");
    caught = false;
    try { sec::SecStack<int> s(1, 0); } catch (const std::invalid_argument&) { caught = true; }
    check(caught, "zero aggregators rejected");
    reclamation();
    for (std::size_t agg : {1, 2, 3, 4, 5}) {
        sequential(agg);
        for (int workers : {1, 2, 4, 8}) {
            conservation(workers, agg, false);
            conservation(workers, agg, true);
        }
        histories(agg);
        std::cout << "PASS aggregators=" << agg
                  << ": LIFO, empty, peek, concurrent conservation, 100 bounded histories\n";
    }
    std::cout << "PASS epoch pinning/reclamation and input validation\n";
}
