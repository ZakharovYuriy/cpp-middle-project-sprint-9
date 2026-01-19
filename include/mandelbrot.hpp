#pragma once

#include <exec/any_sender_of.hpp>

#include <type_traits>
#include <utility>

#include "mandelbrot_renderer.hpp"

class CalculateMandelbrotAsyncSender {
public:
    using sender_concept = stdexec::sender_t;

    explicit CalculateMandelbrotAsyncSender(AppState &state, RenderSettings render_settings,
                                            MandelbrotRenderer &renderer)
        : state_(state), render_settings_{render_settings}, renderer_{renderer} {}

    template <typename Env>
    auto get_completion_signatures(Env &&) const {
        return stdexec::completion_signatures<stdexec::set_value_t(RenderResult),        //
                                              stdexec::set_error_t(std::exception_ptr),  //
                                              stdexec::set_stopped_t()>{};
    }

    template <class Receiver>
    auto connect(Receiver &&receiver) const {
        auto sender = renderer_.RenderAsync<THREAD_POOL_SIZE>(state_.viewport, render_settings_);
        return stdexec::connect(std::move(sender), std::forward<Receiver>(receiver));
    }

private:
    RenderSettings render_settings_;
    MandelbrotRenderer &renderer_;
    AppState &state_;
};
