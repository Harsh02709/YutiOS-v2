#ifndef YUTI_EVENTS_HPP
#define YUTI_EVENTS_HPP

#include <yuti/ui.h>

// Start with a zeroed C event so unused input fields stay empty.
constexpr ui_event make_event(action kind, rect area = {}, int x = 0, int y = 0) {
    ui_event event{};
    event.action = kind;
    event.area = area;
    event.x = x;
    event.y = y;
    return event;
}

constexpr ui_event key_event(input_event key, rect area = {}) {
    auto event = make_event(KEY, area);
    event.key = key.key;
    event.mods = key.mods;
    event.ascii = key.ascii;
    event.repeat = key.repeat;
    return event;
}

#endif
