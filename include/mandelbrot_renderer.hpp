#pragma once

#include <exec/static_thread_pool.hpp>
#include <stdexec/execution.hpp>

#include "mandelbrot_sender.hpp"
#include "types.hpp"

class MandelbrotRenderer {
private:
    exec::static_thread_pool thread_pool_;

public:
    explicit MandelbrotRenderer(std::uint32_t num_threads = std::thread::hardware_concurrency())
        : thread_pool_{num_threads} {}

    template <size_t N>
    [[nodiscard]] auto RenderAsync(mandelbrot::ViewPort viewport, RenderSettings settings) {
        namespace ex = stdexec;
        static_assert(N > 0, "N must be > 0");

        auto scheduler = thread_pool_.get_scheduler();

        const std::uint32_t rows_per_task = settings.height / static_cast<std::uint32_t>(N);

        const std::uint32_t remainder = settings.height % static_cast<std::uint32_t>(N);

        auto make_task_for_strip = [&](std::size_t i) {
            PixelRegion region{};

            region.start_col = 0;
            region.end_col = settings.width;  // [0, width)

            // Все первые N-1 задач берут ровно rows_per_task строк.
            // Последняя задача забирает остаток (remainder).
            region.start_row = static_cast<std::uint32_t>(i) * rows_per_task;

            if (i + 1 < N) {
                region.end_row = region.start_row + rows_per_task;  // [start, start+rows_per_task)
            } else {
                // последняя полоса: добираем остаток
                // эквивалентно end_row = settings.height
                region.end_row = region.start_row + rows_per_task + remainder;
            }
            auto task =
                MakeMandelbrotSender(viewport, settings, region) |
                ex::then([settings](PixelMatrix pixels) -> ColorMatrix {
                    const std::uint32_t h = static_cast<std::uint32_t>(pixels.size());
                    ColorMatrix colors(h);

                    for (std::uint32_t y = 0; y < h; ++y) {
                        const std::uint32_t w = static_cast<std::uint32_t>(pixels[y].size());
                        colors[y].reserve(w);
                        for (std::uint32_t x = 0; x < w; ++x) {
                            colors[y].push_back(mandelbrot::IterationsToColor(pixels[y][x], settings.max_iterations));
                        }
                    }
                    return colors;
                });
            return ex::on(scheduler, task);
        };

        return [&]<std::size_t... Is>(std::index_sequence<Is...>) {
            return ex::when_all(make_task_for_strip(Is)...);
        }(std::make_index_sequence<N>{});
    }
};
