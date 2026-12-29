#pragma once
#include <algorithm>
#include <cstdint>
#include <functional>

namespace at {

void parallel(int64_t tasks, const std::function<void(int64_t)>& fn);

template <class F> void parallel_for(int64_t begin, int64_t end, int64_t grain, const F& f) {
    if (end <= begin) return;
    const int64_t each = std::max<int64_t>(1, grain);
    parallel((end - begin + each - 1) / each, [&](int64_t t) { f(begin + t * each, std::min(end, begin + (t + 1) * each)); });
}

}
