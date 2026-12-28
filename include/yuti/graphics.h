#ifndef YUTI_GRAPHICS_H
#define YUTI_GRAPHICS_H
#include <yuti/ui.h>
#include <yuti/linkage.h>

YUTI_BEGIN_DECLS
struct limine_framebuffer;
struct xpm_image;
/* Scale a decoded Paint drawing into a positive area, keeping its aspect ratio. */
struct rect image_fit(struct rect box, int zoom);
void image_draw(struct rect box, const struct xpm_image *image);
extern int width, height;
void display_init(const struct limine_framebuffer *fb);
struct rect intersection(struct rect a, struct rect b);
/* Drawing updates a packed RGB buffer in RAM. present() clips the changed
 * rectangle and copies its rows using the display's byte pitch. */
void present(struct rect dirty);
struct display_stats { uint64_t regions, pixels; };
struct display_stats display_stats(void);
void splash(void);
enum paper_style { ECLIPSE, FROST, MIDNIGHT, PAPER_COUNT };
void prepare_wallpaper(void);
enum paper_style current_wallpaper(void);
void select_wallpaper(enum paper_style style);
void wallpaper_preview(struct rect area, enum paper_style style);
void wallpaper(struct rect dirty);
void icon(enum app app, int x, int y, uint32_t color);
void shade(struct rect area, uint32_t color, unsigned alpha);

YUTI_NORETURN void desktop(void);
bool terminal_ui(struct ui_event e);
bool search_ui(struct ui_event e);
bool system_ui(struct ui_event e);
bool settings_ui(struct ui_event e);
YUTI_END_DECLS

#endif
