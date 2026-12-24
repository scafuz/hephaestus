#pragma once

// The thread that owns the ASIO driver: single-threaded COM apartment and a
// message pump (drivers post window messages and expect calls from the thread
// that created them). Every SDK call except the audio callbacks runs here.

#include <exception>
#include <functional>
#include <future>
#include <type_traits>

namespace hep::asio::detail {

// Runs `task` on the host thread and waits; exceptions come back to the caller.
void runOnHostThread(std::function<void()> task);

template <typename F> auto onHostThread(F&& f) -> std::invoke_result_t<F> {
    using R = std::invoke_result_t<F>;
    if constexpr (std::is_void_v<R>) {
        runOnHostThread(std::forward<F>(f));
    } else {
        R result{};
        runOnHostThread([&] { result = f(); });
        return result;
    }
}

} // namespace hep::asio::detail
