#include <SFML/Graphics.hpp>
#include <gtest/gtest.h>
#include <stdexcept>
#include <stdexec/execution.hpp>

#include "sfml_renderer.hpp"

namespace {

struct ReceiverState {
    bool value_called{false};
    bool stopped_called{false};
    std::exception_ptr error;
};

struct TestReceiver {
    ReceiverState *state{};

    friend void tag_invoke(stdexec::set_value_t, TestReceiver &&receiver) noexcept {
        receiver.state->value_called = true;
    }

    friend void tag_invoke(stdexec::set_stopped_t, TestReceiver &&receiver) noexcept {
        receiver.state->stopped_called = true;
    }

    friend void tag_invoke(stdexec::set_error_t, TestReceiver &&receiver, std::exception_ptr error) noexcept {
        receiver.state->error = std::move(error);
    }

    friend stdexec::empty_env tag_invoke(stdexec::get_env_t, const TestReceiver &) noexcept { return {}; }
};

void CreateHiddenWindow(sf::RenderWindow &window) {
    window.create(sf::VideoMode(1, 1), "test", sf::Style::None);
    window.setVisible(false);
}

}  // namespace

TEST(SFMLRenderTest, StopsWhenWindowClosed) {
    RenderResult result{};
    RenderSettings settings{};
    settings.width = 1;
    settings.height = 1;

    sf::Image image;
    sf::Texture texture;
    sf::Sprite sprite;
    sf::RenderWindow window;

    SFMLRender sender(result, image, texture, sprite, window, settings);

    ReceiverState state{};
    auto op = sender.connect(TestReceiver{&state});
    op.start();

    EXPECT_TRUE(state.stopped_called);
    EXPECT_FALSE(state.value_called);
    EXPECT_EQ(state.error, nullptr);
}

TEST(SFMLRenderTest, SendsErrorOnColorDataSizeMismatch) {
    sf::RenderWindow window;
    CreateHiddenWindow(window);
    if (!window.isOpen()) {
        GTEST_SKIP() << "RenderWindow couldn't be created (headless environment).";
    }

    RenderSettings settings{};
    settings.width = 1;
    settings.height = 1;

    RenderResult result{};
    result.color_data = {{mandelbrot::RgbColor{0, 0, 0}}, {mandelbrot::RgbColor{255, 0, 0}}};

    sf::Image image;
    sf::Texture texture;
    sf::Sprite sprite;

    SFMLRender sender(result, image, texture, sprite, window, settings);

    ReceiverState state{};
    auto op = sender.connect(TestReceiver{&state});
    op.start();

    EXPECT_FALSE(state.value_called);
    EXPECT_FALSE(state.stopped_called);
    ASSERT_NE(state.error, nullptr);

    try {
        std::rethrow_exception(state.error);
    } catch (const std::runtime_error &e) {
        EXPECT_STREQ(e.what(), "RenderResult::color_data size mismatch with (width*height)");
    }
}

TEST(SFMLRenderTest, UpdatesImageAndSendsValue) {
    sf::RenderWindow window;
    CreateHiddenWindow(window);
    if (!window.isOpen()) {
        GTEST_SKIP() << "RenderWindow couldn't be created (headless environment).";
    }

    RenderSettings settings{};
    settings.width = 1;
    settings.height = 1;

    RenderResult result{};
    result.color_data = {{mandelbrot::RgbColor{10, 20, 30}}};

    sf::Image image;
    sf::Texture texture;
    texture.create(1, 1);
    sf::Sprite sprite;

    SFMLRender sender(result, image, texture, sprite, window, settings);

    ReceiverState state{};
    auto op = sender.connect(TestReceiver{&state});
    op.start();

    EXPECT_TRUE(state.value_called);
    EXPECT_FALSE(state.stopped_called);
    EXPECT_EQ(state.error, nullptr);

    auto size = image.getSize();
    EXPECT_EQ(size.x, 1u);
    EXPECT_EQ(size.y, 1u);
    EXPECT_EQ(image.getPixel(0, 0), sf::Color(10, 20, 30));
}
