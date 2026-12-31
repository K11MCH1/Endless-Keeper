/** @file online_client.c
 * HTTPS runs on one worker thread. The main thread owns the session, menu
 * and parsed views. Neither the engine log nor the ENet game sees passwords.
 */
#include "pre_inc.h"
#include "online_client.h"
#include "../deps/monocypher/monocypher.h"
#include <SDL3/SDL.h>
#include <curl/curl.h>
#include <json-dom.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "post_inc.h"

#ifdef KFX_ANDROID
const char *KfxAndroidCaBundle(void);
#endif
#ifndef EK_ONLINE_ORIGIN
#define EK_ONLINE_ORIGIN "https://endless-keeper-online.endless-keeper.workers.dev"
#endif

struct OnlineData online;
static char device[65];
static TbBool restored;
static const char *const routes[OcCalls] = {
    NULL,"login","register","profile","profile","edit","edit",
    "friends","friend/add","friend/accept","friend/remove","board","history","queue","status",
    "cancel","worlds","world/join","world/leave","revoke","unlink",
    "recovery/lookup","recovery/reset","recovery/replace"
};
static const char hex[] = "0123456789abcdef";
static const char alphabet[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
static const char names[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789";
enum { UploadLimit = 68*1024, ReplyLimit = 160*1024 };

struct OnlineRequest {
    int op;
    char key[65], name[20], password[OnlinePasswordSize], code[33], salt[33];
    char body[UploadLimit], reply[ReplyLimit];
    size_t bytes;
    TbBool remember, delivered;
    SDL_AtomicInt done, stop;
    SDL_Thread *thread;
};
static struct OnlineRequest request, courier;
static void social_reset(void);

void online_wipe(void *data, size_t length)
{
    crypto_wipe(data,length);
}

static const char *origin(void)
{
    /* Only a loopback test can override the compiled service from the
     * environment. A config or a server advertisement cannot redirect logins. */
    const char *s = getenv("EK_ONLINE_URL");
    const char prefix[] = "http://127.0.0.1:";
    if (s && !strncmp(s,prefix,sizeof(prefix)-1)) {
        const char *port = s+sizeof(prefix)-1;
        if (*port && strlen(port) <= 5 && strspn(port,"0123456789") == strlen(port) &&
            atoi(port) > 0 && atoi(port) <= 65535) return s;
    }
    return EK_ONLINE_ORIGIN;
}

TbBool online_loopback(void)
{
    return !strncmp(origin(),"http://127.0.0.1:",17);
}

TbBool online_has_session(void)
{
    if (!restored) {
        restored = true;
        online_session_file(origin(),device,false);
    }
    return device[0] != 0;
}

void online_forget(void)
{
    social_reset();
    restored = true;
    online_wipe(device,sizeof(device));
    online_wipe(&online,sizeof(online));
    online.save_failed = !online_session_file(origin(),NULL,false);
}

static const char *string_at(const VALUE *object, const char *key)
{
    const char *s = value_string(value_dict_get(object,key));
    return s ? s : "";
}

static unsigned int number(const VALUE *object, const char *key)
{
    const VALUE *v = value_dict_get(object,key);
    return v && value_is_compatible(v,VALUE_UINT32) ? value_uint32(v) : 0;
}

static uint64_t large_number(const VALUE *object, const char *key)
{
    const VALUE *v = value_dict_get(object,key);
    return v && value_is_compatible(v,VALUE_UINT64) ? value_uint64(v) : 0;
}

static size_t receive(void *src, size_t size, size_t count, void *arg)
{
    struct OnlineRequest *job = arg;
    if (!size || count > (sizeof(job->reply)-1-job->bytes)/size) return 0;
    size_t len = size*count;
    memcpy(job->reply+job->bytes,src,len);
    job->bytes += len;
    job->reply[job->bytes] = 0;
    return len;
}

static int cancelled(void *ctx, curl_off_t total, curl_off_t down, curl_off_t up, curl_off_t sent)
{
    struct OnlineRequest *job = ctx;
    return SDL_GetAtomicInt(&job->stop);
}

static TbBool transmit(struct OnlineRequest *job, const char *path)
{
    if (SDL_GetAtomicInt(&job->stop)) return false;
    CURL *curl = curl_easy_init();
    if (!curl) return false;
    char url[256], header[96] = "";
    snprintf(url,sizeof(url),"%s/v1/%s",origin(),path);
    job->bytes = 0;
    job->reply[0] = 0;
    struct curl_slist *headers = curl_slist_append(NULL,"Content-Type: application/json");
    if (!headers) { curl_easy_cleanup(curl); return false; }
    if (*job->key && strcmp(path,"account")) {
        snprintf(header,sizeof(header),"Authorization: Bearer %s",job->key);
        struct curl_slist *auth = curl_slist_append(headers,header);
        online_wipe(header,sizeof(header));
        if (!auth) {
            curl_slist_free_all(headers);
            curl_easy_cleanup(curl);
            return false;
        }
        headers = auth;
    }
    curl_easy_setopt(curl,CURLOPT_URL,url);
    curl_easy_setopt(curl,CURLOPT_HTTPHEADER,headers);
    curl_easy_setopt(curl,CURLOPT_POSTFIELDS,job->body);
    curl_easy_setopt(curl,CURLOPT_WRITEDATA,job);
    curl_easy_setopt(curl,CURLOPT_XFERINFODATA,job);
    curl_easy_setopt(curl,CURLOPT_WRITEFUNCTION,receive);
    curl_easy_setopt(curl,CURLOPT_XFERINFOFUNCTION,cancelled);
    curl_easy_setopt(curl,CURLOPT_NOPROGRESS,0L);
    curl_easy_setopt(curl,CURLOPT_NOSIGNAL,1L);
    curl_easy_setopt(curl,CURLOPT_FOLLOWLOCATION,0L);
    curl_easy_setopt(curl,CURLOPT_CONNECTTIMEOUT_MS,4500L);
    curl_easy_setopt(curl,CURLOPT_TIMEOUT_MS,10500L);
    curl_easy_setopt(curl,CURLOPT_SSL_VERIFYPEER,1L);
    curl_easy_setopt(curl,CURLOPT_SSL_VERIFYHOST,2L);
    if (online_loopback()) curl_easy_setopt(curl,CURLOPT_NOPROXY,"*");
#ifdef KFX_ANDROID
    if (KfxAndroidCaBundle()) curl_easy_setopt(curl,CURLOPT_CAINFO,KfxAndroidCaBundle());
#endif
    const CURLcode result = curl_easy_perform(curl);
    long status = 0;
    curl_easy_getinfo(curl,CURLINFO_RESPONSE_CODE,&status);
    curl_easy_cleanup(curl);
    for (struct curl_slist *p = headers; p; p = p->next) online_wipe(p->data,strlen(p->data));
    curl_slist_free_all(headers);
    return result == CURLE_OK && (status == 200 || (status >= 400 && status < 500)) && job->bytes;
}

static TbBool post(const char *path) { return transmit(&request,path); }

static TbBool digest_password(const char *salt, char proof[65])
{
    if (strlen(salt) != 32 || strspn(salt,hex) != 32) return false;
    uint8_t bytes[16], hash[32];
    for (int i = 0; i < 16; ++i)
        bytes[i] = (uint8_t)((strchr(hex,salt[i*2])-hex)*16+(strchr(hex,salt[i*2+1])-hex));
    /* Argon2id, 19 MiB, two passes, one lane. Parameters are part of API v1. */
    const crypto_argon2_config config = {CRYPTO_ARGON2_ID,19456,2,1};
    const crypto_argon2_inputs inputs = { (const uint8_t *)request.password,bytes,
        (uint32_t)strlen(request.password),sizeof(bytes) };
    void *memory = malloc(config.nb_blocks*1024);
    if (!memory) return false;
    crypto_argon2(hash,sizeof(hash),memory,config,inputs,crypto_argon2_no_extras);
    free(memory);
    for (unsigned i = 0; i < sizeof(hash); ++i) {
        proof[i*2] = hex[hash[i]>>4];
        proof[i*2+1] = hex[hash[i]&15];
    }
    proof[64] = 0;
    online_wipe(hash,sizeof(hash));
    return true;
}

static TbBool send_proof(const char *salt)
{
    char proof[65] = {0};
    TbBool ok = digest_password(salt,proof);
    online_wipe(request.password,sizeof(request.password));
    if (ok) {
        if (request.op == OcReset)
            snprintf(request.body,sizeof(request.body),"{\"code\":\"%s\",\"salt\":\"%s\",\"proof\":\"%s\"}",
                request.code,salt,proof);
        else
            snprintf(request.body,sizeof(request.body),
                "{\"name\":\"%s\",\"salt\":\"%s\",\"proof\":\"%s\",\"remember\":%d}",
                request.name,salt,proof,(int)!!request.remember);
    }
    online_wipe(proof,sizeof(proof));
    return ok && post(routes[request.op]);
}

static TbBool authenticate(void)
{
    if (request.op == OcReset) return send_proof(request.salt);
    snprintf(request.body,sizeof(request.body),"{\"name\":\"%s\"}",request.name);
    if (!post("account")) return false;
    VALUE msg = {0};
    const TbBool parsed = !json_dom_parse(request.reply,request.bytes,NULL,0,&msg,NULL);
    const TbBool existing = number(&msg,"exists") == 1;
    if (!parsed || number(&msg,"ok") != 1) {
        value_fini(&msg);
        return parsed;
    }
    if (request.op == OcRegister && existing) {
        value_fini(&msg);
        request.bytes = (size_t)snprintf(request.reply,sizeof(request.reply),"{\"ok\":0,\"error\":\"taken\"}");
        return true;
    }
    TbBool ok = send_proof(string_at(&msg,"salt"));
    value_fini(&msg);
    return ok;
}

static int SDLCALL execute_call(void *unused)
{
    const TbBool password = request.op == OcRegister || request.op == OcLogin ||
        request.op == OcReset || request.op == OcReplace;
    request.delivered = password ? authenticate() : post(routes[request.op]);
    online_wipe(request.password,sizeof(request.password));
    online_wipe(request.body,sizeof(request.body));
    online_wipe(request.key,sizeof(request.key));
    SDL_SetAtomicInt(&request.done,1);
    return 0;
}

TbBool online_busy(void) { return request.thread != NULL; }

static TbBool start_call(int op)
{
    online.error[0] = 0;
    request.op = op;
    request.thread = SDL_CreateThread(execute_call,"online",NULL);
    if (request.thread) return true;
    online_wipe(&request,sizeof(request));
    SDL_strlcpy(online.error,"unavailable",sizeof(online.error));
    return false;
}

static TbBool valid_salt(const char *s)
{
    return strlen(s) == 32 && strspn(s,hex) == 32;
}

static TbBool valid_code(const char *s)
{
    /* Existing hex codes stay usable until they are spent or replaced. */
    return (strlen(s) == 13 && strspn(s,"23456789abcdefghjklmnpqrstuvwxyz") == 13) || valid_salt(s);
}

void online_format_code(const char code[33], char text[40])
{
    const size_t length = strlen(code);
    int n = 0;
    for (size_t i = 0; i < length && i < 32; ++i) {
        if (length == 13 ? (i == 4 || i == 9) : (i && i%4 == 0)) text[n++] = '-';
        text[n++] = (char)SDL_toupper(code[i]);
    }
    text[n] = 0;
}

TbBool online_parse_code(const char *text, char code[33])
{
    size_t n = 0;
    for (; *text; ++text) {
        if (*text == ' ' || *text == '-') continue;
        if (n == 32) { n = 0; break; }
        code[n++] = (char)SDL_tolower((unsigned char)*text);
    }
    code[n] = 0;
    if (valid_code(code)) return true;
    online_wipe(code,33);
    return false;
}

TbBool online_lookup(const char *code)
{
    if (online_busy() || online_has_session()) return false;
    if (!online_parse_code(code,request.code)) {
        SDL_strlcpy(online.error,"code",sizeof(online.error));
        return false;
    }
    snprintf(request.body,sizeof(request.body),"{\"code\":\"%s\"}",request.code);
    return start_call(OcLookup);
}

TbBool online_auth(int op, const char *name, char *password, TbBool remember)
{
    const size_t len = strlen(name);
    const char *failure = NULL;
    if (online_busy() || (op != OcLogin && op != OcRegister && op != OcReset && op != OcReplace) ||
        !!online_has_session() != (op == OcReplace)) failure = "busy";
    else if (op == OcReset && (!valid_code(online.recovery.code) || !valid_salt(online.recovery.salt))) failure = "code";
    else if (len < 3 || len >= sizeof(request.name) || !strchr(names,name[0]) ||
        name[len-1] == ' ' || strspn(name,"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789 _.-") != len)
        failure = "username";
    else if (SDL_utf8strlen(password) < 8 || strlen(password) >= sizeof(request.password)) failure = "password";
    if (!failure) {
        SDL_strlcpy(request.name,name,sizeof(request.name));
        SDL_strlcpy(request.password,password,sizeof(request.password));
        request.remember = remember;
        if (op == OcReplace) memcpy(request.key,device,sizeof(device));
        if (op == OcReset) {
            memcpy(request.code,online.recovery.code,sizeof(request.code));
            memcpy(request.salt,online.recovery.salt,sizeof(request.salt));
        }
    }
    online_wipe(password,strlen(password));
    if (failure) {
        SDL_strlcpy(online.error,failure,sizeof(online.error));
        return false;
    }
    return start_call(op);
}

TbBool online_call(int op, const char *format, ...)
{
    if (op <= OcRegister || op >= OcLookup || online_busy() || !online_has_session()) return false;
    va_list args;
    va_start(args,format);
    const int n = vsnprintf(request.body,sizeof(request.body),format,args);
    va_end(args);
    if (n <= 0 || n >= (int)sizeof(request.body)) return false;
    memcpy(request.key,device,sizeof(device));
    return start_call(op);
}

/* The wire picture starts at frames. Do not expose the local profile header,
 * player ID, career totals, file metadata, source rectangle or invisible pixels. */
TbBool online_picture(TbBool clear)
{
    if (clear) return online_call(OcPicture,"{\"picture\":\"\"}");
    if (online_busy() || !online_has_session()) return false;
    const struct PlayerCard *card = player_card_local();
    if (!card || !card->frames) return false;
    const size_t offset = offsetof(struct PlayerCard,frames);
    const size_t len = player_card_size(card)-offset;
    if ((len+2)/3*4+32 >= sizeof(request.body)) return false;
    const uint8_t *bytes = (const uint8_t *)card + offset;
    char *out = request.body;
    out += sprintf(out,"{\"picture\":\"");
    for (size_t i = 0; i < len; i += 3) {
        unsigned word = (unsigned)bytes[i]<<16;
        if (i+1 < len) word |= (unsigned)bytes[i+1]<<8;
        if (i+2 < len) word |= bytes[i+2];
        *out++ = alphabet[(word>>18)&63];
        *out++ = alphabet[(word>>12)&63];
        *out++ = i+1 < len ? alphabet[(word>>6)&63] : '=';
        *out++ = i+2 < len ? alphabet[word&63] : '=';
    }
    strcpy(out,"\"}");
    memcpy(request.key,device,sizeof(device));
    return start_call(OcPicture);
}

static TbBool picture(struct PlayerCard *out, const char *data)
{
    if (!data[0]) return true;
    const size_t n = strlen(data), offset = offsetof(struct PlayerCard,frames);
    if (n % 4 || n > 65668 || n < 4) return false;
    struct PlayerCard *raw = calloc(1,sizeof(*raw));
    if (!raw) return false;
    raw->version = 1;
    size_t used = offset;
    unsigned bits = 0, count = 0;
    TbBool valid = false;
    for (size_t i = 0; i < n; ++i) {
        if (data[i] == '=' && i >= n-2) break;
        const char *digit = strchr(alphabet,data[i]);
        if (!digit) goto done;
        bits = (bits<<6) | (unsigned)(digit-alphabet);
        count += 6;
        if (count >= 8) {
            if (used == sizeof(*raw)) goto done;
            count -= 8;
            ((uint8_t *)raw)[used++] = (uint8_t)(bits>>count);
        }
    }
    valid = player_card_receive(out,raw,used,0);
done:
    free(raw);
    return valid;
}

static int relation_of(const VALUE *obj)
{
    const char *s = string_at(obj,"relation");
    if (!strcmp(s,"self")) return OrSelf;
    if (!strcmp(s,"incoming")) return OrIncoming;
    if (!strcmp(s,"sent")) return OrSent;
    if (!strcmp(s,"friends")) return OrFriends;
    return OrNone;
}

static TbBool valid_id(const char *s)
{
    return strlen(s) == 8 && strspn(s,"0123456789ABCDEF") == 8;
}

static TbBool parse_player(const VALUE *obj, struct OnlinePlayer *player)
{
    const char *id = string_at(obj,"id"), *name = string_at(obj,"name");
    const VALUE *stats = value_dict_get(obj,"stats");
    if (!stats || !valid_id(id) || !name[0] || strlen(name) >= sizeof(player->name)) return false;
    SDL_strlcpy(player->name,name,sizeof(player->name));
    SDL_strlcpy(player->id,id,sizeof(player->id));
    player->level = number(obj,"level");
    player->tier = number(obj,"tier");
    player->frame = number(obj,"frame");
    player->title = number(obj,"title");
    player->best = number(obj,"best");
    player->unlocks = number(obj,"unlocks");
    player->milestones = number(obj,"milestones");
    player->devices = number(obj,"devices");
    player->pending = number(obj,"pending");
    player->selected = number(obj,"selected");
    player->created = large_number(obj,"created");
    player->xp = large_number(obj,"xp");
    player->next = large_number(obj,"next");
    player->required = number(obj,"required");
    player->rating = value_dict_get(stats,"rating") ? number(stats,"rating") : 1000;
    player->placements = number(stats,"placements");
    player->relation = relation_of(obj);
    if (player->tier < 0 || player->tier > 7 || player->best < 0 || player->best > 7 ||
        player->title < 0 || player->title > 10 || player->frame < 0 || player->frame > 10 ||
        player->unlocks < 0 || player->unlocks > 3 || player->level <= 0 || player->required <= 0 ||
        !picture(&player->card,string_at(obj,"picture"))) return false;
    player->shared = player->card.version != 0;
    struct ProfileTotals *dm = &player->card.matches, *worlds = &player->card.worlds;
    player->card.id = (uint32_t)strtoul(id,NULL,16);
    dm->seconds = large_number(stats,"seconds");
    dm->wins = number(stats,"wins");
    dm->losses = number(stats,"losses");
    dm->draws = number(stats,"draws");
    dm->count = dm->wins+dm->losses+dm->draws;
    dm->drops = number(stats,"drops");
    dm->departures = number(stats,"forfeits");
    worlds->count = number(stats,"worlds");
    worlds->seconds = large_number(stats,"played");
    worlds->hearts = large_number(stats,"keepers");
    worlds->heroes = large_number(stats,"heroes");
    worlds->kills = large_number(stats,"creatures");
    worlds->day = large_number(stats,"day");
    worlds->gold = large_number(stats,"gold");
    return player_card_finish(&player->card,player->created);
}

/* Keep the currently displayed profile intact until every field of the
 * replacement, including its cosmetics and cropped portrait, has passed. */
static TbBool read_player(const VALUE *obj, struct OnlinePlayer *player)
{
    struct OnlinePlayer *next = calloc(1,sizeof(*next));
    if (!next) return false;
    TbBool ok = parse_player(obj,next);
    if (ok) *player = *next;
    free(next);
    return ok;
}

TbBool online_public_card(const char *data, size_t len, const char *id, struct PlayerCard *dest)
{
    VALUE msg = {0};
    struct OnlinePlayer *player = calloc(1,sizeof(*player));
    TbBool ok = player && !json_dom_parse(data,len,NULL,0,&msg,NULL) &&
        !strcmp(id,string_at(&msg,"id")) && parse_player(&msg,player);
    if (ok) memcpy(dest,&player->card,player_card_size(&player->card));
    value_fini(&msg);
    free(player);
    return ok;
}

static TbBool read_rows(const VALUE *msg)
{
    const VALUE *items = value_dict_get(msg,"items");
    if (value_type(items) != VALUE_ARRAY || value_array_size(items) > OnlineRows) return false;
    online.more = number(msg,"more") != 0;
    online.count = (int)value_array_size(items);
    memset(online.row,0,sizeof(online.row));
    for (int i = 0; i < online.count; ++i) {
        const VALUE *obj = value_array_get(items,i);
        struct OnlineRow *r = &online.row[i];
        const char *id = string_at(obj,"id");
        if (*id && (strlen(id) >= sizeof(r->id) ||
            strspn(id,"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_-") != strlen(id))) return false;
        SDL_strlcpy(r->id,id,sizeof(r->id));
        SDL_strlcpy(r->name,string_at(obj,"name"),sizeof(r->name));
        SDL_strlcpy(r->host,string_at(obj,"host"),sizeof(r->host));
        SDL_strlcpy(r->result,string_at(obj,"result"),sizeof(r->result));
        SDL_strlcpy(r->reason,string_at(obj,"reason"),sizeof(r->reason));
        SDL_strlcpy(r->kind,string_at(obj,"kind"),sizeof(r->kind));
        r->score = large_number(obj,"score");
        r->position = number(obj,"position");
        r->tier = number(obj,"tier");
        r->level = number(obj,"level");
        r->relation = relation_of(obj);
        const VALUE *delta = value_dict_get(obj,"delta");
        r->delta = delta && value_is_compatible(delta,VALUE_INT32) ? value_int32(delta) : 0;
        r->xp = large_number(obj,"xp");
        r->day = large_number(obj,"day");
        r->heroes = large_number(obj,"heroes");
        r->keepers = large_number(obj,"keepers");
        r->ended = large_number(obj,"ended");
        r->seconds = large_number(obj,"seconds");
        if (!r->ended) {
            r->ended = large_number(obj,"updated");
            r->seconds = large_number(obj,"played");
        }
        r->free = number(obj,"free");
        r->mine = number(obj,"mine");
    }
    return true;
}

static TbBool read_status(const VALUE *msg)
{
    static const char *const phases[] = {"idle","queued","loading","ready","playing","waiting"};
    const char *state = string_at(msg,"phase");
    int phase = 0;
    while (phase < (int)(sizeof(phases)/sizeof(phases[0])) && strcmp(state,phases[phase])) ++phase;
    if (phase > OpWaiting) return false;
    online.ranked = !strcmp(string_at(msg,"kind"),"ranked");
    online.waited = number(msg,"waited");
    online.servers = number(msg,"servers");
    online.world_ticket = 0;
    memset(&online.match,0,sizeof(online.match));
    if (phase == OpReady || phase == OpPlaying) {
        const char *address = string_at(msg,"address");
        const uint64_t ticket = online_read_hex(string_at(msg,"ticket"));
        if (!ticket || !*address || strlen(address) >= sizeof(online.address) ||
            strspn(address,"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789.-:") != strlen(address))
            return false;
        SDL_strlcpy(online.address,address,sizeof(online.address));
        if (request.op == OcJoin) online.world_ticket = ticket;
        else {
            const char *id = string_at(msg,"id");
            if (strlen(id) != 32 || strspn(id,hex) != 32 || strcmp(string_at(msg,"build"),online_build())) return false;
            struct OnlineMatch *m = &online.match;
            m->seed = number(msg,"seed");
            m->self = number(msg,"seat");
            if (!m->seed || m->self < 0 || m->self > 1 ||
                strcmp(online.me.id,string_at(msg,m->self ? "p1" : "p0"))) return false;
            char session[17];
            SDL_strlcpy(session,id,sizeof(session));
            m->session = online_read_hex(session);
            m->ticket[m->self] = ticket;
            m->rejoining = phase == OpPlaying;
            SDL_strlcpy(m->name[0],string_at(msg,"name0"),sizeof(m->name[0]));
            SDL_strlcpy(m->name[1],string_at(msg,"name1"),sizeof(m->name[1]));
            const VALUE *self = value_dict_get(msg,"profile");
            if (!self || strcmp(online.me.id,string_at(self,"id")) || !read_player(self,&online.me)) return false;
            const VALUE *opponent = value_dict_get(msg,"opponent");
            if (!opponent || !read_player(opponent,&online.opponent) ||
                strcmp(online.opponent.id,string_at(msg,m->self ? "p0" : "p1"))) return false;
        }
    }
    online.phase = phase;
    return true;
}

static TbBool apply_reply(const VALUE *msg)
{
    if (number(msg,"ok") != 1) {
        const char *error = string_at(msg,"error");
        if (!strcmp(error,"unauthorized")) online_forget();
        SDL_strlcpy(online.error,*error ? error : "unavailable",sizeof(online.error));
        return true;
    }
    online.season = number(msg,"season");
    switch (request.op) {
    case OcLookup: {
        const char *name = string_at(msg,"name"), *salt = string_at(msg,"salt");
        if (!valid_salt(salt) || !*name || strlen(name) >= sizeof(online.recovery.name)) return false;
        memcpy(online.recovery.code,request.code,sizeof(request.code));
        SDL_strlcpy(online.recovery.salt,salt,sizeof(online.recovery.salt));
        SDL_strlcpy(online.recovery.name,name,sizeof(online.recovery.name));
        return true;
    }
    case OcReset: case OcReplace: {
        const char *code = string_at(msg,"code");
        if (!valid_code(code)) return false;
        online_wipe(&online.recovery,sizeof(online.recovery));
        SDL_strlcpy(online.recovery.code,code,sizeof(online.recovery.code));
        SDL_strlcpy(online.recovery.name,request.name,sizeof(online.recovery.name));
        return true;
    }
    case OcRegister: case OcLogin: {
        const char *key = string_at(msg,"device");
        if (strlen(key) != 64 || strspn(key,hex) != 64 || !read_player(msg,&online.me)) return false;
        const char *code = string_at(msg,"code");
        if (request.op == OcRegister && valid_code(code)) {
            SDL_strlcpy(online.recovery.code,code,sizeof(online.recovery.code));
            SDL_strlcpy(online.recovery.name,online.me.name,sizeof(online.recovery.name));
        }
        social_reset();
        SDL_strlcpy(device,key,sizeof(device));
        restored = true;
        online.save_failed = !online_session_file(origin(),request.remember ? device : NULL,request.remember);
        return true;
    }
    case OcInspect: case OcAdd: case OcAccept: case OcRemove: return read_player(msg,&online.viewed);
    case OcProfile: case OcPicture: case OcEquip: case OcRevoke: return read_player(msg,&online.me);
    case OcWorlds:
        online.servers = number(msg,"servers");
        return read_rows(msg);
    case OcFriends:
        online.me.pending = number(msg,"pending");
        return read_rows(msg);
    case OcBoard: case OcHistory: {
        const VALUE *rank = value_dict_get(msg,"rank");
        if (rank) {
            online.me.rating = number(rank,"rating");
            online.me.placements = number(rank,"placements");
            online.me.tier = number(rank,"tier");
        }
        return read_rows(msg);
    }
    case OcQueue: case OcStatus: case OcCancel: case OcJoin: case OcLeave: return read_status(msg);
    case OcLogout: online_forget(); return true;
    default: return false;
    }
}

int online_poll(void)
{
    if (!online_busy() || !SDL_GetAtomicInt(&request.done)) return OcNone;
    SDL_WaitThread(request.thread,NULL);
    int op = request.op;
    VALUE msg = {0};
    if (!request.delivered || json_dom_parse(request.reply,request.bytes,NULL,0,&msg,NULL) || !apply_reply(&msg)) {
        if (op == OcLogout) online_forget();
        SDL_strlcpy(online.error,"unavailable",sizeof(online.error));
    }
    value_fini(&msg);
    online_wipe(&request,sizeof(request));
    return op;
}

#include "online_social.inc"

void online_shutdown(void)
{
    social_reset();
    if (online_busy()) {
        SDL_SetAtomicInt(&request.stop,1);
        SDL_WaitThread(request.thread,NULL);
    }
    online_wipe(&request,sizeof(request));
    online_wipe(device,sizeof(device));
    online_wipe(&online,sizeof(online));
}
