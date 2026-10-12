#include "sec/sec_stack.hpp"
#include <iostream>
#include <thread>
int main() {
    sec::SecStack<int> stack(2, 2);
    std::thread first([&] { stack.push(0, 10); stack.push(0, 20); });
    std::thread second([&] { stack.push(1, 30); stack.push(1, 40); });
    first.join(); second.join();
    // Values from different threads can interleave; the order is not fixed.
    while (auto value = stack.pop(0)) std::cout << *value << '\n';
    stack.reclaim_quiescent();
}
