#pragma once

#include <exec/any_sender_of.hpp>

#include <optional>
#include <type_traits>
#include <utility>

#include "mandelbrot_renderer.hpp"

class CalculateMandelbrotAsyncSender {
public:
    using sender_concept = stdexec::sender_t;

    explicit CalculateMandelbrotAsyncSender(AppState &state, const RenderSettings &render_settings,
                                            MandelbrotRenderer &renderer)
        : state_(state), render_settings_{render_settings}, renderer_{renderer} {}

    template <typename Env>
    auto get_completion_signatures(Env &&) const {
        return stdexec::completion_signatures<stdexec::set_value_t(RenderResult),        //
                                              stdexec::set_error_t(std::exception_ptr),  //
                                              stdexec::set_stopped_t()>{};
    }

    template <typename Receiver>
    class OperationState {
    public:
        OperationState(Receiver &&receiver, AppState &state, const RenderSettings &render_settings,
                       MandelbrotRenderer &renderer)
            : receiver_{std::forward<Receiver>(receiver)}, render_settings_{render_settings}, renderer_{renderer},
              state_{state} {}

        void start() noexcept {
            try {
                if (!state_.need_rerender) {
                    stdexec::set_value(std::move(receiver_), RenderResult{});
                    return;
                }

                state_.need_rerender = false;
                auto sender = renderer_.RenderAsync<THREAD_POOL_SIZE>(state_.viewport, render_settings_);
                render_op_.emplace(std::move(sender), std::move(receiver_));
                stdexec::start(*render_op_);
            } catch (...) {
                stdexec::set_error(std::move(receiver_), std::current_exception());
            }
        }

    private:
        using RenderSender = decltype(std::declval<MandelbrotRenderer &>().RenderAsync<THREAD_POOL_SIZE>(
            std::declval<mandelbrot::ViewPort>(), std::declval<RenderSettings>()));
        using RenderOpState = decltype(stdexec::connect(std::declval<RenderSender>(), std::declval<Receiver>()));

        Receiver receiver_;
        const RenderSettings &render_settings_;
        MandelbrotRenderer &renderer_;
        AppState &state_;
        std::optional<RenderOpState> render_op_;
    };

    template <class Receiver>
    auto connect(Receiver &&receiver) const {
        using Rcvr = std::decay_t<Receiver>;
        return OperationState<Rcvr>{std::forward<Receiver>(receiver), state_, render_settings_, renderer_};
    }

private:
    const RenderSettings &render_settings_;
    MandelbrotRenderer &renderer_;
    AppState &state_;
};
