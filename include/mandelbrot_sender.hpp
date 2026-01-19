#pragma once

#include <exception>
#include <stdexec/execution.hpp>

#include "types.hpp"

template <typename Receiver>
class MandelbrotOperationState {
public:
    MandelbrotOperationState(Receiver &&receiver, mandelbrot::ViewPort viewport, RenderSettings settings,
                             PixelRegion region) noexcept
        : receiver_(std::move(receiver)), viewport_{viewport}, settings_{settings}, region_{region} {}

    void start() noexcept {
        try {
            exec();
        } catch (...) {
            stdexec::set_error(std::move(receiver_), std::current_exception());
        }
    }

private:
    void exec() {
        using namespace mandelbrot;

        const std::uint32_t height = settings_.height;
        const std::uint32_t width = settings_.width;

        const std::uint32_t row0 = std::min(region_.start_row, height);
        const std::uint32_t row1 = std::min(region_.end_row, height);

        const std::uint32_t col0 = std::min(region_.start_col, width);
        const std::uint32_t col1 = std::min(region_.end_col, width);

        // Если регион пустой — возвращаем пустую матрицу
        if (row0 >= row1 || col0 >= col1) {
            stdexec::set_value(std::move(receiver_), PixelMatrix{});
            return;
        }

        const std::uint32_t region_h = row1 - row0;
        const std::uint32_t region_w = col1 - col0;

        PixelMatrix resultPixelMatrix(region_h);

        for (std::uint32_t ry = 0; ry < region_h; ++ry) {
            resultPixelMatrix[ry].reserve(region_w);

            const std::uint32_t y = row0 + ry;
            for (std::uint32_t rx = 0; rx < region_w; ++rx) {
                const std::uint32_t x = col0 + rx;

                resultPixelMatrix[ry].push_back(
                    CalculateIterationsForPoint(Pixel2DToComplex(x, y, viewport_, width, height),
                                                settings_.max_iterations, settings_.escape_radius));
            }
        }

        stdexec::set_value(std::move(receiver_), std::move(resultPixelMatrix));
    }

private:
    Receiver receiver_;
    mandelbrot::ViewPort viewport_;
    RenderSettings settings_;
    PixelRegion region_;
};

class MandelbrotSender {
public:
    using sender_concept = stdexec::sender_t;

    MandelbrotSender(mandelbrot::ViewPort viewport, RenderSettings settings, PixelRegion region)
        : viewport_{viewport}, settings_{settings}, region_{region} {}

    // Определение типов для концепта sender
    template <typename Env>
    auto get_completion_signatures(Env &&) const {
        return stdexec::completion_signatures<stdexec::set_value_t(PixelMatrix),         //
                                              stdexec::set_error_t(std::exception_ptr),  //
                                              stdexec::set_stopped_t()>{};
    }

    template <class Receiver>
    auto connect(Receiver &&receiver) const {
        using Rcvr = std::decay_t<Receiver>;
        return MandelbrotOperationState<Rcvr>{
            std::forward<Receiver>(receiver),
            viewport_,
            settings_,
            region_,
        };
    }

private:
    mandelbrot::ViewPort viewport_;
    RenderSettings settings_;
    PixelRegion region_;
};

[[nodiscard]] inline auto MakeMandelbrotSender(mandelbrot::ViewPort viewport, RenderSettings settings,
                                               PixelRegion region) {
    return MandelbrotSender{viewport, settings, region};
}
