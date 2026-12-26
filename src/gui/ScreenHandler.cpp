#include "ScreenHandler.hpp"
#include <utility>
#include "bsod.h"

#include <gui_time.hpp>
#include <gui.hpp>
#include <raii/auto_restore.hpp>
#include <gui_invalidate.hpp>
#include <i_window_menu_item.hpp>
#include <sound.hpp>
#include <gui/od3d/perf_od3d.hpp> // OneDrop3D (lot UI-0) : mesure de chaque dessin
#include <gui/od3d/gesture_od3d.hpp> // OneDrop3D : un toucher posé avant un changement d'écran n'est pas remis au nouveau
#include <gui/od3d/widgets_od3d.hpp> // OneDrop3D : chrome::next_screen()
#include <gui/od3d/theme_od3d.hpp> // OneDrop3D : tampon de l'illustration, rendu après chaque dessin

static const uint32_t MENU_TIMEOUT_MS = 30000;

Screens *Screens::instance = nullptr;

Screens::Screens(screen_node screen_creator)
    : stack_iterator(stack.begin())
    , current(nullptr)
    , creator_node(screen_creator)
    , timeout_tick(0) {
}

void Screens::Init(screen_node screen_creator) {
    static Screens s(screen_creator);
    instance = &s;
}

void Screens::EnableMenuTimeout() {
    ResetTimeout();
    menu_timeout_enabled = true;
}
void Screens::DisableMenuTimeout() {
    menu_timeout_enabled = false;
}
bool Screens::GetMenuTimeout() { return menu_timeout_enabled; }

Screens *Screens::Access() {
    if (!instance) {
        bsod("Accessing uninitialized screen");
    }
    return instance;
}

void Screens::ScreenEvent([[maybe_unused]] window_t *sender, GUI_event_t event, void *const param) {
    if (current == nullptr) {
        return;
    }
    const bool closable = current->ClosedOnTimeout(); // OneDrop3D (PAGES-4) : lu avant, Fichiers y revient en remontant d'un dossier
    // todo shouldn't I use "sender ? sender : current.get()"?
    current->ScreenEvent(current.get(), event, param);

    // OneDrop3D (interface G) : le balayage horizontal est le retour partout où il y en a un. Si rien ne l'a pris (ni le
    // retour de l'en-tête G, ni l'écran lui-même), l'écran se ferme comme à l'appui long, à condition que Prusa le
    // ferme aussi au bout du délai des menus : pas une machine à états, une impression ni une mesure en cours. Jamais
    // sous un dialogue (question, éditeur de valeur), ni pendant le réglage d'une valeur à la molette, ni sur l'accueil.
    if ((event == GUI_event_t::TOUCH_SWIPE_LEFT || event == GUI_event_t::TOUCH_SWIPE_RIGHT) && current && !is_dialog_open
        && !current->GetFirstDialog() && closable && current->ClosedOnTimeout() && stack_iterator != stack.begin() && !is_change_pending()
        && !IWindowMenuItem::edited_item()) {
        sound::play(SoundType::button_echo);
        close_screen();
    }
}

void Screens::WindowEvent(GUI_event_t event, void *const param) {
    if (current == nullptr) {
        return;
    }
    current->WindowEvent(current.get(), event, param);
}

void Screens::Draw() {
    if (current == nullptr) {
        return;
    }
    od3d::perf::draw_begin();
    current->Draw();
    const window_t *dialog = current->GetLastDialog(); // l'éditeur, une fiche : pas l'écran dessous
    od3d::perf::draw_end(dialog ? od3d::perf::vtable_of(dialog) : reinterpret_cast<uintptr_t>(stack_iterator->creator.func));
    od3d::gesture::screen_epoch.drawn(); // OneDrop3D : l'écran montre maintenant ce qui reçoit les touchers
    od3d::theme::release(); // OneDrop3D : le tampon de l'illustration ne sert que le temps d'un dessin (compté dans le tas le plus bas)
}

screen_t *Screens::Get() const {
    if (!current) {
        return nullptr;
    }
    return current.get();
}

void Screens::Open(ScreenFactory::Creator screen_creator) {
    creator_node = screen_creator;
}

void Screens::Open(ScreenFactory::Creator::Func screen_creator) {
    Open(ScreenFactory::Creator(screen_creator));
}

void Screens::close_screen() {
    close = true;
    creator_node.MakeEmpty();

    // Don't redraw the screen since we're closing it
    // This prevents extra redraws if for example there has been a dialog open just before closing the screen
    if (!is_dialog_open) {
        gui_validate();
    }
}

void Screens::close_dialog() {
    debug_assert(is_dialog_open);
    close_dialog_requested = true;
}

void Screens::close_screen_or_dialog() {
    if (is_dialog_open) {
        close_dialog();
    } else {
        close_screen();
    }
}

void Screens::close_screen_and_dialog() {
    if (is_dialog_open) {
        close_dialog();
    }
    close_screen();
}

bool Screens::IsScreenOnStack(ScreenFactory::Creator::Func screen) const {
    return any_screen_on_stack([&](const screen_node &node) { return node.creator.is_screen(screen); });
}

