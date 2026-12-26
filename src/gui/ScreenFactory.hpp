#pragma once

#include <static_alocation_ptr.hpp>
#include <screen.hpp>
#include <array>
#include <config.h>
#include <common/primitive_any.hpp>
#include <option/has_indx.h>

class ScreenFactory {
    ScreenFactory() = delete;
    ScreenFactory(const ScreenFactory &) = delete;

#if PRINTER_IS_PRUSA_XL()
    using Storage = std::array<uint8_t, 4280>;
#elif PRINTER_IS_PRUSA_MINI()
    using Storage = std::array<uint8_t, 3368>;
#elif HAS_INDX()
    using Storage = std::array<uint8_t, 4400>;
#else
    using Storage = std::array<uint8_t, 4192>;
#endif
    alignas(std::max_align_t) static Storage storage;

    template <class T>
    static T some_screen; // never defined, for the check below

    template <class T>
    static static_unique_ptr<screen_t>::Deleter build(const auto &...args) {
        // Creator::operator() takes the storage for the screen_t
        static_assert(static_cast<const void *>(static_cast<const screen_t *>(&some_screen<T>)) == static_cast<const void *>(&some_screen<T>));

        auto screen = make_static_unique_ptr<T>(storage, args...);
        screen.release();
        return screen.get_deleter();
    }

public:
    using UniquePtr = static_unique_ptr<screen_t>;

    struct Creator {
        using Arg = PrimitiveAny<4>;
        /// Builds the screen in the storage. OneDrop3D: returns what destroys it, less code in each screen than the whole UniquePtr
        using Func = UniquePtr::Deleter (*)(const Arg &arg);

        constexpr Creator() = default;

        constexpr Creator(Func func, const Arg &arg = {})
            : func(func)
            , arg(arg) {}

        template <typename Screen>
        inline bool is_screen() const {
            return is_screen(ScreenFactory::Screen<Screen>);
        }

        /// OneDrop3D: the same code for all the screens
        [[gnu::noinline]] bool is_screen(Func screen) const;

        constexpr inline UniquePtr operator()() const {
            const UniquePtr::Deleter deleter = func(arg);
            return UniquePtr(reinterpret_cast<screen_t *>(storage.data()), deleter);
        }

        constexpr inline bool operator==(const Creator &) const = default;
        constexpr inline bool operator!=(const Creator &) const = default;

        Func func = nullptr;
        Arg arg;
    };

    template <class T, auto... args>
    static UniquePtr::Deleter Screen(const Creator::Arg & = {}) {
        // Note: the Arg must be in the function so that the function prototype matches Creator::Func
        return build<T>(args...);
    }

    template <class T, typename Arg>
    constexpr static inline Creator::Func screen_with_arg_creator_f = +[](const Creator::Arg &arg_variant) -> UniquePtr::Deleter {
        return build<T>(arg_variant.value<Arg>());
    };

    template <class T, typename Arg>
    constexpr static inline Creator ScreenWithArg(Arg arg) {
        return Creator(screen_with_arg_creator_f<T, Arg>, Creator::Arg::make(arg));
    }
};
