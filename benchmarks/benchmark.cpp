#include "sec/sec_stack.hpp"
#include <chrono>
#include <cstdint>
#include <iostream>
#include <mutex>
#include <random>
#include <string>
#include <vector>

class MutexStack {
    std::mutex mutex_;
    std::vector<std::uint64_t> values_;
public:
    void push(std::size_t, std::uint64_t v) { std::lock_guard<std::mutex> g(mutex_); values_.push_back(v); }
    std::optional<std::uint64_t> pop(std::size_t) {
        std::lock_guard<std::mutex> g(mutex_);
        if (values_.empty()) return std::nullopt;
        auto v = values_.back(); values_.pop_back(); return v;
    }
    std::optional<std::uint64_t> peek(std::size_t) {
        std::lock_guard<std::mutex> g(mutex_);
        if (values_.empty()) return std::nullopt;
        return values_.back();
    }
};
template<class Stack> void run(Stack& stack, const std::string& algorithm,
    std::size_t workers, std::size_t aggregators, std::size_t per_thread, unsigned updates) {
    for (unsigned i = 0; i < 1000; ++i) stack.push(0, i);
    std::vector<std::thread> threads;
    std::vector<std::uint64_t> checksums(workers);
    std::atomic<std::size_t> ready{0}; std::atomic<bool> go{false};
    for (std::size_t t = 0; t < workers; ++t) threads.emplace_back([&, t] {
        std::mt19937_64 random(20261012 + t);
        ++ready;
        while (!go.load()) std::this_thread::yield();
        std::uint64_t checksum = 0;
        for (std::size_t i = 0; i < per_thread; ++i) {
            auto draw = random(); unsigned choice = draw % 100;
            if (choice < updates / 2) stack.push(t, draw);
            else if (choice < updates) { if (auto v = stack.pop(t)) checksum ^= *v; }
            else { if (auto v = stack.peek(t)) checksum ^= *v; }
        }
        checksums[t] = checksum;
    });
    while (ready.load() != workers) std::this_thread::yield();
    auto begin = std::chrono::steady_clock::now(); go.store(true);
    for (auto& t : threads) t.join();
    auto seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - begin).count();
    std::uint64_t checksum = 0; for (auto v : checksums) checksum ^= v;
    std::cout << "algorithm,threads,aggregators,operations,update_percent,seconds,mops,checksum\n"
              << algorithm << ',' << workers << ',' << aggregators << ',' << workers * per_thread
              << ',' << updates << ',' << seconds << ','
              << workers * per_thread / seconds / 1e6 << ',' << checksum << '\n';
}
int main(int argc, char** argv) {
    try {
        if (argc != 6) {
            std::cerr << "Usage: benchmark sec|mutex THREADS AGGREGATORS OPS_PER_THREAD UPDATE_PERCENT\n"
                      << "Example: benchmark sec 4 2 100000 100\n"; return 2;
        }
        auto parse = [](const char* input) {
            std::string s(input); std::size_t n = 0;
            if (s.empty() || s[0] == '-') throw std::invalid_argument("expected unsigned integer");
            auto v = std::stoull(s, &n);
            if (n != s.size()) throw std::invalid_argument("invalid integer");
            return static_cast<std::size_t>(v);
        };
        const std::string algo(argv[1]);
        auto threads = parse(argv[2]), agg = parse(argv[3]), ops = parse(argv[4]), updates = parse(argv[5]);
        if (!threads || !agg || !ops || updates > 100 || updates % 2)
            throw std::invalid_argument("positive counts and even update percent in [0,100] required");
        if (algo == "sec") { sec::SecStack<std::uint64_t> stack(threads, agg); run(stack, algo, threads, agg, ops, updates); }
        else if (algo == "mutex") { MutexStack stack; run(stack, algo, threads, 0, ops, updates); }
        else throw std::invalid_argument("algorithm must be sec or mutex");
    } catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 2; }
}