bool Screens::close_screen(const ScreenFactory::Creator &creator) {
    bool found = false;

    // Check screen that is to be opened
    if (creator_node.creator == creator) {
        creator_node.MakeEmpty();
        found = true;
    }

    // Check currently open screen
    if (stack_iterator != stack.begin() && stack_iterator->creator == creator) {
        close = true;
        found = true;
    }

    // Check screens on the stack
    auto new_stack_iterator = std::remove_if(stack.begin(), stack_iterator, [&](const auto &item) {
        if (item.creator == creator) {
            found = true;
            return true;
        }
        return false;
    });

    // Move the currently open screen on the right position
    *new_stack_iterator = *stack_iterator;
    stack_iterator = new_stack_iterator;

    return found;
}

/**
 * @brief close all screens (but top one - home)
 * it sets flag to close all screens
 * it also clears creator_node, because order matters!
 * In case you want to open new screen, you must call CloseAll() first and Open() after
 */
void Screens::CloseAll() {
    close_all = true;
    close_dialog_requested = true;
    creator_node.MakeEmpty();
}

/**
 * @brief close all screens with WindowFlags::print_close (but top one - home)
 * it sets flag to close all screens closable on print
 * it also clears creator_node, because order matters!
 * In case you want to open new screen, you must call ClosePrinting() first and Open() after
 */
void Screens::ClosePrinting() {
    close_printing = true;
    creator_node.MakeEmpty();
}

void Screens::PushBeforeCurrent(ScreenFactory::Creator::Func screen_creator) {
    if (stack_iterator != stack.end()) {
        (*(stack_iterator + 1)) = *stack_iterator; // copy current creator
        (*stack_iterator) = screen_creator; // save new screen creator before current
        ++stack_iterator; // point to current creator
    } else {
        bsod("Screen stack overflow");
    }
}

void Screens::ResetTimeout() {
    timeout_tick = gui::GetTick();
}

void Screens::Loop() {
    if (gui_get_nesting()) {
        // We CANNOT call Screens::Loop while we're in the gui_loop.
        // This function would be creating and destroying screens under our hands
        bsod("Screen loop inside gui loop");
    }
    od3d::theme::release(); // OneDrop3D : pris par un dessin hors de Draw() (vignette au LOOP), rendu ici

    /// menu timeout logic:
    /// when timeout is expired on current screen,
    /// we iterate through whole stack and close every screen that should be closed
    if (menu_timeout_enabled && Get() && Get()->ClosedOnTimeout() && (!Get()->HasDialog())) {
        if (gui::GetTick() - timeout_tick > MENU_TIMEOUT_MS) {
            while (Get() && Get()->ClosedOnTimeout() && stack_iterator != stack.begin()) {
                close = true;
                InnerLoop();
            }
            // no need to call ResetTimeout() - screen destructor does that
            return;
        }
    } else {
        ResetTimeout(); // in case timeout was enabled while menu was opened
    }
    /// continue inner loop
    InnerLoop();
}

/**
 * @brief inner loop, actually does all the work
 * it closes and opens screens
 * open is indicated by creator_node
 * top screen cannot be closed
 *
 * combinations are allowed
 * close + close_all   == close_all
 * close_all + open    == keep top screen + open new one
 * close + open        == replace current screen with new one, will not work with top one
 * close_printing + open == close all screens closable on print and open new one (until it finds one it cannot close)
 *
 * duplicity is not checked, so it is possible to open multiple screens of the same type
 * it would complicate code and it is probably not necessary
 * there is an exception combination of close/close_all + open, it does check opened screen type and does not recreate it
 * if close_printing finds screen of the same type that should be opened, it will close it too
 */
