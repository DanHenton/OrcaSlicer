#ifndef slic3r_PrintingAPI_GuiGate_hpp_
#define slic3r_PrintingAPI_GuiGate_hpp_

#include <chrono>
#include <functional>
#include <future>
#include <stdexcept>

namespace Slic3r { namespace GUI { namespace PrintingAPI {

// Post work onto the wx GUI thread and wait (PrintingAPI handlers must not touch Plater off-UI).
class GuiGate
{
public:
    template<typename R>
    static R run(std::function<R()> fn, int timeout_s = 30)
    {
        auto promise = std::make_shared<std::promise<R>>();
        auto future  = promise->get_future();
        post([promise, fn = std::move(fn)]() mutable {
            try {
                promise->set_value(fn());
            } catch (...) {
                promise->set_exception(std::current_exception());
            }
        });
        if (future.wait_for(std::chrono::seconds(timeout_s)) != std::future_status::ready)
            throw std::runtime_error("PrintingAPI GuiGate timeout");
        return future.get();
    }

    static void post(std::function<void()> fn);

private:
    GuiGate() = default;
};

}}} // namespace Slic3r::GUI::PrintingAPI

#endif
