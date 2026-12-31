/* Independent menu mailbox. Presence never occupies the match/login worker.
 * No pointers from a JSON reply or a player slot survive the callback. */
struct SocialData social;
static struct SocialData pending_social;
enum { SocialFaces = 32 };
static struct {
    char id[9];
    uint64_t revision, last;
    struct PlayerCard card;
} faces[SocialFaces];

static void social_reset(void)
{
    if (courier.thread) {
        SDL_SetAtomicInt(&courier.stop,1);
        SDL_WaitThread(courier.thread,NULL);
    }
    online_wipe(&courier,sizeof(courier));
    online_wipe(&social,sizeof(social));
    online_wipe(&pending_social,sizeof(pending_social));
    online_wipe(faces,sizeof(faces));
}

TbBool social_blocked(const char *id)
{
    if (!id || !*id) return false;
    for (int i = 0; i < social.blocks; ++i)
        if (!strcmp(social.blocked[i].id,id)) return true;
    return false;
}

static int SDLCALL social_job(void *unused)
{
    courier.delivered = transmit(&courier,"social");
    online_wipe(courier.key,sizeof(courier.key));
    online_wipe(courier.body,sizeof(courier.body));
    SDL_SetAtomicInt(&courier.done,1);
    return 0;
}

TbBool social_busy(void) { return courier.thread != NULL; }

TbBool social_call(const char *body)
{
    if (social_busy() || !online_has_session() || strlen(body) >= sizeof(courier.body)) return false;
    memcpy(courier.key,device,sizeof(device));
    SDL_strlcpy(courier.body,body,sizeof(courier.body));
    courier.thread = SDL_CreateThread(social_job,"social",NULL);
    if (courier.thread) return true;
    online_wipe(&courier,sizeof(courier));
    return false;
}

const struct PlayerCard *social_face(const struct SocialContact *who, TbBool fetch)
{
    if (!who->portrait) return NULL;
    for (int i = 0; i < SocialFaces; ++i) {
        if (faces[i].revision != who->portrait || strcmp(faces[i].id,who->id)) continue;
        faces[i].last = SDL_GetTicks();
        return faces[i].card.version ? &faces[i].card : NULL;
    }
    if (fetch && !social_busy()) {
        char buf[80];
        snprintf(buf,sizeof(buf),"{\"action\":\"portrait\",\"id\":\"%s\"}",who->id);
        social_call(buf);
    }
    return NULL;
}

static TbBool social_contacts(const VALUE *items, struct SocialContact *rows, int *count)
{
    if (value_type(items) != VALUE_ARRAY || value_array_size(items) > SocialLimit) return false;
    *count = (int)value_array_size(items);
    for (int i = 0; i < *count; ++i) {
        const VALUE *obj = value_array_get(items,i);
        struct SocialContact *r = rows+i;
        const char *id = string_at(obj,"id"), *name = string_at(obj,"name"), *nonce = string_at(obj,"nonce");
        if (!valid_id(id) || !*name || strlen(name) >= sizeof(r->name) ||
            (*nonce && (strlen(nonce) != 16 || strspn(nonce,hex) != 16))) return false;
        SDL_strlcpy(r->id,id,sizeof(r->id));
        SDL_strlcpy(r->name,name,sizeof(r->name));
        SDL_strlcpy(r->nonce,nonce,sizeof(r->nonce));
        SDL_strlcpy(r->preview,string_at(obj,"preview"),sizeof(r->preview));
        r->seq = large_number(obj,"seq");
        r->portrait = large_number(obj,"portrait");
        r->relation = relation_of(obj);
        r->invites = number(obj,"invites") == 1;
        r->available = number(obj,"online") == 1;
        r->unread = number(obj,"unread") == 1;
    }
    return true;
}

static TbBool social_reply(const VALUE *msg)
{
    if (number(msg,"ok") != 1) {
        const char *err = string_at(msg,"error");
        if (!strcmp(err,"unauthorized")) {
            if (!online_busy()) online_forget();
            return true;
        }
        SDL_strlcpy(social.error,*err ? err : "unavailable",sizeof(social.error));
        return true;
    }
    const char *face = string_at(msg,"portraitId");
    if (*face) {
        if (!valid_id(face)) return false;
        int slot = 0;
        for (int i = 1; i < SocialFaces; ++i)
            if (faces[i].last < faces[slot].last) slot = i;
        memset(&faces[slot],0,sizeof(faces[slot]));
        if (!picture(&faces[slot].card,string_at(msg,"picture"))) return false;
        SDL_strlcpy(faces[slot].id,face,sizeof(faces[slot].id));
        faces[slot].revision = large_number(msg,"revision");
        faces[slot].last = SDL_GetTicks();
        ++social.revision;
        return true;
    }
    struct SocialData *next = &pending_social;
    memset(next,0,sizeof(*next));
    const char *id = string_at(msg,"id"), *name = string_at(msg,"name"), *join = string_at(msg,"join");
    if (!valid_id(id) || !*name || strlen(name) >= sizeof(next->name) ||
        (*join && (strlen(join) != 10 || strspn(join,hex) != 10))) return false;
    SDL_strlcpy(next->id,id,sizeof(next->id));
    SDL_strlcpy(next->name,name,sizeof(next->name));
    SDL_strlcpy(next->query,string_at(msg,"query"),sizeof(next->query));
    SDL_strlcpy(next->thread,string_at(msg,"thread"),sizeof(next->thread));
    SDL_strlcpy(next->join,join,sizeof(next->join));
    next->invites = number(msg,"invites") == 1;
    if (!social_contacts(value_dict_get(msg,"contacts"),next->contacts,&next->count) ||
        !social_contacts(value_dict_get(msg,"blocks"),next->blocked,&next->blocks) ||
        !social_contacts(value_dict_get(msg,"results"),next->results,&next->found)) return false;
    const VALUE *lines = value_dict_get(msg,"messages");
    if (value_type(lines) != VALUE_ARRAY || value_array_size(lines) > SocialLines) return false;
    next->messages = (int)value_array_size(lines);
    for (int i = 0; i < next->messages; ++i) {
        const VALUE *row = value_array_get(lines,i);
        next->lines[i].mine = number(row,"mine") == 1;
        SDL_strlcpy(next->lines[i].text,string_at(row,"text"),sizeof(next->lines[i].text));
    }
    next->revision = social.revision+1;
    next->live = true;
    social = *next;
    return true;
}

TbBool social_poll(void)
{
    if (!social_busy() || !SDL_GetAtomicInt(&courier.done)) return false;
    SDL_WaitThread(courier.thread,NULL);
    courier.thread = NULL;
    VALUE msg = {0};
    social.error[0] = 0;
    if (!courier.delivered || json_dom_parse(courier.reply,courier.bytes,NULL,0,&msg,NULL) || !social_reply(&msg)) {
        SDL_strlcpy(social.error,"unavailable",sizeof(social.error));
        social.live = false;
    }
    value_fini(&msg);
    online_wipe(&courier,sizeof(courier));
    return true;
}
