#ifndef YUTI_CLIP_HPP
#define YUTI_CLIP_HPP

#include <yuti/ui.h>

// Nest redraw regions safely, including paths that return early.
class ScopedClip {
    rect previous;

public:
    explicit ScopedClip(rect area) : previous(clip_to(area)) {}
    ~ScopedClip() { restore_clip(previous); }

    ScopedClip(const ScopedClip &) = delete;
    ScopedClip &operator=(const ScopedClip &) = delete;
};

#endif
