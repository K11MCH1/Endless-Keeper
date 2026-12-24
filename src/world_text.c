/** @file world_text.c
 *     Endless Keeper UI text, available even before map and mod data load.
 */
#include "pre_inc.h"
#include "world_text.h"
#include <stdio.h>
#include <string.h>
#include "bflib_basics.h"
#include "config.h"
#include "config_keeperfx.h"
#include "post_inc.h"

static const int languages[] = {
    Lang_English, Lang_ChineseInt, Lang_ChineseTra, Lang_Czech, Lang_Dutch, Lang_French,
    Lang_German, Lang_Italian, Lang_Japanese, Lang_Korean, Lang_Latin, Lang_Polish,
    Lang_Portuguese, Lang_Russian, Lang_Spanish, Lang_Swedish, Lang_Ukrainian,
};

struct WorldTranslation {
    const char *value[sizeof(languages) / sizeof(languages[0])];
    TbBool server_notice;
};

static const struct WorldTranslation texts[] = {
#include "world_text.inc"
};

static const char *lookup(const char *english, TbBool notices_only)
{
    if (!english || !*english || install_info.lang_id == Lang_English)
        return english;
    size_t lo = 0, hi = sizeof(texts) / sizeof(texts[0]);
    while (lo < hi)
    {
        const size_t mid = lo + (hi - lo) / 2;
        const int cmp = strcmp(english, texts[mid].value[0]);
        if (cmp < 0)
            hi = mid;
        else if (cmp > 0)
            lo = mid + 1;
        else
        {
            if (notices_only && !texts[mid].server_notice)
                return english;
            for (size_t i = 1; i < sizeof(languages) / sizeof(languages[0]); ++i)
                if (languages[i] == install_info.lang_id && texts[mid].value[i] && *texts[mid].value[i])
                    return texts[mid].value[i];
            break;
        }
    }
    return english;
}

const char *world_text(const char *english)
{
    return lookup(english, false);
}

const char *world_notice_text(const char *english)
{
    return lookup(english, true);
}

/* Received English notices and stored events contain the final numbers and
 * names. Keep these as strings, including leading zeros. Anchor the final
 * literal to the end so that dots in a player's name remain part of it. */
int world_text_fields(const char *line, const char *pattern, char fields[][WORLD_TEXT_FIELD], size_t capacity)
{
    size_t count = 0;
    while (*pattern)
    {
        if (pattern[0] != '%' || pattern[1] != 's')
        {
            if (*line != *pattern)
                return 0;
            ++pattern;
            ++line;
            continue;
        }
        if (count >= capacity)
            return 0;
        pattern += 2;
        const char *next = strstr(pattern, "%s");
        const char *end;
        if (next)
        {
            const size_t len = (size_t)(next - pattern);
            char sep[WORLD_TEXT_FIELD];
            if (!len || len >= sizeof(sep))
                return 0;
            memcpy(sep, pattern, len);
            sep[len] = 0;
            end = strstr(line, sep);
        }
        else
        {
            const size_t suffix = strlen(pattern);
            const size_t left = strlen(line);
            if (left < suffix)
                return 0;
            end = line + (left - suffix);
        }
        if (!end || end <= line || end - line >= WORLD_TEXT_FIELD)
            return 0;
        memcpy(fields[count], line, end - line);
        fields[count++][end - line] = 0;
        line = end;
    }
    return !*line && count > 0;
}

/* Field types: v verbatim (including player names), n count, t game label,
 * c named creature or the game's default "Your <kind>". No network data
 * is used as a format string. Fixed notices use the catalog flag instead. */
