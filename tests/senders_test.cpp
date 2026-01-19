#include <SFML/Graphics.hpp>
#include <gtest/gtest.h>
#include <stdexec/execution.hpp>

#include <chrono>
#include <condition_variable>
#include <exception>
#include <mutex>
#include <optional>
#include <tuple>
#include <type_traits>
#include <utility>

#include "mandelbrot.hpp"
#include "mandelbrot_renderer.hpp"
#include "mandelbrot_sender.hpp"
#include "sfml_events_handler.hpp"
#include "sfml_renderer.hpp"
#include "types.hpp"

namespace {

struct TestEnv {
    stdexec::inline_scheduler scheduler{};

    constexpr auto query(stdexec::get_scheduler_t) const noexcept -> stdexec::inline_scheduler {
        return scheduler;
    }

    constexpr auto query(stdexec::get_stop_token_t) const noexcept -> stdexec::inplace_stop_token {
        return {};
    }
};

template <typename... Ts>
struct ReceiverState {
    std::mutex mutex;
    std::condition_variable cv;
    bool done{false};
    bool value_called{false};
    bool stopped_called{false};
    std::exception_ptr error;
    std::optional<std::tuple<std::decay_t<Ts>...>> value;
};

template <typename... Ts>
struct TestReceiver {
    using receiver_concept = stdexec::receiver_t;
    ReceiverState<Ts...> *state{};

    template <typename... Us>
    void set_value(Us &&...values) noexcept {
        using StoredTuple = std::tuple<std::decay_t<Ts>...>;
        using IncomingTuple = std::tuple<std::decay_t<Us>...>;
        static_assert(std::is_same_v<StoredTuple, IncomingTuple>, "Unexpected value types");
        {
            std::lock_guard lock(state->mutex);
            state->value_called = true;
            try {
                state->value.emplace(std::forward<Us>(values)...);
            } catch (...) {
                state->error = std::current_exception();
            }
            state->done = true;
        }
        state->cv.notify_all();
    }

    void set_stopped() noexcept {
        {
            std::lock_guard lock(state->mutex);
            state->stopped_called = true;
            state->done = true;
        }
        state->cv.notify_all();
    }

    void set_error(std::exception_ptr error) noexcept {
        {
            std::lock_guard lock(state->mutex);
            state->error = std::move(error);
            state->done = true;
        }
        state->cv.notify_all();
    }

    auto get_env() const noexcept -> TestEnv { return {}; }
};

template <typename State>
bool WaitForDone(State &state, std::chrono::milliseconds timeout = std::chrono::milliseconds{2000}) {
    std::unique_lock lock(state.mutex);
    return state.cv.wait_for(lock, timeout, [&]() { return state.done; });
}

bool TryCreateHiddenWindow(sf::RenderWindow &window) {
    window.create(sf::VideoMode(1, 1), "test", sf::Style::None);
    window.setVisible(false);
    return window.isOpen();
}

}  // namespace

TEST(MandelbrotSenderTest, EmptyRegionReturnsEmptyMatrix) {
    RenderSettings settings{};
    settings.width = 4;
    settings.height = 4;
    settings.max_iterations = 5;

    PixelRegion region{};
    region.start_row = 1;
    region.end_row = 1;
    region.start_col = 0;
    region.end_col = settings.width;

    auto sender = MakeMandelbrotSender(mandelbrot::ViewPort{}, settings, region);

    ReceiverState<PixelMatrix> state{};
    auto op = sender.connect(TestReceiver<PixelMatrix>{&state});
    op.start();

    ASSERT_TRUE(WaitForDone(state));
    EXPECT_TRUE(state.value_called);
    EXPECT_FALSE(state.stopped_called);
    EXPECT_EQ(state.error, nullptr);

    ASSERT_TRUE(state.value.has_value());
    const auto &matrix = std::get<0>(*state.value);
    EXPECT_TRUE(matrix.empty());
}

