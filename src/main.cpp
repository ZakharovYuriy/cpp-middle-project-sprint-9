#include <chrono>
#include <memory>
#include <print>
#include <thread>
#include <utility>

#include <SFML/Graphics.hpp>
#include <exec/repeat_effect_until.hpp>
#include <exec/static_thread_pool.hpp>
#include <stdexec/execution.hpp>

#include "mandelbrot.hpp"
#include "mandelbrot_renderer.hpp"
#include "sfml_events_handler.hpp"
#include "sfml_renderer.hpp"

using namespace std::chrono_literals;
class FrameClock {
public:
    FrameClock() { Reset(); }

    void Reset() noexcept { frame_start_ = std::chrono::steady_clock::now(); }
    auto GetFrameTime() const noexcept { return std::chrono::steady_clock::now() - frame_start_; }

private:
    std::chrono::time_point<std::chrono::steady_clock> frame_start_;
};

class WaitForFPS {
public:
    WaitForFPS(FrameClock &clock, size_t fps) : clock_(&clock) {
        if (fps == 0)
            throw std::invalid_argument("FPS must be greater than zero");
        target_ = std::chrono::duration_cast<std::chrono::steady_clock::duration>(
            std::chrono::duration<double>(1.0 / static_cast<double>(fps)));
    }

    template <class... Ts>
    void operator()(Ts &&...) const {
        auto elapsed = clock_->GetFrameTime();

        if (elapsed < target_) {
            std::this_thread::sleep_for(target_ - elapsed);
        }

        clock_->Reset();  // начало отсчёта нового кадра
    }

private:
    FrameClock *clock_;
    std::chrono::steady_clock::duration target_;
};

class FPSCounter {
public:
    FPSCounter() : state_(std::make_shared<State>()) {}

    template <class... Ts>
    void operator()(Ts &&...) const {
        const auto now = std::chrono::steady_clock::now();
        ++state_->frames;

        const auto elapsed = now - state_->last_tick;
        if (elapsed >= std::chrono::seconds{1}) {
            const auto seconds = std::chrono::duration<double>(elapsed).count();
            const auto fps = static_cast<double>(state_->frames) / seconds;
            std::println("FPS: {:.1f}", fps);
            state_->frames = 0;
            state_->last_tick = now;
        }
    }

private:
    struct State {
        std::chrono::steady_clock::time_point last_tick = std::chrono::steady_clock::now();
        size_t frames = 0;
    };

    std::shared_ptr<State> state_;
};

class MandelbrotApp {
private:
    RenderSettings render_settings_{.width = 800, .height = 600, .max_iterations = 100, .escape_radius = 2.0};

    sf::RenderWindow window_;
    sf::Image image_;
    sf::Texture texture_;
    sf::Sprite sprite_;
    MandelbrotRenderer renderer_;
    AppState state_;
    FPSCounter fps_counter;

public:
    MandelbrotApp()
        : window_{sf::VideoMode{render_settings_.width, render_settings_.height}, "Mandelbrot Fractal"},
          renderer_{THREAD_POOL_SIZE} {

        image_.create(render_settings_.width, render_settings_.height);
        texture_.create(render_settings_.width, render_settings_.height);

        window_.setKeyRepeatEnabled(false);
    }

    void Run() {
        FrameClock frame_clock;
        sf::Clock zoom_clock;

        auto pipeline = SfmlEventHandler{window_, render_settings_, state_, zoom_clock} |  //
                        stdexec::let_value([this]() {                                      //
                            return CalculateMandelbrotAsyncSender{state_, render_settings_, renderer_};
                        }) |
                        stdexec::let_value([this](RenderResult data) {
                            // Ветка, когда есть результат
                            return SFMLRender{std::move(data), image_, texture_, sprite_, window_, render_settings_};
                        }) |
                        stdexec::let_stopped([this]() {
                            // Ветка, когда рендер НЕ нужен (CalculateMandelbrotAsyncSender сделал set_stopped)
                            // Возвращаем "пустой успех", чтобы пайплайн продолжился дальше
                            return stdexec::just();
                        }) |
                        stdexec::then(WaitForFPS{frame_clock, 60}) | stdexec::then(fps_counter);

        auto repeated_pipeline =
            std::move(pipeline) | stdexec::then([this]() { return state_.should_exit; }) | exec::repeat_effect_until();

        stdexec::sync_wait(std::move(repeated_pipeline));
    }
};

int main() {
    try {
        MandelbrotApp app;
        app.Run();
    } catch (const std::exception &e) {
        std::println("Error: {}", e.what());
        return 1;
    }
    return 0;
}

// testing UI
/*
int main() {
    RenderSettings settings{.width = 320, .height = 240, .max_iterations = 100, .escape_radius = 2.0};
    sf::RenderWindow window{sf::VideoMode{settings.width, settings.height}, "SFMLRender test"};
    sf::Image image;
    sf::Texture texture;
    sf::Sprite sprite;
    FrameClock frame_clock;
    FPSCounter fps_counter;

    image.create(settings.width, settings.height, sf::Color::Black);
    texture.create(settings.width, settings.height);
    sprite.setTexture(texture, true);

    RenderResult render_result{};
    render_result.color_data.resize(settings.height, std::vector<mandelbrot::RgbColor>(settings.width));
    sf::Clock clock;

    auto pipeline = stdexec::just() | stdexec::then([&]() {
                        sf::Event event{};
                        while (window.pollEvent(event)) {
                            if (event.type == sf::Event::Closed) {
                                window.close();
                            }
                        }

                        const auto ticks = static_cast<int>(clock.getElapsedTime().asMilliseconds() / 10) % 256;
                        const auto color = mandelbrot::IterationsToColor(ticks, 255);
                        for (auto &row : render_result.color_data) {
                            row.assign(settings.width, color);
                        }

                        return render_result;
                    }) |
                    stdexec::let_value([&](RenderResult data) {
                        return SFMLRender{std::move(data), image, texture, sprite, window, settings};
                    }) |
                    stdexec::then(WaitForFPS{frame_clock, 60}) | stdexec::then(fps_counter);

    auto repeated_pipeline =
        std::move(pipeline) | stdexec::then([&]() { return !window.isOpen(); }) | exec::repeat_effect_until();

    stdexec::sync_wait(std::move(repeated_pipeline));

    std::println("Window Closed");
    return 0;
}
*/