static const struct {
    const char *fields;
    const char *pattern;
} notice_patterns[] = {
    {"tnn", "%s page %s of %s"},
    {"t", "Pentagram path set to %s. Existing points kept."},
    {"tttt", "%s. Target %s. Pentagram %s. %s"},
    {"tntn", "%s is %s slabs %s of the Heart. %s fighters committed."},
    {"tn", "%s active. Closest raiders %s slabs from the Heart."},
    {"n", "Earliest attack window in %s seconds."},
    {"v", "%s leads the raids on your dungeon (not accepted yet)."},
    {"v", "%s leads the raids on your dungeon."},
    {"n", "Dungeons you breached as a guest: %s."},
    {"v", "You will lead the raids on %s's dungeon, from the next that comes."},
    {"v", "%s accepts: they lead the raids on your dungeon now."},
    {"v", "No more guest raids on %s's dungeon."},
    {"v", "No player named %s here. !sword <name> invites one to lead your raids."},
    {"v", "You invite %s to lead the raids on your dungeon."},
    {"vv", "%s invites you to lead the raids on their dungeon, in the heroes' shoes. !sword accept %s"},
    {"vn", "You breached %s's dungeon. Dungeons breached: %s."},
    {"vt", "You lead the raid on %s's dungeon in the %s's shoes. !sword next moves you to another hero."},
    {"nn", "Dungeon full (%s/%s). Make room for neutral creatures."},
    {"nnntt", "Dungeon full (%s/%s). Level %s %s awaits a place in your army. %s"},
    {"nn", "Your portals' renown grows to %s: recruits now arrive at level %s, and sooner."},
    {"cvv", "%s's vices melted into a sin on the rack. %s: %s."},
    {"ctt", "%s has earned a virtue: %s. It %s. Your Torture Chamber can correct that."},
    {"n", "Your Fly spots %s hidden trap."},
    {"n", "Your Fly spots %s hidden traps."},
    {"c", "%s wants to renegotiate its pay: see its Rap Sheet."},
    {"ctn", "%s's vice %s grew stronger: +%s."},
    {"ctn", "%s is cured of %s on the rack. It won't work until day %s is over."},
    {"tnn", "The %s is level %s and carries %s gold."},
    {"ctt", "%s is lost for good. Bad Blood: your next %s inherits %s at level 10."},
    {"c", "%s has Unfinished Business: bring the body to your Graveyard within a day."},
    {"ctn", "%s is back from the grave, but its vice %s fell to +%s."},
    {"c", "%s is back from the grave, but its sin is gone."},
    {"ct", "%s is back from the grave, but lost the vice %s."},
    {"c", "%s's soul goes to the Temple. It will return in the next creature your portal sends."},
    {"ct", "%s returns, born again as a %s."},
    {"ct", "%s is reborn as a %s."},
    {"ct", "%s is reborn as an %s."},
    {"t", "The %s you fed has stayed. Feed it again tonight."},
    {"tn", "The %s eats your chicken. It is wild until dawn; then it stays. Feed it %s more nights."},
    {"tn", "The %s follows your chicken home. It joins you at level %s."},
    {"t", "The %s is ready to come home: hold out one more chicken."},
    {"tnn", "The %s eats: night %s of %s."},
    {"t", "A stray %s you fed has gone wild again."},
    {"t", "Your dungeon couldn't be deleted: %s."},
    {"v", "%s deleted their co-op dungeon: your party has ended. To start a new co-op dungeon together, delete yours too (!delete dungeon)."},
    {"v", "%s was defeated: your party has ended. To start a new co-op dungeon together, delete yours (!delete dungeon)."},
    {"v", "You and %s are allied keepers no more."},
    {"v", "%s's dungeon was reset: you are allied keepers no more."},
    {"v", "Your commands (%s):"},
    {"v", "No player named %s"},
    {"v", "Unknown command: %s. Type /help for yours."},
    {"v", "%s isn't online"},
    {"v", "%s was kicked"},
    {"v", "%s is banned already"},
    {"v", "%s is no longer banned"},
    {"v", "%s wasn't banned"},
    {"v", "%s can chat again"},
    {"v", "%s wasn't muted"},
    {"v", "%s is muted already"},
    {"v", "%s is muted"},
    {"v", "%s has no dungeon"},
    {"v", "%s's dungeon was reset: deleted, and the seat cleared (a new start when they join again)"},
    {"v", "More than one player is named %s: pick them by seat"},
    {"v", "You and %s are allied keepers: your co-op dungeons are side by side."},
    {"n", "The server gave you %s gold."},
    {"n", "The server gave you %s XP."},
    {"vv", "You can't use %s on this server. Type %shelp for yours."},
    {"vvv", "%s's role (%s) is as high as yours: you can't use %s on them."},
    {"nv", "Online (%s): %s"},
    {"nv", "Gave %s gold to %s"},
    {"nvn", "Gave %s XP to %s (level %s)"},
    {"vnnnt", "%s: level %s, %s creatures, %s rooms, %s"},
    {"vtv", "Server: %s was %s by %s."},
    {"vt", "%s's dungeon was not reset: %s"},
    {"vt", "%s is banned (by %s)"},
    {"vt", "%s is banned and was removed from the world (by %s)"},
};

const char *world_notice_display(const char *english, char *out, size_t size)
{
    if (!english || !*english || !out || !size || install_info.lang_id == Lang_English)
        return english;
    const char *fixed = world_notice_text(english);
    if (fixed != english)
        return fixed;
    char values[5][WORLD_TEXT_FIELD], creature[256];
    for (size_t i = 0; i < sizeof(notice_patterns) / sizeof(notice_patterns[0]); ++i)
    {
        const char *types = notice_patterns[i].fields;
        const char *pattern = notice_patterns[i].pattern;
        if (!world_text_fields(english, pattern, values, 5))
            continue;
        const char *args[5] = { "", "", "", "", "" };
        for (size_t k = 0; types[k]; ++k)
        {
            const char *v = values[k];
            if (types[k] == 'n' && v[strspn(v, "0123456789")] != 0)
                return english;
            if (types[k] == 't')
                v = world_text(v);
            else if (types[k] == 'c' && !strncmp(v, "Your ", 5))
            {
                if (!strcmp(v, "Your creature"))
                    v = world_text("Your creature");
                else
                {
                    snprintf(creature, sizeof(creature), world_text("Your %s"), world_text(v + 5));
                    v = creature;
                }
            }
            args[k] = v;
        }
        const int used = snprintf(out, size, world_text(pattern), args[0], args[1], args[2], args[3], args[4]);
        return used >= 0 && (size_t)used < size ? out : english;
    }
    return english;
}
