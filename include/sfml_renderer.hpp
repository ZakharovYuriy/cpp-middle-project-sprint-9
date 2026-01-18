#pragma once

#include <SFML/Graphics.hpp>
#include <print>
#include <stdexec/execution.hpp>

#include "types.hpp"

class SFMLRender {
public:
    using sender_concept = stdexec::sender_t;
    template <typename Receiver>
    class OperationState {
    public:
        OperationState(Receiver receiver, RenderResult render_result, sf::Image &image, sf::Texture &texture,
                       sf::Sprite &sprite, sf::RenderWindow &window, RenderSettings settings)
            : receiver_(std::move(receiver)), render_result_(std::move(render_result)), image_(image),
              texture_(texture), sprite_(sprite), window_(window), render_settings_(std::move(settings)) {}

        void start() noexcept {
            try {
                exec();
            } catch (...) {
                stdexec::set_error(std::move(receiver_), std::current_exception());
            }
        }

    private:
        void exec() {
            // Если окно уже закрыто — смысла рисовать нет.
            if (!window_.isOpen()) {
                stdexec::set_stopped(std::move(receiver_));
                return;
            }

            // Если пришли новые данные — обновляем image/texture/sprite.
            if (!render_result_.color_data.empty()) {
                // 1) Берём ожидаемые размеры кадра
                const unsigned w = static_cast<unsigned>(render_settings_.width);
                const unsigned h = static_cast<unsigned>(render_settings_.height);

                // 2) Пересоздадим image, если размер не совпадает
                auto sz = image_.getSize();
                if (sz.x != w || sz.y != h) {
                    image_.create(w, h, sf::Color::Black);
                }

                // 3) Защитная проверка размера буфера
                if (render_result_.color_data.size() != static_cast<size_t>(w) * h) {
                    stdexec::set_error(std::move(receiver_),
                                       std::make_exception_ptr(std::runtime_error{
                                           "RenderResult::color_data size mismatch with (width*height)"}));
                    return;
                }

                // 4) Заполняем sf::Image пикселями
                for (unsigned y = 0; y < h; ++y) {
                    const auto &row = render_result_.color_data[y];
                    for (unsigned x = 0; x < w; ++x) {
                        const auto &c = row[x];

                        image_.setPixel(x, y, sf::Color{c.r, c.g, c.b});
                    }
                }

                // RAM -> VRAM:
                // 5) обновляем текстуру
                texture_.update(image_);

                // 6) назначаем текстуру спрайту
                sprite_.setTexture(texture_, true);
            }

            // Даже если данных нет — отображаем текущий sprite (последний кадр)
            window_.clear();
            window_.draw(sprite_);
            window_.display();

            stdexec::set_value(std::move(receiver_));
        }

    private:
        Receiver receiver_;
        RenderResult render_result_;
        sf::Image &image_;
        sf::Texture &texture_;
        sf::Sprite &sprite_;
        sf::RenderWindow &window_;
        RenderSettings render_settings_;
    };

    SFMLRender(RenderResult render_result, sf::Image &image, sf::Texture &texture, sf::Sprite &sprite,
               sf::RenderWindow &window, RenderSettings render_settings)
        : render_result_(render_result), image_{image}, texture_{texture}, sprite_{sprite}, window_{window},
          render_settings_{render_settings} {}

    // Определение типов для концепта sender
    template <typename Env>
    auto get_completion_signatures(Env &&) const {
        return stdexec::completion_signatures<stdexec::set_value_t(),                    //
                                              stdexec::set_error_t(std::exception_ptr),  //
                                              stdexec::set_stopped_t()>{};
    }

    template <class Receiver>
    auto connect(Receiver &&receiver) const {
        using Rcvr = std::decay_t<Receiver>;
        return OperationState<Rcvr>{
            std::forward<Receiver>(receiver),
            render_result_,
            image_,
            texture_,
            sprite_,
            window_,
            render_settings_  //
        };
    }

private:
    RenderResult render_result_;
    sf::Image &image_;
    sf::Texture &texture_;
    sf::Sprite &sprite_;
    sf::RenderWindow &window_;
    RenderSettings render_settings_;
};
