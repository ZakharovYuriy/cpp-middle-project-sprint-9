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

        struct StripResult {
            PixelRegion region;
            PixelMatrix pixels;  // итерации для полосы
            ColorMatrix colors;  // цвета для полосы
        };

        auto make_task_for_strip = [&](std::size_t i) {
            PixelRegion region{};

            region.start_col = 0;
            region.end_col = settings.width;  // [0, width)

            region.start_row = static_cast<std::uint32_t>(i) * rows_per_task;
            if (i + 1 < N) {
                region.end_row = region.start_row + rows_per_task;
            } else {
                region.end_row = region.start_row + rows_per_task + remainder;  // до конца
            }

            auto task = MakeMandelbrotSender(viewport, settings, region) |
                        ex::then([settings, region](PixelMatrix pixels) -> StripResult {
                            const std::uint32_t h = static_cast<std::uint32_t>(pixels.size());

                            ColorMatrix colors(h);
                            for (std::uint32_t y = 0; y < h; ++y) {
                                const std::uint32_t w = static_cast<std::uint32_t>(pixels[y].size());
                                colors[y].resize(w);
                                for (std::uint32_t x = 0; x < w; ++x) {
                                    colors[y][x] = mandelbrot::IterationsToColor(pixels[y][x], settings.max_iterations);
                                }
                            }

                            return StripResult{region, std::move(pixels), std::move(colors)};
                        });

            // запуск всей полосы на пуле
            return ex::on(scheduler, std::move(task));
        };

        // N полос параллельно
        auto all = [&]<std::size_t... Is>(std::index_sequence<Is...>) {
            return ex::when_all(make_task_for_strip(Is)...);
        }(std::make_index_sequence<N>{});

        // после when_all склеиваем полосы в один RenderResult
        return all | ex::then([viewport, settings](auto... strips) -> RenderResult {
                   RenderResult out{};
                   out.viewport = viewport;
                   out.settings = settings;

                   // итоговые матрицы на весь экран
                   out.pixel_data.assign(settings.height, std::vector<std::uint32_t>(settings.width));
                   out.color_data.assign(settings.height, std::vector<mandelbrot::RgbColor>(settings.width));

                   auto apply_strip = [&](StripResult &&s) {
                       const std::uint32_t strip_h = s.region.end_row - s.region.start_row;

                       for (std::uint32_t local_y = 0; local_y < strip_h; ++local_y) {
                           const std::uint32_t global_y = s.region.start_row + local_y;

                           // так как у нас region.start_col=0 и width полный — можно целиком переносить строки
                           out.pixel_data[global_y] = std::move(s.pixels[local_y]);
                           out.color_data[global_y] = std::move(s.colors[local_y]);
                       }
                   };

                   // fold-expression: применяем ко всем полосам
                   (apply_strip(std::move(strips)), ...);

                   return out;
               });
    }
};
