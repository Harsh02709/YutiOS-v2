#include "preferences.h"
#include <string.h>
#include <yuti/fs.h>
#include <yuti/log.h>

#define PROFILE FS_HOME "/Yuti.prefs"
#define VERSION "Yuti preferences v"
static char accepted[128]; /* last version this session loaded or saved */
static const char *const colors[ACCENTS] = {"amber","coral","sage","lilac"};

static bool take(const char **p, const char *token) {
    size_t length = strlen(token);
    if (strncmp(*p,token,length)) return false;
    *p += length;
    return true;
}

static bool toggle(const char **p, bool *value) {
    if (take(p,"on\n")) { *value = true; return true; }
    if (take(p,"off\n")) { *value = false; return true; }
    return false;
}

static bool decode(const char *p, struct preferences *value) {
    bool legacy = take(&p,VERSION "1\n");
    if (!legacy && !take(&p,VERSION "2\n")) return false;
    if (!take(&p,"accent=")) return false;
    unsigned i = 0;
    while (i < ACCENTS && !take(&p,colors[i])) ++i;
    if (i == ACCENTS) return false;
    value->color = i;
    if (!take(&p,"\nlarge_pointer=") || !toggle(&p,&value->large)) return false;
    if (!take(&p,"mouse_speed=")) return false;
    if (take(&p,"1\n")) value->speed = 1;
    else if (take(&p,"2\n")) value->speed = 2;
    else return false;
    if (!take(&p,"clock_24=") || !toggle(&p,&value->clock24)) return false;
    if (!take(&p,"dock_motion=") || !toggle(&p,&value->motion)) return false;
    if (legacy) value->paper = ECLIPSE;
    else if (take(&p,"paper=frost\n")) value->paper = FROST;
    else if (take(&p,"paper=midnight\n")) value->paper = MIDNIGHT;
    else return false;
    return !*p;
}

const char *preferences_load(struct preferences *out) {
    const struct fs_entry *entry;
    enum fs_status status = fs_open(PROFILE,&entry);
    if (status != FS_OK) return fs_error(status);
    struct preferences value = {0};
    if (entry->directory || entry->size >= sizeof accepted || !decode(entry->text,&value))
        return "Invalid Yuti.prefs. Settings unchanged.";
    *out = value;
    strcpy(accepted,entry->text);
    return NULL;
}

const char *preferences_save(const struct preferences *value) {
    if (value->color >= ACCENTS || (unsigned)value->paper >= PAPER_COUNT ||
        (value->speed != 1 && value->speed != 2))
        return "Invalid preferences";
    const struct fs_entry *entry;
    enum fs_status status = fs_open(PROFILE,&entry);
    if (status == FS_OK) {
        if (entry->directory || !*accepted || strcmp(entry->text,accepted))
            return "Yuti.prefs changed. Load it or move it first.";
    } else if (status != FS_NOT_FOUND) return fs_error(status);

    /* Version 1 implies Eclipse. Other wallpapers need an explicit field. */
    char next[sizeof accepted];
    size_t n = format(next,sizeof next,
        VERSION "%u\naccent=%s\nlarge_pointer=%s\nmouse_speed=%u\nclock_24=%s\ndock_motion=%s\n%s",
        value->paper == ECLIPSE ? 1u : 2u,
        colors[value->color],value->large ? "on" : "off",value->speed,
        value->clock24 ? "on" : "off",value->motion ? "on" : "off",
        value->paper == FROST ? "paper=frost\n" :
        value->paper == MIDNIGHT ? "paper=midnight\n" : "");
    if (n >= sizeof next) return "Preferences too long";
    if (status == FS_OK && !strcmp(next,accepted)) return NULL;
    status = fs_write(PROFILE,next);
    if (status != FS_OK) return fs_error(status);
    strcpy(accepted,next);
    return NULL;
}
