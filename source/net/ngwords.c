// ngwords.c - see ngwords.h
#include "net/ngwords.h"
#include <string.h>
#include "net/net_proto.h"
#include "net/net_sync.h"
#include "platform/net_soc.h"
#include "platform/net_uds.h"

int32_t ng_since(uint32_t now, uint32_t then) { return (int32_t)(now - then); }

const char *ng_refuse_words(int refuse) {
    switch (refuse) {
    case NET_REFUSE_FULL: return "THE GAME IS FULL";
    case NET_REFUSE_VERSION: return "VERSION DIFFERS - UPDATE";
    case NET_REFUSE_CODE: return "WRONG JOIN CODE";
    default: return "REFUSED";
    }
}

const char *ng_scene_words(int scene) {
    return scene == NET_SCENE_BUILD ? "BUILDING" : scene == NET_SCENE_FLY ? "FLYING" : "IN LOBBY";
}

static int has(const char *s, const char *what) { return s && strstr(s, what) != NULL; }

static const char *server_words(const NgFacts *f) {
    if (f->sync == NS_REFUSED) return ng_refuse_words(f->refuse);
    if (f->sock == NETSOC_FAILED || f->sock == NETSOC_LOST || f->sock == NETSOC_CLOSED) {
        if (has(f->sockErr, "LOOKUP")) return "CANNOT FIND THE SERVER ADDRESS";
        if (has(f->sockErr, "BAD SERVER") || has(f->sockErr, "NO SERVER")) return "THE SERVER ADDRESS IS WRONG";
        return "NO WI-FI";
    }
    if (f->sock == NETSOC_RESOLVING) return f->waitMs > 12000 ? "CANNOT FIND THE SERVER ADDRESS" : "";
    if (f->sync == NS_ON) return "";
    if (f->socRefused) return "SERVER NOT ANSWERING";
    if (f->waitMs >= NG_JOIN_WAIT_MS) return f->sync == NS_LOST ? "CONNECTION LOST - TRYING AGAIN" : "SERVER NOT ANSWERING";
    return "";
}

static const char *local_words(const NgFacts *f) {
    if (f->sync == NS_REFUSED) return ng_refuse_words(f->refuse);
    if (f->uds == NETUDS_ENDED) return f->mode == NGW_GUEST ? "HOST LEFT" : "LOCAL WIRELESS ENDED";
    if (f->uds == NETUDS_OFF || f->uds == NETUDS_IDLE) return "NO LOCAL WIRELESS";
    if (f->uds == NETUDS_CREATING || f->uds == NETUDS_JOINING) return "";
    if (f->sync == NS_ON) return "";
    if (f->waitMs >= NG_JOIN_WAIT_MS && f->mode == NGW_GUEST)
        return f->sync == NS_LOST ? "CONNECTION LOST - TRYING AGAIN" : "HOST NOT ANSWERING";
    return "";
}

const char *ng_problem_words(const NgFacts *f) {
    if (f->mode == NGW_SERVER) return server_words(f);
    if (f->mode == NGW_HOST || f->mode == NGW_GUEST) return local_words(f);
    return "";
}
