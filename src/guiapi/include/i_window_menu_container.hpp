/**
 * @file i_window_menu_container.hpp
 * @brief abstract container for menu items, also handling visibility and focus.
 * Does not handle visible number of items on screen
 */

#pragma once

#include <stdint.h>
#include <optional>
#include "WindowMenuItems.hpp"

// TODO
// I want same methods for IWinMenuContainer as std::array<IWindowMenuItem *, N> .. need to add iterators

/// OneDrop3D: not virtual. Its only heir, WinMenuContainer, says where its items are in a table (three virtual functions per
/// menu before).
class IWinMenuContainer {
public:
    struct Node {
        IWindowMenuItem *item;
        int raw_index;
        int visible_index;

        bool HasValue() { return item; }
        static constexpr Node Empty() { return { nullptr, 0, 0 }; }
    };

public:
    int GetRawCount() const { return layout[0]; }
    IWindowMenuItem *GetItemByRawIndex(int pos) const; // returns nullptr if there is no such item
    int GetRawIndex(IWindowMenuItem &item) const; // returns count if item is not member of container

    Node FindFirstVisible() const;
    Node FindNextVisible(Node prev) const;
    IWindowMenuItem *GetItemByVisibleIndex(int pos) const;
    std::optional<int> GetVisibleIndex(const IWindowMenuItem &item) const;
    int GetVisibleCount() const;

    bool set_index(int visible_index);
    std::optional<int> GetFocusedIndex() const;
    bool SwapVisibility(IWindowMenuItem &item0, IWindowMenuItem &item1);

    /// The menu that shows the items calls this when it goes away, and they with it. See IWindowMenuItem::before_destruction()
    void before_destruction();

protected:
    explicit IWinMenuContainer(const uint16_t *layout)
        : layout(layout) {}

private:
    const uint16_t *const layout; ///< item count, then the position of each item from this object, in bytes
};
