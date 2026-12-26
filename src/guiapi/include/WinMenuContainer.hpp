#pragma once

#include <array>
#include <cstddef>
#include <stdint.h>
#include <type_traits>
#include <utility>
#include "i_window_menu_container.hpp"

/// OneDrop3D: the items one after the other, the last one first and built first like in std::tuple.
/// Unlike with std::tuple, their positions are known at compile time.
template <class... T>
struct MenuItemPack {};

template <class Head, class... Tail>
struct MenuItemPack<Head, Tail...> {
    [[no_unique_address]] MenuItemPack<Tail...> tail;
    Head head {};

    template <std::size_t I>
    auto &get() {
        if constexpr (I == 0) {
            return head;
        } else {
            return tail.template get<I - 1>();
        }
    }

    template <class TYPE>
    auto &get() {
        if constexpr (std::is_same_v<TYPE, Head>) {
            return head;
        } else {
            return tail.template get<TYPE>();
        }
    }

    /// Writes the position of each item into \p out
    static constexpr void positions(uint16_t *out, std::size_t start) {
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Winvalid-offsetof"
        *out = start + offsetof(MenuItemPack, head);
        if constexpr (sizeof...(Tail) > 0) {
            MenuItemPack<Tail...>::positions(out + 1, start + offsetof(MenuItemPack, tail));
        }
#pragma GCC diagnostic pop
    }
};

namespace stdext {

/// Calls \p f(item) over each item, in the order of the menu (see visit_tuple in algorithm_extensions.hpp)
template <class... T, typename F>
void visit_tuple(MenuItemPack<T...> &items, F &&f) {
    [&]<std::size_t... i>(std::index_sequence<i...>) {
        (f(items.template get<i>()), ...);
    }(std::index_sequence_for<T...>());
}

} // namespace stdext

template <class... T>
class WinMenuContainer : public IWinMenuContainer {
public:
    WinMenuContainer()
        : IWinMenuContainer(layout()) {}

    mutable MenuItemPack<T...> menu_items; // mutable to be able to make const methods for getting index etc

    // compiletime access by index
    template <std::size_t I>
    decltype(auto) Item() const {
        return menu_items.template get<I>();
    }

    // compiletime access by type
    template <class TYPE>
    decltype(auto) Item() const {
        return menu_items.template get<TYPE>();
    }

private:
    template <class Item_>
    static Item_ some_item; // never defined, for the check below

    /// IWinMenuContainer takes the position of an item for the one of its IWindowMenuItem
    template <class Item_>
    static constexpr bool base_comes_first = static_cast<const void *>(static_cast<const IWindowMenuItem *>(&some_item<Item_>)) == static_cast<const void *>(&some_item<Item_>);

    static const uint16_t *layout() {
        static_assert((base_comes_first<T> && ...));
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Winvalid-offsetof"
        static constexpr auto table = [] {
            std::array<uint16_t, sizeof...(T) + 1> result { sizeof...(T) };
            MenuItemPack<T...>::positions(&result[1], offsetof(WinMenuContainer, menu_items));
            return result;
        }();
#pragma GCC diagnostic pop
        return table.data();
    }
};