void Screens::InnerLoop() {
    screen_init_variant screen_state;
    if (close_all) {
        if (stack_iterator != stack.begin()) { // is there something to close? (we never close screen[0])
            if (!creator_node.IsEmpty()) { // have creator, have to emulate opening
                if ((stack_iterator)->creator == creator_node.creator) { // screen to be opened is already opened (on top of stack)
                    *(stack.begin() + 1) = *stack_iterator; // move (copy) current screen_node, init data does not matter - they are set after screen is closed
                    stack_iterator = stack.begin() + 1; // point to current screen_node
                    if (creator_node.init_data.IsValid()) { // have some new meaningful data
                        current->InitState(creator_node.init_data); // reinitialize
                    }
                    creator_node.MakeEmpty(); // erase creator pointer, so we dont continue to open part of tis function
                } else { // screen to be opened is not currently opened (but might be between the closed ones)
                    stack_iterator = stack.begin(); // point to screen[0] (screen[0]), keep creator_node, we will continue to open part of tis function
                } //
                close = false; // clr close flag, creator will be pushed into screen[1] position
            } else { // do not have creator, have to emulate closing
                stack_iterator = stack.begin() + 1; // point behind screen[0], (screen[0] is home)
                close = true; // set flag to close screen[1] == open screen[0] (home)
            }
        }
        close_all = false; // reset close all flag
        close_printing = false; // all screens were closed, close_printing has no meaning
    }

    if (close_printing) {
        close_printing = false; // reset close printing flag now, so following InnerLoop only closes a screen
        // print close logic:
        // Screens::ClosePrinting is called whenever a print starts, either normal print or serial print(M876)
        // The purpose is to close appropriate screens when print starts from screens other than home screens
        // or filebrowser, which happens in case of serial print, or print started via network.
        if (stack_iterator != stack.begin()) { // is there something to close?
            auto backup = creator_node; // backup creator (in case we need to both close and open at the same time)
            creator_node.creator = nullptr; // erase creator node
            while (stack_iterator != stack.begin() && ((Get() && Get()->ClosedOnPrint()) || (stack_iterator)->creator == backup.creator)) {
                close = true;
                InnerLoop(); // call recursively - but with only single level of recursion .. this will just close single screen (we already know it should be closed)
            }

            creator_node = backup; // now all screens are closed, so we just restore creator to open screen if there was a request to do it
        }
    }

    // special case open + close
    if (close && !creator_node.IsEmpty()) {
        if (stack_iterator != stack.begin()) { // is there something to close? (we never close screen[0])
            if ((stack_iterator)->creator == creator_node.creator) { // screen to be opened is already opened (on top of stack)
                *(stack_iterator - 1) = *stack_iterator; // move (copy) current screen_node 1 position up on stack, init data does not matter - they are set after screen is closed
                --stack_iterator; // point to current screen_node
                if (creator_node.init_data.IsValid()) { // have some new meaningful data
                    current->InitState(creator_node.init_data); // reinitialize
                }
                creator_node.MakeEmpty(); // erase creator pointer, so we dont continue to open part of tis function
            } else { // screen to be opened is not currently opened (but might be between the closed ones)
                --stack_iterator; // point to screen_node 1 position up on stack
            }
        }
        close = false; // clr close flag
    }

    // OneDrop3D : reconstruction sur place (recreate_current), seulement si rien d'autre n'est demandé
    bool in_place = false;
    if (std::exchange(recreate, false) && current && creator_node.IsEmpty() && !close) {
        creator_node = *stack_iterator;
        in_place = true;
    }

    // open new screen .. close means open old one from stack
    if (!creator_node.IsEmpty() || close) {
        if (current) {
            screen_state = current->GetCurrentState();
            if (close) {
                if (stack_iterator != stack.begin()) {
                    --stack_iterator; // point to previous screen - will become "behind last creator"
                    creator_node = *stack_iterator; // use previous screen as current creator
                    close = false;
                } else {
                    // OneDrop3D : fermer l'écran du bas de la pile ne fait rien (avant : écran bleu « Screen stack
                    // underflow ») ; rien d'autre n'est demandé ici (creator_node est vide)
                    close = false;
                    return;
                }
            } else if (in_place) {
                creator_node.init_data = screen_state; // l'état de l'écran reconstruit : focus, défilement
                *stack_iterator = creator_node;
            } else {
                if (stack_iterator != stack.end() && (stack_iterator + 1) != stack.end()) {
                    stack_iterator->init_data = screen_state; // store current init data
                    ++stack_iterator; // point behind last creator
                    (*stack_iterator) = creator_node; // save future creator on top of the stack
                } else {
                    bsod("Screen stack overflow");
                }
            }
        }

        /// without a reset screens does not behave correctly, because they occupy the same memory space as the new screen to be created
        // OneDrop3D (interface G) : l'en-tête et les onglets laissés à l'écran par celui qui se ferme
        if (current) {
            od3d::chrome::hand_over(*current);
            current.reset();
        }
        od3d::chrome::next_screen();
        od3d::gesture::screen_epoch.changed(); // OneDrop3D : un toucher posé avant ne vise pas le nouvel écran

        /// need to reset focused and capture ptr before calling current = creator();
        /// screen ctor can change those pointers
        /// screen was destroyed by unique_ptr.release()
        window_t::ResetFocusedWindow();
        current = creator_node.creator();
        /// need to be reset also focused ptr
        if (!current->IsFocused() && !current->IsChildFocused()) {
            window_t *child = current->GetFirstEnabledSubWin();
            if (child) {
                child->SetFocus();
            } else {
                current->SetFocus();
            }
        }
        current->InitState(creator_node.init_data);
        creator_node.MakeEmpty();

        // Trigger a GUI loop immediately after creating a screen
        // Some display changes happen on first loop, because they cannot be done in the constructor
        gui_reset_loop_timer();
    }
}

void Screens::gui_loop_until_dialog_closed(stdext::inplace_function<void()> callback) {
    // !!! Both AutoRestores are important, we might be in dialogception, in which case we don't want to alter the statte for the upper dialog
    AutoRestore dialog_open_guard(is_dialog_open, true);
    AutoRestore close_dialog_guard(close_dialog_requested, false);

    while (!close_dialog_requested) {
        gui::TickLoop();
        gui_loop();
        if (callback) {
            callback();
        }
    }
}
