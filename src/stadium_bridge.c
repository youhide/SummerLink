#include "stadium_bridge.h"
#include "provision.h"
enum { HEARTBEAT_BODY=60,HEARTBEAT_WIRE=92,ACTION_BODY=84,ACTION_WIRE=116,END_BODY=68,END_WIRE=100 };
/* Pending-decision retry cadence: 40 current-action, 20 retained-ACK and
 * 4 heartbeat packets/s. Fresh decisions can trigger immediate sends;
 * the regional rate cap remains authoritative. Phase-tail traffic does
 * not overlap active semantic decisions. */
enum { ACTION_RETRY_MS=25, PREVIOUS_RETRY_MS=50, MENU_RETRY_MS=20 };
static sl_result fail(sl_stadium_bridge *s){s->failed=true;return SL_BAD;}
static bool observe(sl_stadium_bridge *s,uint64_t now){
    if(s->failed||now<s->last_time){(void)fail(s);return false;}
    s->last_time=now;return true;
}
static bool valid_auth(const sl_stadium_bridge *s,const sl_auth *a){
    return a&&a->established&&!a->failed&&a->session==s->session&&a->player==s->role;
}
sl_result sl_stadium_bridge_init(sl_stadium_bridge *s,uint64_t session,unsigned role,uint64_t now){
    memset(s,0,sizeof *s);
    if(!session||role>1)return fail(s);
    s->session=session;s->role=role;s->next=1;s->last_time=s->last_heartbeat=now;return SL_OK;
}
static bool phase_agrees(const sl_stadium_bridge *s){
    return s->phase&&s->remote_phase&&s->frontier==s->remote_frontier;
}
sl_result sl_stadium_bridge_remember_menu(sl_stadium_bridge *s,const uint8_t *p,size_t n){
    sl_input_packet packet;
    if(s->failed||s->phase||s->menu_frozen||sl_decode_inputs(s->session,s->role,p,n,&packet)!=SL_OK)return fail(s);
    uint32_t end=packet.first+packet.count;
    if(s->menu_len){
        sl_input_packet old;
        if(sl_decode_inputs(s->session,s->role,s->menu_tail,s->menu_len,&old)!=SL_OK)return fail(s);
        for(unsigned i=0;i<packet.count;i++){
            uint32_t frame=packet.first+i;
            if(frame<old.first||frame-old.first>=old.count)continue;
            sl_input a=packet.input[i],b=old.input[frame-old.first];
            if(a.buttons!=b.buttons||a.x!=b.x||a.y!=b.y)return fail(s);
        }
        if(end<s->menu_end||(end==s->menu_end&&packet.progress<old.progress))return SL_STALE;
        if(packet.progress<old.progress)return fail(s);
    }
    memcpy(s->menu_tail,p,n);s->menu_len=n;s->menu_end=end;return SL_OK;
}
sl_result sl_stadium_bridge_freeze_menu(sl_stadium_bridge *s){
    if(s->failed||!s->phase||s->menu_frozen||!s->menu_len||s->menu_end!=s->frontier)return fail(s);
    s->menu_frozen=true;s->next_menu_retry=0;return SL_OK;
}
sl_result sl_stadium_bridge_menu_retry(sl_stadium_bridge *s,uint64_t now,uint8_t *p,size_t *n){
    *n=0;
    if(!observe(s,now)||sl_stadium_bridge_expired(s,now)||UINT64_MAX-now<MENU_RETRY_MS)return fail(s);
    if(!s->menu_frozen||phase_agrees(s)||now<s->next_menu_retry)return SL_WAIT;
    memcpy(p,s->menu_tail,s->menu_len);*n=s->menu_len;s->next_menu_retry=now+MENU_RETRY_MS;return SL_OK;
}
static bool actions_agree(const sl_stadium_bridge *s){
    return s->local_have&&s->remote_have&&s->local.decision==s->remote.decision&&
        s->local.digest==s->remote.digest&&s->local.mask==s->remote.mask;
}
static bool result_agrees(const sl_stadium_bridge *s){
    return s->outcome&&s->remote_end&&s->final.digest==s->peer_final.digest&&
        s->final.winner==s->peer_final.winner&&s->final.frame==s->peer_final.frame&&s->final_decision==s->peer_decision;
}
sl_result sl_stadium_bridge_local(sl_stadium_bridge *s,const uint8_t *p,size_t n,uint64_t now){
    if(!observe(s,now))return SL_BAD;
    sl_phase b;sl_action a;sl_terminal t;
    if(sl_phase_decode(p,n,&b)){
        if(b.session!=s->session||b.role!=s->role||s->phase||s->outcome)return fail(s);
        s->phase=true;s->frontier=b.frontier;s->entered=now;s->next_heartbeat=now;
        return s->remote_phase&&s->remote_frontier!=s->frontier?fail(s):SL_OK;
    }
    if(!s->phase||s->local_end)return fail(s);
    if(sl_action_decode(p,n,&a)){
        if(a.session!=s->session||a.role!=s->role||a.decision!=s->next||s->outcome||(s->remote_end&&a.decision>s->peer_decision))return fail(s);
        if(s->local_have)return sl_action_same(&s->local,&a)?SL_OK:fail(s);
        if(!s->remote_have)s->pending_since=now;
        s->local=a;s->local_have=true;s->next_action=now;
        return s->remote_have&&!actions_agree(s)?fail(s):SL_OK;
    }
    if(!sl_terminal_decode(p,n,&t)||t.session!=s->session||t.role!=s->role||
       t.frame!=s->frontier||t.type==SL_TERMINAL_CONFIRM||s->local_have||s->remote_have)return fail(s);
    if(t.type==SL_TERMINAL_OUTCOME){
        if(s->outcome)return fail(s);
        s->outcome=true;s->final=t;s->final_decision=s->next-1;
        return s->remote_end&&!result_agrees(s)?fail(s):SL_OK;
    }
    if(!s->outcome||s->final.digest!=t.digest||s->final.winner!=t.winner)return fail(s);
    s->local_end=true;s->next_end=now;s->pending_since=now;return SL_OK;
}
static bool verify(const sl_auth *a,const uint8_t *p,size_t body){
    uint8_t tag[32];bool ok=a->crypto.hmac(a->key,p,body,tag)&&a->crypto.equal(tag,p+body,32);
    sl_secure_clear(tag,sizeof tag);return ok;
}
static bool header_ok(const sl_stadium_bridge *s,const uint8_t *p){
    return p[4]==1-s->role&&sl_action_get(p+8,8)==s->session;
}
sl_result sl_stadium_bridge_receive(sl_stadium_bridge *s,const sl_auth *a,const uint8_t *p,size_t n,uint64_t now){
    if(!observe(s,now))return SL_BAD;
    if(!valid_auth(s,a))return SL_STALE;
    size_t body;
    if(n==HEARTBEAT_WIRE&&!memcmp(p,"SLH1",4))body=HEARTBEAT_BODY;
    else if(n==ACTION_WIRE&&!memcmp(p,"SAX1",4))body=ACTION_BODY;
    else if(n==END_WIRE&&!memcmp(p,"SLT2",4))body=END_BODY;
    else return SL_STALE;
    unsigned noff=body==END_BODY?36:24;
    if(!header_ok(s,p)||memcmp(p+noff,a->peer,16)||memcmp(p+noff+16,a->nonce,16)||!verify(a,p,body))return SL_STALE;
    uint64_t seq=sl_action_get(p+16,8);if(!seq||seq==UINT64_MAX)return fail(s);
    if(body==HEARTBEAT_BODY){
        if(seq<=s->heartbeat_rx)return SL_STALE;
        uint32_t frontier=(uint32_t)sl_action_get(p+56,4);
        if(p[5]>1||p[6]||p[7]||(!p[5]&&frontier)||(p[5]&&!frontier)||
           (s->remote_phase&&(!p[5]||frontier!=s->remote_frontier)))return fail(s);
        s->heartbeat_rx=seq;s->last_heartbeat=now;
        if(p[5]){s->remote_phase=true;s->remote_frontier=frontier;}
        return s->phase&&s->remote_phase&&!phase_agrees(s)?fail(s):SL_OK;
    }
    if(!phase_agrees(s))return SL_STALE; /* peer phase heartbeat can reorder */
    if(body==ACTION_BODY){
        if(seq<=s->action_rx)return SL_STALE;
        sl_action v;
        if(p[5]>1||p[6]||p[7]||!sl_action_decode(p+56,SL_ACTION_SIZE,&v)||
           v.session!=s->session||v.role!=1-s->role)return fail(s);
        if(v.decision<s->next)return SL_STALE;
        if(v.decision>s->next)return SL_STALE; /* bounded current decision; retry later */
        if(s->outcome||(s->remote_end&&v.decision!=s->peer_decision))return fail(s);
        if(s->remote_have&&!sl_action_same(&s->remote,&v))return fail(s);
        if(p[5]&&!s->local_have)return fail(s);
        bool first=!s->remote_have;
        if(!s->local_have&&!s->remote_have)s->pending_since=now;
        s->remote=v;s->remote_have=true;s->action_rx=seq;
        s->previous_have=false;
        if(p[5])s->remote_ack=true;
        if(first)s->next_action=now;
        return s->local_have&&!actions_agree(s)?fail(s):SL_OK;
    }
    if(seq<=s->end_rx)return SL_STALE;
    uint32_t decision=(uint32_t)sl_action_get(p+24,4);
    sl_terminal t={s->session,sl_action_get(p+28,8),s->frontier,SL_TERMINAL_END,p[4],p[6]};
    /* The peer may finish exactly one decision before us if its final ACK
       overtakes an END datagram. Only that already-offered decision may
       still complete. The phase frontier remains separately authenticated. */
    if(p[5]>1||p[7]||!sl_terminal_valid(&t)||decision<s->next-1||decision>s->next||
       (decision==s->next&&!s->local_have)||
       (p[5]&&!s->local_end))return fail(s);
    if(s->remote_end&&(s->peer_final.digest!=t.digest||s->peer_final.winner!=t.winner||s->peer_decision!=decision))return fail(s);
    bool first=!s->remote_end;
    s->remote_end=true;s->peer_final=t;s->peer_decision=decision;s->end_rx=seq;if(p[5])s->end_ack=true;
    if(first)s->next_end=now;
    return s->outcome&&!result_agrees(s)?fail(s):SL_OK;
}
static sl_result seal(sl_stadium_bridge *s,const sl_auth *a,uint8_t *p,size_t body,size_t *n){
    if(!a->crypto.hmac(a->key,p,body,p+body))return fail(s);
    *n=body+32;return SL_OK;
}
static bool base(sl_stadium_bridge *s,const sl_auth *a,uint8_t *p,size_t n,const char *magic,uint64_t *seq,unsigned off){
    if(*seq>=UINT64_MAX-1)return false;
    memset(p,0,n);memcpy(p,magic,4);p[4]=(uint8_t)s->role;
    sl_action_put(p+8,s->session,8);sl_action_put(p+16,++*seq,8);
    memcpy(p+off,a->nonce,16);memcpy(p+off+16,a->peer,16);return true;
}
sl_result sl_stadium_bridge_tick(sl_stadium_bridge *s,const sl_auth *a,uint64_t now,uint8_t *p,size_t *n){
    *n=0;
    if(!observe(s,now)||UINT64_MAX-now<250||sl_stadium_bridge_expired(s,now))return fail(s);
    if(!valid_auth(s,a))return s->phase?fail(s):SL_WAIT;
    if(now>=s->next_heartbeat){
        if(!base(s,a,p,HEARTBEAT_WIRE,"SLH1",&s->heartbeat_tx,24))return fail(s);
        p[5]=(uint8_t)s->phase;sl_action_put(p+56,s->frontier,4);s->next_heartbeat=now+250;
        return seal(s,a,p,HEARTBEAT_BODY,n);
    }
    if(!phase_agrees(s))return SL_WAIT;
    if(s->local_end&&now>=s->next_end){
        if(!base(s,a,p,END_WIRE,"SLT2",&s->end_tx,36))return fail(s);
        p[5]=(uint8_t)s->remote_end;p[6]=s->final.winner;
        sl_action_put(p+24,s->final_decision,4);sl_action_put(p+28,s->final.digest,8);
        s->next_end=now+50;return seal(s,a,p,END_BODY,n);
    }
    if(s->previous_have&&now>=s->next_previous){
        if(!base(s,a,p,ACTION_WIRE,"SAX1",&s->action_tx,24))return fail(s);
        p[5]=1;if(!sl_action_encode(p+56,&s->previous))return fail(s);
        s->next_previous=now+PREVIOUS_RETRY_MS;return seal(s,a,p,ACTION_BODY,n);
    }
    if(s->local_have&&now>=s->next_action){
        if(!base(s,a,p,ACTION_WIRE,"SAX1",&s->action_tx,24))return fail(s);
        /* The prior acknowledged decision remains retransmittable until a
         * new local action arrives; peers need not present at equal rates. */
        const sl_action *v=&s->local;
        p[5]=(uint8_t)s->remote_have;
        if(!sl_action_encode(p+56,v))return fail(s);
        s->next_action=now+ACTION_RETRY_MS;return seal(s,a,p,ACTION_BODY,n);
    }
    return SL_WAIT;
}
sl_result sl_stadium_bridge_delivery(sl_stadium_bridge *s,uint8_t *p,size_t *n){
    *n=0;if(s->failed)return SL_BAD;
    if(phase_agrees(s)&&actions_agree(s)&&s->remote_ack){
        *n=sl_action_encode(p,&s->remote);return *n?SL_OK:fail(s);
    }
    if(s->local_end&&s->end_ack&&result_agrees(s)&&!s->end_delivered){
        sl_terminal v=s->peer_final;v.type=SL_TERMINAL_CONFIRM;
        *n=sl_terminal_encode(p,&v);return *n?SL_OK:fail(s);
    }
    return SL_WAIT;
}
void sl_stadium_bridge_delivered(sl_stadium_bridge *s){
    if(s->local_have&&s->remote_have&&s->remote_ack){
        s->previous=s->local;s->previous_have=true;s->next_previous=0;
        s->local_have=s->remote_have=s->remote_ack=false;s->pending_since=0;
        if(s->next==UINT32_MAX-1)s->failed=true;else s->next++;
    }else if(s->local_end&&s->remote_end&&s->end_ack){s->end_delivered=true;s->pending_since=0;}
    else s->failed=true;
}
bool sl_stadium_bridge_expired(const sl_stadium_bridge *s,uint64_t now){
    if(s->failed)return true;
    if(!s->phase)return false;
    if(!s->remote_phase&&(now<s->entered||now-s->entered>=15000))return true;
    if((s->local_have||s->remote_have||(s->local_end&&!s->end_delivered))&&
       (now<s->pending_since||now-s->pending_since>=(s->local_end?30000:120000)))return true;
    uint64_t last=s->last_heartbeat>s->entered?s->last_heartbeat:s->entered;
    return now<last||now-last>=5000;
}
