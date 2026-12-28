#include <string.h>
#include <yuti/log.h>
#include <yuti/xpm.h>

const uint32_t xpm_palette[XPM_COLORS] = {
    0xfff7e9, 0x24212a, 0x78727a, 0xaf453e, 0xe87842, 0xecbb4d,
    0x78985e, 0x25817e, 0x456897, 0x87649f, 0xd78392
};
static const char symbols[] = ".+-:;=*@&%$";
enum { W = XPM_WIDTH, H = XPM_HEIGHT, COLORS = XPM_COLORS, HEADER_CAP = 32 + COLORS * 12 };
_Static_assert(COLORS == sizeof symbols - 1, "palette symbols");
_Static_assert(HEADER_CAP + (W + 1) * H <= FS_TEXT_MAX, "XPM2 size");

static size_t header(char *file) {
    size_t n = format(file, HEADER_CAP, "! XPM2\n%d %d %d 1\n", W, H, COLORS);
    for (int i = 0; i < COLORS; ++i)
        n += format(file+n, HEADER_CAP-n, "%c c #%06x\n", symbols[i], xpm_palette[i]);
    return n;
}

bool xpm_encode(const struct xpm_image *image, char file[FS_TEXT_MAX + 1]) {
    size_t n = header(file);
    for (int y = 0; y < H; ++y) {
        for (int x = 0; x < W; ++x) {
            uint8_t index = image->pixels[y*W+x];
            if (index >= COLORS) return false;
            file[n++] = symbols[index];
        }
        file[n++] = '\n';
    }
    file[n] = 0;
    return true;
}

/* RAM files use this same parser with out == NULL to classify a drawing.
 * Even that path must check every symbol or Paint may reject a search hit. */
bool xpm_decode(const struct fs_entry *entry, struct xpm_image *out) {
    if (!entry || entry->directory || !entry->text || strncmp(entry->text, "! XPM2\n", 7)) return false;
    char file[HEADER_CAP];
    size_t n = header(file);
    if (entry->size != n + (W+1)*H || memcmp(file, entry->text, n)) return false;
    for (int y = 0; y < H; ++y) {
        for (int x = 0; x < W; ++x) {
            const char *symbol = strchr(symbols, entry->text[n++]);
            if (!symbol || !*symbol) return false;
            if (out) out->pixels[y*W+x] = (uint8_t)(symbol - symbols);
        }
        if (entry->text[n++] != '\n') return false;
    }
    return true;
}
