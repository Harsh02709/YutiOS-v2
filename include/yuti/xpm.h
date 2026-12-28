#ifndef YUTI_XPM_H
#define YUTI_XPM_H
#include <stdint.h>
#include <yuti/fs.h>
#include <yuti/linkage.h>

YUTI_BEGIN_DECLS
/* The complete fixed Paint profile fits in one RAM file. */
enum { XPM_WIDTH = 80, XPM_HEIGHT = 48, XPM_COLORS = 11 };
struct xpm_image { uint8_t pixels[XPM_WIDTH * XPM_HEIGHT]; };
extern const uint32_t xpm_palette[XPM_COLORS];

/* Input pixels are indices into xpm_palette. Pass NULL as the decoded
 * image to validate only. Ignore partial output on failure. */
bool xpm_encode(const struct xpm_image *image, char file[FS_TEXT_MAX + 1]);
bool xpm_decode(const struct fs_entry *entry, struct xpm_image *out);
YUTI_END_DECLS

#endif