TEST(MandelbrotSenderTest, SinglePixelAtOriginHitsMaxIterations) {
    RenderSettings settings{};
    settings.width = 1;
    settings.height = 1;
    settings.max_iterations = 7;
    settings.escape_radius = 2.0;

    mandelbrot::ViewPort viewport{};
    viewport.x_min = 0.0;
    viewport.x_max = 1.0;
    viewport.y_min = 0.0;
    viewport.y_max = 1.0;

    PixelRegion region{};
    region.start_row = 0;
    region.end_row = 1;
    region.start_col = 0;
    region.end_col = 1;

    auto sender = MakeMandelbrotSender(viewport, settings, region);

    ReceiverState<PixelMatrix> state{};
    auto op = sender.connect(TestReceiver<PixelMatrix>{&state});
    op.start();

    ASSERT_TRUE(WaitForDone(state));
    ASSERT_TRUE(state.value.has_value());
    const auto &matrix = std::get<0>(*state.value);

    ASSERT_EQ(matrix.size(), 1u);
    ASSERT_EQ(matrix[0].size(), 1u);
    EXPECT_EQ(matrix[0][0], settings.max_iterations);
}

TEST(MandelbrotRendererTest, RenderAsyncReturnsSizedResult) {
    RenderSettings settings{};
    settings.width = 4;
    settings.height = 3;
    settings.max_iterations = 10;

    MandelbrotRenderer renderer{2};
    auto sender = renderer.RenderAsync<2>(mandelbrot::ViewPort{}, settings);
    auto result_opt = stdexec::sync_wait(std::move(sender));

    ASSERT_TRUE(result_opt.has_value());
    const auto &result = std::get<0>(*result_opt);
    EXPECT_EQ(result.settings.width, settings.width);
    EXPECT_EQ(result.settings.height, settings.height);
    EXPECT_EQ(result.pixel_data.size(), settings.height);
    EXPECT_EQ(result.color_data.size(), settings.height);

    for (const auto &row : result.pixel_data) {
        EXPECT_EQ(row.size(), settings.width);
    }
    for (const auto &row : result.color_data) {
        EXPECT_EQ(row.size(), settings.width);
    }
}

TEST(CalculateMandelbrotAsyncSenderTest, SkipsWhenNoRerender) {
    AppState app_state{};
    app_state.need_rerender = false;

    RenderSettings settings{};
    settings.width = 2;
    settings.height = 2;

    MandelbrotRenderer renderer{1};
    auto sender = CalculateMandelbrotAsyncSender{app_state, settings, renderer};

    auto result_opt = stdexec::sync_wait(std::move(sender));
    ASSERT_TRUE(result_opt.has_value());

    const auto &result = std::get<0>(*result_opt);
    EXPECT_TRUE(result.pixel_data.empty());
    EXPECT_TRUE(result.color_data.empty());
}

TEST(CalculateMandelbrotAsyncSenderTest, RendersWhenRerenderNeeded) {
    AppState app_state{};
    app_state.need_rerender = true;

    RenderSettings settings{};
    settings.width = 2;
    settings.height = 2;
    settings.max_iterations = 5;

    MandelbrotRenderer renderer{1};
    auto sender = CalculateMandelbrotAsyncSender{app_state, settings, renderer};

    auto result_opt = stdexec::sync_wait(std::move(sender));
    ASSERT_TRUE(result_opt.has_value());
    EXPECT_FALSE(app_state.need_rerender);

    const auto &result = std::get<0>(*result_opt);
    EXPECT_EQ(result.color_data.size(), settings.height);
    EXPECT_EQ(result.pixel_data.size(), settings.height);
}

TEST(SfmlEventHandlerTest, SendsValueWhenNoExit) {
    sf::RenderWindow window;
    if (!TryCreateHiddenWindow(window)) {
        GTEST_SKIP() << "RenderWindow couldn't be created (headless environment).";
    }

    RenderSettings settings{};
    settings.width = 1;
    settings.height = 1;

    AppState app_state{};
    sf::Clock zoom_clock;

    auto sender = SfmlEventHandler{window, settings, app_state, zoom_clock};

    ReceiverState<> state{};
    auto op = sender.connect(TestReceiver<>{&state});
    op.start();

    ASSERT_TRUE(WaitForDone(state));
    EXPECT_TRUE(state.value_called);
    EXPECT_FALSE(state.stopped_called);
    EXPECT_EQ(state.error, nullptr);
}

TEST(SfmlEventHandlerTest, StopsWhenShouldExitSet) {
    sf::RenderWindow window;
    if (!TryCreateHiddenWindow(window)) {
        GTEST_SKIP() << "RenderWindow couldn't be created (headless environment).";
    }

    RenderSettings settings{};
    settings.width = 1;
    settings.height = 1;

    AppState app_state{};
    app_state.should_exit = true;
    sf::Clock zoom_clock;

    auto sender = SfmlEventHandler{window, settings, app_state, zoom_clock};

    ReceiverState<> state{};
    auto op = sender.connect(TestReceiver<>{&state});
    op.start();

    ASSERT_TRUE(WaitForDone(state));
    EXPECT_FALSE(state.value_called);
    EXPECT_TRUE(state.stopped_called);
    EXPECT_EQ(state.error, nullptr);
}

TEST(IntegrationTest, PipelineRendersFrame) {
    sf::RenderWindow window;
    if (!TryCreateHiddenWindow(window)) {
        GTEST_SKIP() << "RenderWindow couldn't be created (headless environment).";
    }

    RenderSettings settings{};
    settings.width = 2;
    settings.height = 2;
    settings.max_iterations = 5;

    AppState app_state{};
    app_state.need_rerender = true;
    mandelbrot::FitViewportToAspect(app_state.viewport, settings.width, settings.height);

    MandelbrotRenderer renderer{1};
    sf::Image image;
    sf::Texture texture;
    sf::Sprite sprite;
    sf::Clock zoom_clock;

    auto pipeline = SfmlEventHandler{window, settings, app_state, zoom_clock} |
                    stdexec::let_value([&]() {
                        return CalculateMandelbrotAsyncSender{app_state, settings, renderer};
                    }) |
                    stdexec::let_value([&](RenderResult result) {
                        return SFMLRender{std::move(result), image, texture, sprite, window, settings};
                    });

    ReceiverState<RenderResult> state{};
    auto op = pipeline.connect(TestReceiver<RenderResult>{&state});
    op.start();

    ASSERT_TRUE(WaitForDone(state));
    EXPECT_TRUE(state.value_called);
    EXPECT_FALSE(state.stopped_called);

    ASSERT_TRUE(state.value.has_value());
    const auto &result = std::get<0>(*state.value);
    EXPECT_EQ(result.settings.width, settings.width);
    EXPECT_EQ(result.settings.height, settings.height);
    EXPECT_EQ(result.color_data.size(), settings.height);
    EXPECT_EQ(result.pixel_data.size(), settings.height);
}

TEST(IntegrationTest, PipelineStopsWhenWindowClosed) {
    sf::RenderWindow window;
    if (!TryCreateHiddenWindow(window)) {
        GTEST_SKIP() << "RenderWindow couldn't be created (headless environment).";
    }
    window.close();

    RenderSettings settings{};
    settings.width = 2;
    settings.height = 2;

    AppState app_state{};
    app_state.need_rerender = false;

    MandelbrotRenderer renderer{1};
    sf::Image image;
    sf::Texture texture;
    sf::Sprite sprite;
    sf::Clock zoom_clock;

    auto pipeline = SfmlEventHandler{window, settings, app_state, zoom_clock} |
                    stdexec::let_value([&]() {
                        return CalculateMandelbrotAsyncSender{app_state, settings, renderer};
                    }) |
                    stdexec::let_value([&](RenderResult result) {
                        return SFMLRender{std::move(result), image, texture, sprite, window, settings};
                    });

    ReceiverState<RenderResult> state{};
    auto op = pipeline.connect(TestReceiver<RenderResult>{&state});
    op.start();

    ASSERT_TRUE(WaitForDone(state));
    EXPECT_FALSE(state.value_called);
    EXPECT_TRUE(state.stopped_called);
    EXPECT_EQ(state.error, nullptr);
}
