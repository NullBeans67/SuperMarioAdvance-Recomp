#include "recomp_net/lan_room.h"
#include "platform/rnet_platform.h"
#include "protocol/rnet_protocol.h"
#include "platform/rnet_stun_internal.h"
#include "auth/rnet_sha256.h"
#include "crypto/rnet_secure.h"
#include "recomp_net/net_text.h"
#include <stdlib.h>
#include <string.h>
#include <limits.h>
#include <stdio.h>
#ifndef _WIN32
#include <sys/socket.h>
#endif

/* The complete mod configuration plus all eight maximum-length seat names. */
enum { PKT_MAX=4096, HEADER=36, SEAL_HEAD=12, WIRE_MAX=PKT_MAX+SEAL_HEAD+RNET_SECURE_OVERHEAD, RETRY_MS=200, TIMEOUT_MS=10000, HANDOFF_MS=800 };
/* Nothing a guest sends is larger; work spent on strangers is bounded per pump. */
enum { GUEST_PKT_MAX=1024, STRANGERS_PER_PUMP=48, PACKETS_PER_PUMP=2048, PUMP_BUDGET_MS=4 };
/* Entries being agreed: each costs the host about a millisecond, once. */
enum { PENDING_MAX=16, PENDING_PER_IP=4, PENDING_MS=10000, ANSWERS_PER_PUMP=4 };
enum { COOKIE_MS=20000, WRONG_MAX=5, WRONG_BLOCK_MS=30000, PUNCH_MS=60000, PUNCH_EVERY_MS=250,
       STUN_KEEP_MS=15000, STUN_RETRY_MS=500, STUN_TRIES=8, RTT_SAMPLES=8 };
enum { JOIN=1,ROOM,ACK,OP,LEAVE,START,START_ACK,NAK,CLOSE,PING,PONG,CHAT_REQUEST,CHAT_ECHO,CHALLENGE,PUNCH,KEY,ENTER };
enum { READY=1,MOVE=2 };
/* 3: encrypted. In the clear only what cannot be otherwise: JOIN, CHALLENGE,
 * KEY (the key exchange), NAK (a refusal before there is a key) and PUNCH (says
 * nothing). All the rest is sealed: this magic with 0x83, the member's id, then
 * the link's counter, ciphertext and tag. */
static const rnet_u8 magic[8]={'R','N','E','T','L','R','4',3};
static const rnet_u8 sealed_magic[8]={'R','N','E','T','L','R','4',0x83};
typedef struct Buffer {rnet_u8 bytes[PKT_MAX];size_t at,end;int valid;} Buffer;
typedef struct MemberLink {
    struct sockaddr_in address;
    rnet_u32 id,sequence,room_ack,start_ack;
    rnet_u32 chat_sequence;
    rnet_u64 seen,ping;
    rnet_u32 ping_id;
    int rtt,samples[RTT_SAMPLES];unsigned sampled;
    RNetSecure key;
} MemberLink;
typedef struct RetiredLink {
    rnet_u32 id;struct sockaddr_in address;int reason;rnet_u64 replied;
    RNetSecure key;
} RetiredLink;
/* Knows the address and maybe the password; holds no seat. */
typedef struct PendingEntry {
    rnet_u32 id;struct sockaddr_in address;rnet_u64 at;int refused;
    rnet_u8 hello[RNET_HELLO_BYTES],answer[RNET_ANSWER_BYTES];RNetSecure key;
} PendingEntry;
typedef struct WrongPassword {rnet_u32 ip;int count;rnet_u64 last;} WrongPassword;
typedef struct PunchTarget {struct sockaddr_in to;rnet_u64 until,next;} PunchTarget;
struct RNetLanRoomPeer {
    rnet_u8 secret[32];rnet_u32 cookie[4];int challenged,join_timeout,host_rtt;
    RNetHello hello_state;rnet_u8 hello[RNET_HELLO_BYTES];RNetSecure key; /* guest: the link to the host */
    PendingEntry pending[PENDING_MAX];int answers;
    WrongPassword wrong[16];PunchTarget punch[4];unsigned punch_at;unsigned short port;
    struct sockaddr_in stun;rnet_u8 stun_id[RNET_STUN_TRANSACTION_ID_SIZE];
    int stun_on,stun_tries;rnet_u64 stun_next;rnet_u32 public_ip;rnet_u16 public_port;
    rnet_socket socket;
    struct sockaddr_in host_address;
    int host,status,joined,max_supported,want_start;
    rnet_u32 id,sequence,pending_op,pending_a,pending_b,pending_revision;
    RetiredLink retired[16];unsigned retired_at;
    rnet_u64 opened,last_send,last_host,start_seen,start_sent;
    char game[RNET_LAN_LOBBY_GAME_MAX],version[RNET_LAN_LOBBY_VERSION_MAX];
    char password[RNET_LAN_LOBBY_PASSWORD_MAX],name[RNET_LAN_LOBBY_PLAYER_MAX];
    RNetLanRoom room;
    MemberLink links[RNET_LAN_ROOM_MAX];
    rnet_u32 chat_sequence,chat_seen;
    RNetLanChatLine chat[RNET_LAN_CHAT_QUEUE];int chat_head,chat_count;
};
static void put32(rnet_u8* p,rnet_u32 v){unsigned i;for(i=0;i<4;++i)p[i]=(rnet_u8)(v>>(8*i));}
static rnet_u32 get32(const rnet_u8* p){return p[0]|(rnet_u32)p[1]<<8|(rnet_u32)p[2]<<16|(rnet_u32)p[3]<<24;}
static void number(Buffer* b,rnet_u32 v) {
    if(!b->valid || b->at+4>b->end){b->valid=0;return;}put32(b->bytes+b->at,v);b->at+=4;
}
static rnet_u32 read_number(Buffer* b) {
    rnet_u32 v;if(!b->valid || b->at+4>b->end){b->valid=0;return 0;}
    v=get32(b->bytes+b->at);b->at+=4;return v;
}
static int copy_string(char* out,size_t cap,const char* in) {
    const char* end;size_t i,n;if(!out || !cap || !in)return 0;
    end=(const char*)memchr(in,0,cap);if(!end)return 0;n=(size_t)(end-in);
    for(i=0;i<n;++i)if((unsigned char)in[i]<32 || in[i]==127)return 0;
    memmove(out,in,n+1);memset(out+n+1,0,cap-n-1);return 1;
}
static void string(Buffer* b,const char* in,size_t cap) {
    const char* end=(const char*)memchr(in,0,cap);size_t n;
    if(!end){b->valid=0;return;}n=(size_t)(end-in);number(b,(rnet_u32)n);
    if(!b->valid || b->at+n>b->end){b->valid=0;return;}
    memcpy(b->bytes+b->at,in,n);b->at+=n;
}
static void read_string(Buffer* b,char* out,size_t cap) {
    rnet_u32 n=read_number(b);unsigned i;
    if(!b->valid || n>=cap || n>b->end-b->at){b->valid=0;return;}
    for(i=0;i<n;++i)if(b->bytes[b->at+i]<32 || b->bytes[b->at+i]==127){b->valid=0;return;}
    memcpy(out,b->bytes+b->at,n);out[n]=0;b->at+=n;
}
static rnet_u32 occupied(const RNetLanRoom* r) {
    rnet_u32 bits=0;int i;for(i=0;i<r->max_slots;++i)if(r->member[i].id)bits|=1u<<i;return bits;
}
static int member_count(const RNetLanRoom* r) {
    int i,n=0;for(i=0;i<r->max_slots;++i)n+=r->member[i].id!=0;return n;
}
static int slot_of(const RNetLanRoomPeer* p,rnet_u32 id) {
    int i;for(i=0;i<p->room.max_slots;++i)if(p->room.member[i].id==id)return i;return -1;
}
static int valid_room(const RNetLanRoom* r) {
    int i,j;
    if(r->max_slots<2 || r->max_slots>4 || r->host_slot<0 || r->host_slot>=r->max_slots
       || !r->member[r->host_slot].id || !r->epoch || !r->revision || !r->configuration || r->configuration>r->revision
       || r->ready_mask&~occupied(r) || r->input_delay<2 || r->input_delay>20
       || r->rollback<0 || r->rollback>1 || r->input_prediction<2 || r->input_prediction>16
       || r->session_variant<0 || r->session_variant>255 || r->starting<0 || r->starting>1 || (r->starting && !r->session_id))return 0;
    for(i=0;i<4;++i) {
        if((i>=r->max_slots && r->member[i].id) || (r->member[i].id && !r->member[i].name[0]))return 0;
        if(r->member[i].id)for(j=i+1;j<4;++j)if(r->member[i].id==r->member[j].id)return 0;
    }
    return r->game[0] && r->game_version[0] && r->endpoint[0];
}
static void clean_room(RNetLanRoom* r) {
    int i;
    rnet_text_clean_name(r->name,sizeof(r->name),r->name,"Sala");
    for(i=0;i<4;++i)if(r->member[i].id)
        rnet_text_clean_name(r->member[i].name,sizeof(r->member[i].name),r->member[i].name,"Jogador");
        else memset(r->member[i].name,0,sizeof(r->member[i].name));
}
static void write_room(Buffer* b,const RNetLanRoom* r) {
    int i;
#define STR(field) string(b,r->field,sizeof(r->field))
    STR(name);STR(game);STR(game_version);STR(endpoint);STR(mod_set);
#undef STR
    number(b,r->max_slots);number(b,r->host_slot);number(b,r->ready_mask);number(b,r->configuration);number(b,r->session_id);
    number(b,r->input_delay);number(b,r->rollback);number(b,r->input_prediction);number(b,r->session_variant);number(b,r->starting);
    for(i=0;i<4;++i){number(b,r->member[i].id);string(b,r->member[i].name,sizeof(r->member[i].name));}
}
static void read_room(Buffer* b,RNetLanRoom* r) {
    int i;
#define STR(field) read_string(b,r->field,sizeof(r->field))
    STR(name);STR(game);STR(game_version);STR(endpoint);STR(mod_set);
#undef STR
    r->max_slots=(int)read_number(b);r->host_slot=(int)read_number(b);r->ready_mask=read_number(b);r->configuration=read_number(b);r->session_id=read_number(b);
    r->input_delay=(int)read_number(b);r->rollback=(int)read_number(b);r->input_prediction=(int)read_number(b);
    r->session_variant=(int)read_number(b);r->starting=(int)read_number(b);
    for(i=0;i<4;++i){r->member[i].id=read_number(b);read_string(b,r->member[i].name,sizeof(r->member[i].name));}
}
static void packet(Buffer* b,rnet_u32 op,rnet_u32 epoch,rnet_u32 id,rnet_u32 sequence,rnet_u32 revision,int status) {
    memset(b,0,sizeof(*b));b->valid=1;b->end=PKT_MAX;b->at=8;memcpy(b->bytes,magic,8);
    number(b,op);number(b,epoch);number(b,id);number(b,sequence);number(b,revision);number(b,(rnet_u32)status);number(b,0);
}
static int send_packet(RNetLanRoomPeer* p,const struct sockaddr_in* address,Buffer* b) {
    if(!b->valid)return RNET_LAN_ROOM_ARGUMENT;
    put32(b->bytes+32,rnet_proto_checksum(b->bytes,b->at));
    return rnet_os_sendto(p->socket,b->bytes,b->at,address)<0?RNET_LAN_ROOM_IO:0;
}
static int send_sealed(RNetLanRoomPeer* p,RNetSecure* key,rnet_u32 id,const struct sockaddr_in* address,const Buffer* b) {
    rnet_u8 w[WIRE_MAX];int n;if(!b->valid)return RNET_LAN_ROOM_ARGUMENT;
    memcpy(w,sealed_magic,8);put32(w+8,id);
    n=rnet_secure_seal(key,w,SEAL_HEAD,b->bytes+8,b->at-8,w+SEAL_HEAD,sizeof(w)-SEAL_HEAD);
    return n<0 || rnet_os_sendto(p->socket,w,(size_t)n+SEAL_HEAD,address)<0?RNET_LAN_ROOM_IO:0;
}
/* Refusal of somebody who has no key yet, or whose key did not match. */
static void send_nak(RNetLanRoomPeer* p,const struct sockaddr_in* address,rnet_u32 id,int status) {
    Buffer b;packet(&b,NAK,p->room.epoch,id,p->sequence,p->room.revision,status);send_packet(p,address,&b);
}
static void send_simple(RNetLanRoomPeer* p,RNetSecure* key,const struct sockaddr_in* address,int op,rnet_u32 id,int status) {
    Buffer b;packet(&b,op,p->room.epoch,id,p->sequence,p->room.revision,status);send_sealed(p,key,id,address,&b);
}
static void send_state(RNetLanRoomPeer* p,int slot,int status) {
    Buffer b;MemberLink* link=&p->links[slot];
    packet(&b,p->room.starting?START:ROOM,p->room.epoch,link->id,link->sequence,p->room.revision,status);
    write_room(&b,&p->room);send_sealed(p,&link->key,link->id,&link->address,&b);
}
static void changed(RNetLanRoomPeer* p) {
    if(p->room.revision==UINT_MAX){p->status=RNET_LAN_ROOM_CLOSED;return;}
    ++p->room.revision;p->last_send=0;p->want_start=0;
}
static void configuration_changed(RNetLanRoomPeer* p) {
    changed(p);p->room.configuration=p->room.revision;p->room.ready_mask=0;
}
static int same_address(const struct sockaddr_in* a,const struct sockaddr_in* b) {
    return a->sin_addr.s_addr==b->sin_addr.s_addr && a->sin_port==b->sin_port;
}
static int resolve(const char* text,struct sockaddr_in* address) {
    char host[128];rnet_u16 port;
    return rnet_os_parse_hostport(text,host,sizeof(host),&port)==0
        && rnet_os_resolve_sockaddr(host,port,address)==0;
}
static int unicast(const struct sockaddr_in* a) {
    const rnet_u32 ip=ntohl(a->sin_addr.s_addr);
    return a->sin_port && (ip>>24)!=0 && (ip>>28)<14;
}
static unsigned short bound_port(rnet_socket s) {
    struct sockaddr_in a;
#ifdef _WIN32
    int n=(int)sizeof(a);
#else
    socklen_t n=sizeof(a);
#endif
    memset(&a,0,sizeof(a));return getsockname(s,(struct sockaddr*)&a,&n)?0:ntohs(a.sin_port);
}
static int allocate(RNetLanRoomPeer** out,const char* bind) {
    RNetLanRoomPeer* p;struct sockaddr_in address;
    rnet_os_startup();
    if(!rnet_link_key_available())return RNET_LAN_ROOM_CRYPTO; /* never a room without encryption */
    if(!out || *out || !bind || !resolve(bind,&address))return RNET_LAN_ROOM_ARGUMENT;
    p=(RNetLanRoomPeer*)calloc(1,sizeof(*p));if(!p)return RNET_LAN_ROOM_IO;
    p->socket=rnet_os_socket_create_dgram();p->opened=p->last_host=rnet_os_monotonic_ms();
    if(!rnet_os_socket_valid(p->socket) || rnet_os_bind(p->socket,&address)
       || rnet_os_set_nonblocking(p->socket) || rnet_os_random_bytes(&p->id,sizeof(p->id)) || !p->id
       || rnet_os_random_bytes(p->secret,sizeof(p->secret)) || !(p->port=bound_port(p->socket))) {
        rnet_os_socket_destroy(&p->socket);free(p);return RNET_LAN_ROOM_IO;
    }
    (void)rnet_os_setsockopt_recvbuf(p->socket,256*1024);p->join_timeout=TIMEOUT_MS;p->host_rtt=-1;
    p->status=RNET_LAN_ROOM_PENDING;*out=p;return 0;
}
int rnet_lan_room_host_open(RNetLanRoomPeer** out,const char* bind,const RNetLanRoom* config,const char* password) {
    RNetLanRoomPeer* p;int status,i;
    if(!config || config->max_slots<2 || config->max_slots>4 || config->host_slot<0
       || config->host_slot>=config->max_slots)return RNET_LAN_ROOM_ARGUMENT;
    status=allocate(out,bind);if(status)return status;p=*out;p->host=1;p->room=*config;
    memset(p->room.member,0,sizeof(p->room.member));
    if(!copy_string(p->password,sizeof(p->password),password?password:"")
       || !copy_string(p->room.member[config->host_slot].name,sizeof(p->name),config->member[config->host_slot].name))goto bad;
    p->room.member[config->host_slot].id=p->id;clean_room(&p->room);
    p->room.epoch=p->id;p->room.revision=p->room.configuration=1;
    p->room.ready_mask=p->room.session_id=0;p->room.starting=0;
    if(!valid_room(&p->room))goto bad;
    {Buffer b;packet(&b,ROOM,p->id,p->id,0,1,0);write_room(&b,&p->room);if(!b.valid)goto bad;}
    for(i=0;i<4;++i)p->links[i].rtt=-1;
    p->joined=1;p->status=0;return 0;
bad:
    rnet_lan_room_close(out);return RNET_LAN_ROOM_ARGUMENT;
}
/* What both ends must agree on besides the password. */
enum { CONTEXT_MAX=16+RNET_LAN_LOBBY_GAME_MAX+RNET_LAN_LOBBY_VERSION_MAX+4 };
static size_t context(rnet_u8 out[CONTEXT_MAX],const char* game,const char* version,rnet_u32 id) {
    size_t n=16,k;memset(out,0,CONTEXT_MAX);memcpy(out,"RNETLR4 entry 3",15);
    k=strlen(game)+1;memcpy(out+n,game,k);n+=k;k=strlen(version)+1;memcpy(out+n,version,k);n+=k;
    put32(out+n,id);return n+4;
}
int rnet_lan_room_guest_open(RNetLanRoomPeer** out,const char* bind,const char* host,const char* game,
                             const char* version,const char* password,const char* name,int slots) {
    RNetLanRoomPeer* p;int status;if(slots<2 || slots>4)return RNET_LAN_ROOM_ARGUMENT;
    status=allocate(out,bind);if(status)return status;p=*out;p->max_supported=slots;
    if(!resolve(host,&p->host_address) || !copy_string(p->game,sizeof(p->game),game)
       || !copy_string(p->version,sizeof(p->version),version) || !copy_string(p->password,sizeof(p->password),password?password:"")
       || !copy_string(p->name,sizeof(p->name),name) || !p->game[0] || !p->version[0] || !p->name[0] || !unicast(&p->host_address)) {
        rnet_lan_room_close(out);return RNET_LAN_ROOM_ARGUMENT;
    }
    {rnet_u8 about[CONTEXT_MAX];
    if(rnet_secure_hello(&p->hello_state,p->hello,p->password,about,context(about,p->game,p->version,p->id))) {
        rnet_lan_room_close(out);return RNET_LAN_ROOM_CRYPTO;
    }}
    return 0;
}
static void remove_member(RNetLanRoomPeer* p,int slot,int reason) {
    RetiredLink* retired=&p->retired[p->retired_at++%16];
    retired->id=p->links[slot].id;retired->address=p->links[slot].address;
    retired->reason=reason;retired->replied=rnet_os_monotonic_ms();
    send_simple(p,&p->links[slot].key,&p->links[slot].address,CLOSE,p->links[slot].id,reason);
    retired->key=p->links[slot].key;
    memset(&p->links[slot],0,sizeof(p->links[slot]));p->links[slot].rtt=-1;
    memset(&p->room.member[slot],0,sizeof(p->room.member[slot]));p->room.ready_mask&=~(1u<<slot);
    p->room.starting=0;p->room.session_id=0;configuration_changed(p);
}
static int move_member(RNetLanRoomPeer* p,int from,int to) {
    if(p->room.starting)return RNET_LAN_ROOM_STARTED;
    if(from<0 || from>=p->room.max_slots || to<0 || to>=p->room.max_slots || !p->room.member[from].id)return RNET_LAN_ROOM_ARGUMENT;
    if(from==to)return 0;
    if(p->room.member[to].id)return RNET_LAN_ROOM_OCCUPIED;
    p->room.member[to]=p->room.member[from];memset(&p->room.member[from],0,sizeof(p->room.member[from]));
    p->links[to]=p->links[from];memset(&p->links[from],0,sizeof(p->links[from]));p->links[from].rtt=-1;
    if(p->room.host_slot==from)p->room.host_slot=to;
    configuration_changed(p);return 0;
}
static void queue_chat(RNetLanRoomPeer* p,rnet_u32 sender,const char* name,const char* text) {
    int index;RNetLanChatLine* line;
    if(p->chat_count<RNET_LAN_CHAT_QUEUE){index=(p->chat_head+p->chat_count)%RNET_LAN_CHAT_QUEUE;++p->chat_count;}
    else {index=p->chat_head;p->chat_head=(p->chat_head+1)%RNET_LAN_CHAT_QUEUE;}
    line=&p->chat[index];memset(line,0,sizeof(*line));
    snprintf(line->player_id,sizeof(line->player_id),"lan:%08x",(unsigned)sender);
    snprintf(line->from,sizeof(line->from),"%s",name);snprintf(line->text,sizeof(line->text),"%s",text);
}
static int broadcast_chat(RNetLanRoomPeer* p,int sender,const char* text) {
    int i;const RNetLanRoomMember* member=&p->room.member[sender];
    if(p->chat_sequence==UINT_MAX)return RNET_LAN_ROOM_ARGUMENT;
    ++p->chat_sequence;queue_chat(p,member->id,member->name,text);
    for(i=0;i<p->room.max_slots;++i)if(p->links[i].id) {
        Buffer b;packet(&b,CHAT_ECHO,p->room.epoch,p->links[i].id,p->chat_sequence,p->room.revision,0);
        number(&b,member->id);string(&b,member->name,sizeof(member->name));string(&b,text,RNET_LAN_CHAT_TEXT_LEN);
        send_sealed(p,&p->links[i].key,p->links[i].id,&p->links[i].address,&b);
    }
    return 0;
}
/* What this address must send back before it can hold a seat. Derived, never
 * stored: a flood of forged addresses costs the host nothing to forget. */
static void cookie_for(const RNetLanRoomPeer* p,const struct sockaddr_in* source,rnet_u32 id,rnet_u64 window,rnet_u32 out[4]) {
    rnet_u8 text[56],digest[32];int i;
    memcpy(text,p->secret,32);put32(text+32,(rnet_u32)source->sin_addr.s_addr);put32(text+36,source->sin_port);
    put32(text+40,id);put32(text+44,p->room.epoch);put32(text+48,(rnet_u32)window);put32(text+52,(rnet_u32)(window>>32));
    rnet_sha256_compute(text,sizeof(text),digest);for(i=0;i<4;++i)out[i]=get32(digest+4*i);
}
static rnet_u32 differ(const rnet_u32* a,const rnet_u32* b,int n) {
    rnet_u32 d=0;int i;for(i=0;i<n;++i)d|=a[i]^b[i];return d;
}
static WrongPassword* wrong_from(RNetLanRoomPeer* p,rnet_u32 ip,int make) {
    WrongPassword* oldest=&p->wrong[0];int i;
    for(i=0;i<16;++i) {
        if(p->wrong[i].count && p->wrong[i].ip==ip)return &p->wrong[i];
        if(p->wrong[i].last<oldest->last)oldest=&p->wrong[i];
    }
    if(!make)return NULL;
    oldest->ip=ip;oldest->count=0;oldest->last=0;return oldest;
}
static PendingEntry* pending_of(RNetLanRoomPeer* p,rnet_u32 id,const struct sockaddr_in* source) {
    int i;for(i=0;i<PENDING_MAX;++i)if(p->pending[i].id==id && same_address(source,&p->pending[i].address))return &p->pending[i];
    return NULL;
}
static PendingEntry* pending_new(RNetLanRoomPeer* p,rnet_u32 ip,rnet_u64 now) {
    PendingEntry *oldest=NULL,*own=NULL,*it;int i,same=0;
    for(i=0;i<PENDING_MAX;++i) {
        it=&p->pending[i];if(it->id && now-it->at>=PENDING_MS)rnet_secure_wipe(it,sizeof(*it));
        if(!oldest || it->at<oldest->at)oldest=it;
        if(it->id && it->address.sin_addr.s_addr==ip){++same;if(!own || it->at<own->at)own=it;}
    }
    it=same>=PENDING_PER_IP?own:oldest;rnet_secure_wipe(it,sizeof(*it));return it;
}
static WrongPassword* blocked_ip(RNetLanRoomPeer* p,rnet_u32 ip,rnet_u64 now) {
    WrongPassword* wrong=wrong_from(p,ip,0);
    if(wrong && now-wrong->last>=WRONG_BLOCK_MS){memset(wrong,0,sizeof(*wrong));return NULL;}
    return wrong && wrong->count>=WRONG_MAX?wrong:NULL;
}
/* "build+variant": 0 the same, RNET_LAN_ROOM_VARIANT the same build with
 * another variant, RNET_LAN_ROOM_IDENTITY another build. */
int rnet_lan_room_compare_version(const char* a,const char* b) {
    const char *x=strrchr(a,'+'),*y=strrchr(b,'+');
    if(!strcmp(a,b))return 0;
    return x && y && x-a==y-b && !memcmp(a,b,(size_t)(x-a))?RNET_LAN_ROOM_VARIANT:RNET_LAN_ROOM_IDENTITY;
}
/* In the clear, from anybody: the first half of an entry. */
static void handle_join(RNetLanRoomPeer* p,Buffer* b,const struct sockaddr_in* source,rnet_u32 id) {
    char game[64],version[32];rnet_u32 cookie[4],expect[4];Buffer reply;PendingEntry* entry;RNetLinkKey key;
    const rnet_u64 now=rnet_os_monotonic_ms(),window=now/COOKIE_MS;int i,status=0;
    rnet_u8 hello[RNET_HELLO_BYTES],about[CONTEXT_MAX];
    read_string(b,game,sizeof(game));read_string(b,version,sizeof(version));for(i=0;i<4;++i)cookie[i]=read_number(b);
    if(!b->valid || b->end-b->at!=RNET_HELLO_BYTES || !id)return;
    memcpy(hello,b->bytes+b->at,RNET_HELLO_BYTES);
    if(strcmp(game,p->room.game))status=RNET_LAN_ROOM_IDENTITY;
    else if((i=rnet_lan_room_compare_version(version,p->room.game_version))!=0)status=i;
    else if(p->room.starting)status=RNET_LAN_ROOM_STARTED;
    for(i=0;i<16;++i)if(p->retired[i].id==id)status=RNET_LAN_ROOM_STALE;
    if(status){send_nak(p,source,id,status);return;}
    cookie_for(p,source,id,window,expect);
    if(differ(cookie,expect,4)) {
        cookie_for(p,source,id,window-1,expect);
        if(differ(cookie,expect,4)) {
            packet(&reply,CHALLENGE,p->room.epoch,id,0,0,0);cookie_for(p,source,id,window,expect);
            for(i=0;i<4;++i)number(&reply,expect[i]);
            send_packet(p,source,&reply);return;
        }
    }
    /* From here on the sender really is at this address. */
    if(blocked_ip(p,source->sin_addr.s_addr,now)){send_nak(p,source,id,RNET_LAN_ROOM_BLOCKED);return;}
    if(slot_of(p,id)>=0){send_nak(p,source,id,RNET_LAN_ROOM_IDENTITY);return;}
    entry=pending_of(p,id,source);
    if(entry && memcmp(entry->hello,hello,sizeof(hello)))return; /* one key per entry */
    if(entry && entry->refused){send_nak(p,source,id,entry->refused);return;}
    if(!entry) {
        if(++p->answers>ANSWERS_PER_PUMP)return; /* asked again in 200 ms */
        entry=pending_new(p,source->sin_addr.s_addr,now);
        if(rnet_secure_answer(&key,entry->answer,hello,p->password,about,context(about,p->room.game,p->room.game_version,id))) {
            rnet_secure_wipe(entry,sizeof(*entry));send_nak(p,source,id,RNET_LAN_ROOM_CRYPTO);return;
        }
        rnet_secure_start(&entry->key,&key);rnet_link_key_wipe(&key,1);
        memcpy(entry->hello,hello,sizeof(hello));entry->id=id;entry->address=*source;entry->at=now;
    }
    packet(&reply,KEY,p->room.epoch,id,0,0,0);
    for(i=0;i<RNET_ANSWER_BYTES;i+=4)number(&reply,get32(entry->answer+i));
    send_packet(p,source,&reply);
}
/* Sealed with the key of an entry: whoever sent it knows the password. */
static void handle_enter(RNetLanRoomPeer* p,Buffer* b,PendingEntry* entry) {
    char name[RNET_LAN_LOBBY_PLAYER_MAX];int slot,supported,status=0;const rnet_u32 id=entry->id;MemberLink* link;
    read_string(b,name,sizeof(name));supported=(int)read_number(b);
    if(!b->valid || b->at!=b->end || !name[0])return;
    if(supported<p->room.max_slots || supported>4)status=RNET_LAN_ROOM_IDENTITY;
    else if(p->room.starting)status=RNET_LAN_ROOM_STARTED;
    for(slot=0;slot<p->room.max_slots;++slot)
        if(p->links[slot].id && same_address(&entry->address,&p->links[slot].address))status=RNET_LAN_ROOM_IDENTITY;
    for(slot=0;slot<p->room.max_slots && p->room.member[slot].id;++slot){}
    if(!status && slot==p->room.max_slots)status=RNET_LAN_ROOM_FULL;
    if(status){send_nak(p,&entry->address,id,status);return;}
    p->room.member[slot].id=id;rnet_text_clean_name(p->room.member[slot].name,sizeof(p->room.member[slot].name),name,"Jogador");
    link=&p->links[slot];memset(link,0,sizeof(*link));
    link->id=id;link->address=entry->address;link->key=entry->key;link->seen=rnet_os_monotonic_ms();link->rtt=-1;
    rnet_secure_wipe(entry,sizeof(*entry));configuration_changed(p);send_state(p,slot,0);
}
static int unseal(RNetSecure* key,const rnet_u8* w,size_t n,Buffer* b) {
    int len;if(n<SEAL_HEAD+RNET_SECURE_OVERHEAD+HEADER-8)return 0;
    len=rnet_secure_open(key,w,SEAL_HEAD,w+SEAL_HEAD,n-SEAL_HEAD,b->bytes+8,PKT_MAX-8);
    if(len<HEADER-8)return 0;
    b->at=8;b->end=(size_t)len+8;b->valid=1;return 1;
}
/* The keys of whoever holds this id at this address, or nothing. A packet that
 * claims an entry and does not open is a wrong password: one guess, one count. */
static int open_host(RNetLanRoomPeer* p,const rnet_u8* w,size_t n,const struct sockaddr_in* source,Buffer* b,PendingEntry** entered) {
    const rnet_u32 id=get32(w+8);const rnet_u64 now=rnet_os_monotonic_ms();PendingEntry* entry;WrongPassword* wrong;
    int i,slot=id?slot_of(p,id):-1;*entered=NULL;if(!id)return 0;
    if(slot>=0)return slot!=p->room.host_slot && same_address(source,&p->links[slot].address) && unseal(&p->links[slot].key,w,n,b);
    entry=pending_of(p,id,source);
    if(entry) {
        if(entry->refused){send_nak(p,source,id,entry->refused);return 0;}
        if(blocked_ip(p,source->sin_addr.s_addr,now))entry->refused=RNET_LAN_ROOM_BLOCKED;
        else if(unseal(&entry->key,w,n,b)){*entered=entry;return 1;}
        else {
            wrong=wrong_from(p,source->sin_addr.s_addr,1);++wrong->count;wrong->last=now;
            entry->refused=RNET_LAN_ROOM_PASSWORD;
        }
        rnet_secure_wipe(&entry->key,sizeof(entry->key));entry->at=now;
        send_nak(p,source,id,entry->refused);return 0;
    }
    /* CLOSE may be lost. A removed owner still repeats its ACK/request;
     * answer that exact identity + source + key with the terminal reason.
     * Never re-seat it, and never use a display name as an ownership key. */
    for(i=0;i<16;++i) {
        RetiredLink* retired=&p->retired[i];
        if(retired->id==id && same_address(source,&retired->address) && unseal(&retired->key,w,n,b)
           && now-retired->replied>=RETRY_MS) {
            send_simple(p,&retired->key,source,CLOSE,id,retired->reason);retired->replied=now;
        }
    }
    return 0;
}
static void handle_host(RNetLanRoomPeer* p,Buffer* b,const struct sockaddr_in* source,int type,
                        rnet_u32 epoch,rnet_u32 id,rnet_u32 sequence,rnet_u32 revision) {
    int slot=slot_of(p,id),status=0;const rnet_u64 now=rnet_os_monotonic_ms();
    if(type==ENTER && slot>=0 && slot!=p->room.host_slot){send_state(p,slot,0);return;} /* its ROOM was lost */
    if(epoch!=p->room.epoch || slot<0 || slot==p->room.host_slot
       || !same_address(source,&p->links[slot].address))return;
    p->links[slot].seen=now;
    if(type==ACK || type==START_ACK) {
        if(b->at!=b->end)return;
        if(revision==p->room.revision) {
            p->links[slot].room_ack=revision;
            if(type==START_ACK && p->room.starting)p->links[slot].start_ack=revision;
        }
    } else if(type==LEAVE) {
        if(b->at==b->end)remove_member(p,slot,RNET_LAN_ROOM_CLOSED);
    } else if(type==OP) {
        rnet_u32 op=read_number(b),a=read_number(b),c=read_number(b);
        if(!b->valid || b->at!=b->end || !sequence)return;
        if(sequence<=p->links[slot].sequence){send_state(p,slot,0);return;}
        p->links[slot].sequence=sequence;
        if(p->room.starting)status=RNET_LAN_ROOM_STARTED;
        else if(op==READY && a<=1 && c==p->room.configuration) {
            const rnet_u32 old=p->room.ready_mask;
            if(a)p->room.ready_mask|=1u<<slot;else p->room.ready_mask&=~(1u<<slot);
            if(old!=p->room.ready_mask)changed(p);
        } else if(revision!=p->room.revision || (op==READY && c!=p->room.configuration))status=RNET_LAN_ROOM_STALE;
        else if(op==MOVE && a==(rnet_u32)slot && c<4)status=move_member(p,slot,(int)c);
        else status=RNET_LAN_ROOM_ARGUMENT;
        slot=slot_of(p,id);if(slot>=0)send_state(p,slot,status);
    } else if(type==CHAT_REQUEST) {
        char text[RNET_LAN_CHAT_TEXT_LEN];read_string(b,text,sizeof(text));
        if(!b->valid || b->at!=b->end || !sequence || sequence<=p->links[slot].chat_sequence)return;
        rnet_text_clean(text,sizeof(text),text);if(!text[0])return;
        p->links[slot].chat_sequence=sequence;broadcast_chat(p,slot,text);
    } else if(type==PONG && b->at==b->end && p->links[slot].ping && sequence==p->links[slot].ping_id) {
        /* Both ends answer once per screen frame, which only ever adds: the
         * smallest of the last few round trips is the network's. */
        MemberLink* link=&p->links[slot];rnet_u64 age=now-link->ping;unsigned n;
        link->samples[link->sampled++%RTT_SAMPLES]=(int)(age>60000?60000:age);link->ping=0;
        n=link->sampled<RTT_SAMPLES?link->sampled:RTT_SAMPLES;link->rtt=link->samples[0];
        while(n-->1)if(link->samples[n]<link->rtt)link->rtt=link->samples[n];
    }
}
static void handle_guest(RNetLanRoomPeer* p,Buffer* b,const struct sockaddr_in* source,int sealed,int type,
                         rnet_u32 epoch,rnet_u32 id,rnet_u32 sequence,rnet_u32 revision,int status) {
    RNetLanRoom next;int local;
    if(id!=p->id || !same_address(source,&p->host_address))return;
    if(!sealed) {
        /* Before there is a key only the exchange itself and a refusal are
         * read. A host that tries to go on without encryption is refused. */
        if(p->joined)return;
        if(type==NAK){p->status=status<0?status:RNET_LAN_ROOM_IDENTITY;return;}
        if(p->key.on || type==PUNCH)return;
        if(type!=CHALLENGE && type!=KEY){p->status=RNET_LAN_ROOM_CRYPTO;return;}
    }
    if(type==KEY && !sealed && p->challenged) {
        rnet_u8 answer[RNET_ANSWER_BYTES];RNetLinkKey key;int i;
        if(b->end-b->at!=RNET_ANSWER_BYTES)return;
        for(i=0;i<RNET_ANSWER_BYTES;++i)answer[i]=b->bytes[b->at+(size_t)i];
        if(rnet_secure_finish(&key,&p->hello_state,answer)){p->status=RNET_LAN_ROOM_CRYPTO;return;}
        rnet_secure_start(&p->key,&key);rnet_link_key_wipe(&key,1);p->last_send=0;return;
    }
    if(type==CHALLENGE && !sealed) {
        rnet_u32 cookie[4];int i;for(i=0;i<4;++i)cookie[i]=read_number(b);
        if(!b->valid || b->at!=b->end)return;
        if(!p->challenged || differ(cookie,p->cookie,4))p->last_send=0; /* answer at once */
        memcpy(p->cookie,cookie,sizeof(cookie));p->challenged=1;return;
    }
    if(p->joined && epoch!=p->room.epoch)return;
    if(type==CLOSE && p->joined){p->status=status<0?status:RNET_LAN_ROOM_CLOSED;return;}
    if(type==PING && p->joined) {
        Buffer reply;packet(&reply,PONG,p->room.epoch,p->id,sequence,p->room.revision,0);send_sealed(p,&p->key,p->id,&p->host_address,&reply);
        p->host_rtt=status>0 && status<=60001?status-1:-1;return;
    }
    if(type==CHAT_ECHO && p->joined) {
        rnet_u32 sender=read_number(b);char name[RNET_LAN_LOBBY_PLAYER_MAX],text[RNET_LAN_CHAT_TEXT_LEN];
        read_string(b,name,sizeof(name));read_string(b,text,sizeof(text));
        if(!b->valid || b->at!=b->end || !sender || sequence<=p->chat_seen)return;
        rnet_text_clean_name(name,sizeof(name),name,"Jogador");rnet_text_clean(text,sizeof(text),text);if(!text[0])return;
        p->chat_seen=sequence;queue_chat(p,sender,name,text);return;
    }
    if(type!=ROOM && type!=START)return;
    memset(&next,0,sizeof(next));next.epoch=epoch;next.revision=revision;read_room(b,&next);if(b->valid)clean_room(&next);
    if(!b->valid || b->at!=b->end || !valid_room(&next) || next.max_slots>p->max_supported
       || strcmp(next.game,p->game) || strcmp(next.game_version,p->version))return;
    if(p->joined && revision<p->room.revision)return;
    if(p->joined && revision==p->room.revision && memcmp(&next,&p->room,sizeof(next))) {
        p->status=RNET_LAN_ROOM_IDENTITY;return;
    }
    local=-1;{int i;for(i=0;i<next.max_slots;++i)if(next.member[i].id==p->id)local=i;}
    if(local<0){p->status=RNET_LAN_ROOM_KICKED;return;}
    if(type==START && next.starting && (!p->room.starting || p->room.session_id!=next.session_id))p->start_seen=rnet_os_monotonic_ms();
    if(!next.starting)p->start_seen=0;
    p->room=next;p->joined=1;p->status=0;p->last_host=rnet_os_monotonic_ms();
    if(sequence>=p->sequence)p->pending_op=0;
    /* A stale request is acknowledged without mutation. The caller sees the
     * new authoritative roster and may submit its desired operation again. */
    (void)status;
    if(type==START && next.starting) {
        if(!p->start_seen)p->start_seen=p->last_host;
        send_simple(p,&p->key,&p->host_address,START_ACK,p->id,0);
    } else send_simple(p,&p->key,&p->host_address,ACK,p->id,0);
}
static void send_guest(RNetLanRoomPeer* p) {
    Buffer b;
    if(!p->joined && !p->key.on) {
        int i;packet(&b,JOIN,0,p->id,0,0,0);string(&b,p->game,sizeof(p->game));string(&b,p->version,sizeof(p->version));
        for(i=0;i<4;++i)number(&b,p->cookie[i]);
        for(i=0;i<RNET_HELLO_BYTES;i+=4)number(&b,get32(p->hello+i));
        send_packet(p,&p->host_address,&b);return;
    } else if(!p->joined) {
        packet(&b,ENTER,0,p->id,0,0,0);string(&b,p->name,sizeof(p->name));number(&b,p->max_supported);
    } else if(p->pending_op) {
        packet(&b,OP,p->room.epoch,p->id,p->sequence,p->pending_revision,0);
        number(&b,p->pending_op);number(&b,p->pending_a);number(&b,p->pending_b);
    } else packet(&b,p->room.starting?START_ACK:ACK,p->room.epoch,p->id,p->sequence,p->room.revision,0);
    send_sealed(p,&p->key,p->id,&p->host_address,&b);
}
/* A packet that may come from anyone: not a seat's, not our host's. */
static int stranger(const RNetLanRoomPeer* p,const struct sockaddr_in* source) {
    int i;if(!p->host)return !same_address(source,&p->host_address);
    for(i=0;i<p->room.max_slots;++i)if(p->links[i].id && same_address(source,&p->links[i].address))return 0;
    return 1;
}
static void outside(RNetLanRoomPeer* p,rnet_u64 now) {
    int i;
    if(p->stun_on && now>=p->stun_next && (p->public_ip || p->stun_tries<STUN_TRIES)) {
        rnet_u8 ask[20]={0,1,0,0,0x21,0x12,0xA4,0x42};memcpy(ask+8,p->stun_id,12);
        (void)rnet_os_sendto(p->socket,ask,sizeof(ask),&p->stun);++p->stun_tries;
        p->stun_next=now+(p->public_ip?STUN_KEEP_MS:STUN_RETRY_MS);
    }
    for(i=0;i<4;++i)if(p->punch[i].until>now && now>=p->punch[i].next) {
        Buffer b;packet(&b,PUNCH,0,0,0,0,0);send_packet(p,&p->punch[i].to,&b);p->punch[i].next=now+PUNCH_EVERY_MS;
    }
}
int rnet_lan_room_pump(RNetLanRoomPeer* p) {
    rnet_u64 now,began;int i,blocked,n,strangers=0;
    if(!p)return RNET_LAN_ROOM_ARGUMENT;
    if(p->status<0)return p->status;
    now=began=rnet_os_monotonic_ms();p->answers=0;
    for(i=0;i<PACKETS_PER_PUMP;++i) {
        Buffer b;rnet_u8 w[WIRE_MAX];PendingEntry* entered=NULL;int sealed;struct sockaddr_in source;rnet_u32 type,epoch,id,sequence,revision,checksum;int status;
        n=rnet_os_recvfrom(p->socket,w,sizeof(w),&source,&blocked);if(n<0)break;
        if((i&63)==63 && rnet_os_monotonic_ms()-began>=PUMP_BUDGET_MS)break;
        if(p->stun_on && same_address(&source,&p->stun)) {
            rnet_u32 ip;rnet_u16 port;
            if(!rnet_stun_parse_binding_response_ex(w,(size_t)n,p->stun_id,&ip,&port) && port){p->public_ip=ip;p->public_port=port;}
            continue;
        }
        /* The room browser's ping (rnet_lan_probe_rtt): same packet back, same size. */
        if(p->host && n>13 && n<40 && !memcmp(w,"RNETDJ1\nPING\n",13)) {
            if(++strangers<=STRANGERS_PER_PUMP){w[9]='O';(void)rnet_os_sendto(p->socket,w,(size_t)n,&source);}
            continue;
        }
        if(n<HEADER || n>=(p->host?GUEST_PKT_MAX:WIRE_MAX) || memcmp(w,magic,7))continue;
        if(stranger(p,&source) && (!p->host || ++strangers>STRANGERS_PER_PUMP))continue;
        sealed=w[7]==sealed_magic[7];
        if(sealed) {
            if(p->host?!open_host(p,w,(size_t)n,&source,&b,&entered)
                      :get32(w+8)!=p->id || !same_address(&source,&p->host_address) || !unseal(&p->key,w,(size_t)n,&b))continue;
        } else {
            if(n>PKT_MAX)continue;
            checksum=get32(w+32);put32(w+32,0);
            if(checksum!=rnet_proto_checksum(w,(size_t)n))continue;
            if(w[7]!=magic[7]) { /* the unencrypted versions of this protocol: refused, in words they know */
                if(p->host && get32(w+8)==JOIN) {
                    Buffer reply;packet(&reply,NAK,p->room.epoch,get32(w+16),0,0,RNET_LAN_ROOM_IDENTITY);
                    reply.bytes[7]=w[7];send_packet(p,&source,&reply);
                } else if(!p->host && !p->joined && get32(w+16)==p->id){p->status=RNET_LAN_ROOM_CRYPTO;return p->status;}
                continue;
            }
            memcpy(b.bytes,w,(size_t)n);b.at=8;b.end=(size_t)n;b.valid=1;
        }
        type=read_number(&b);epoch=read_number(&b);id=read_number(&b);
        sequence=read_number(&b);revision=read_number(&b);status=(int)read_number(&b);read_number(&b);
        if(sealed && id!=get32(w+8))continue;
        if(p->host && !sealed){if(type==JOIN)handle_join(p,&b,&source,id);}
        else if(entered){if(type==ENTER)handle_enter(p,&b,entered);}
        else if(p->host)handle_host(p,&b,&source,(int)type,epoch,id,sequence,revision);
        else handle_guest(p,&b,&source,sealed,(int)type,epoch,id,sequence,revision,status);
    }
    if(p->status<0)return p->status;
    /* Receive handlers stamp liveness while draining. Read the clock again:
     * subtracting their newer timestamp from the pre-drain unsigned time
     * would manufacture a timeout when the millisecond counter advances. */
    now=rnet_os_monotonic_ms();
    outside(p,now);
    if(!p->host && now-p->last_host>(rnet_u64)(p->joined?TIMEOUT_MS:p->join_timeout)){p->status=RNET_LAN_ROOM_TIMEOUT;return p->status;}
    if(p->host && !p->room.starting)for(i=0;i<p->room.max_slots;++i)
        if(p->links[i].id && now-p->links[i].seen>TIMEOUT_MS)remove_member(p,i,RNET_LAN_ROOM_TIMEOUT);
    if(p->host && p->want_start) {
        int acked=1;for(i=0;i<p->room.max_slots;++i)if(p->links[i].id && p->links[i].room_ack!=p->room.revision)acked=0;
        if(acked && rnet_lan_room_all_ready(p)) {
            rnet_u32 session=0;
            if(rnet_os_random_bytes(&session,sizeof(session)) || !session || session==p->room.session_id){p->status=RNET_LAN_ROOM_IO;return p->status;}
            p->room.session_id=session;changed(p);p->room.starting=1;p->start_sent=now;
        }
    }
    if(p->host && p->room.starting && now-p->start_sent>TIMEOUT_MS && !rnet_lan_room_launch_ready(p)) {
        p->status=RNET_LAN_ROOM_TIMEOUT;return p->status;
    }
    if(!p->last_send || now-p->last_send>=RETRY_MS) {
        if(p->host)for(i=0;i<p->room.max_slots;++i)if(p->links[i].id) {
            send_state(p,i,0);
            if(!p->links[i].ping || now-p->links[i].ping>2000) {
                Buffer b;packet(&b,PING,p->room.epoch,p->links[i].id,++p->links[i].ping_id,p->room.revision,p->links[i].rtt+1);
                p->links[i].ping=now;send_sealed(p,&p->links[i].key,p->links[i].id,&p->links[i].address,&b);
            }
        }
        if(!p->host)send_guest(p);
        p->last_send=now;
    }
    return p->joined?0:RNET_LAN_ROOM_PENDING;
}
void rnet_lan_room_close(RNetLanRoomPeer** out) {
    RNetLanRoomPeer* p;int i;if(!out || !*out)return;p=*out;
    if(!rnet_lan_room_launch_ready(p)) {
        if(p->host)for(i=0;i<p->room.max_slots;++i)if(p->links[i].id)send_simple(p,&p->links[i].key,&p->links[i].address,CLOSE,p->links[i].id,RNET_LAN_ROOM_CLOSED);
        if(!p->host && p->joined)send_simple(p,&p->key,&p->host_address,LEAVE,p->id,0);
    }
    rnet_os_socket_destroy(&p->socket);rnet_secure_wipe(p,sizeof(*p));free(p);*out=NULL;
}
const RNetLanRoom* rnet_lan_room_state(const RNetLanRoomPeer* p){return p?&p->room:NULL;}
int rnet_lan_room_local_slot(const RNetLanRoomPeer* p){return p&&p->joined?slot_of(p,p->id):-1;}
int rnet_lan_room_is_host(const RNetLanRoomPeer* p){return p&&p->host;}
int rnet_lan_room_all_ready(const RNetLanRoomPeer* p) {
    return p && p->joined && member_count(&p->room)>=2 && (p->room.ready_mask&occupied(&p->room))==occupied(&p->room);
}
static int request(RNetLanRoomPeer* p,rnet_u32 op,rnet_u32 a,rnet_u32 b) {
    if(!p || !p->joined || p->status<0)return RNET_LAN_ROOM_ARGUMENT;
    if(p->room.starting)return RNET_LAN_ROOM_STARTED;
    if(p->sequence==UINT_MAX)return RNET_LAN_ROOM_ARGUMENT;
    ++p->sequence;p->pending_op=op;p->pending_a=a;p->pending_b=b;p->pending_revision=p->room.revision;p->last_send=0;return 0;
}
int rnet_lan_room_set_ready(RNetLanRoomPeer* p,int ready) {
    int slot;if(!p || !p->joined || p->room.starting)return RNET_LAN_ROOM_ARGUMENT;
    slot=slot_of(p,p->id);
    if(p->host) {
        rnet_u32 previous=p->room.ready_mask;
        if(ready)p->room.ready_mask|=1u<<slot;else p->room.ready_mask&=~(1u<<slot);
        if(previous!=p->room.ready_mask)changed(p);
        return 0;
    }
    return request(p,READY,ready!=0,p->room.configuration);
}
int rnet_lan_room_move(RNetLanRoomPeer* p,int from,int to) {
    if(!p || !p->joined)return RNET_LAN_ROOM_ARGUMENT;
    if(p->host)return move_member(p,from,to);
    if(from!=slot_of(p,p->id) || to<0 || to>=p->room.max_slots)return RNET_LAN_ROOM_ARGUMENT;
    if(p->room.member[to].id)return RNET_LAN_ROOM_OCCUPIED;
    return request(p,MOVE,(rnet_u32)from,(rnet_u32)to);
}
int rnet_lan_room_kick(RNetLanRoomPeer* p,int slot) {
    if(!p || !p->host || slot<0 || slot>=p->room.max_slots || slot==p->room.host_slot || !p->links[slot].id || p->room.starting)return RNET_LAN_ROOM_ARGUMENT;
    remove_member(p,slot,RNET_LAN_ROOM_KICKED);return 0;
}
int rnet_lan_room_set_caps(RNetLanRoomPeer* p,int delay,int rollback,int prediction,int variant,const char* mods) {
    RNetLanRoom next;
    if(!p || !p->host || p->room.starting)return RNET_LAN_ROOM_ARGUMENT;
    next=p->room;next.input_delay=delay;next.rollback=rollback;next.input_prediction=prediction;next.session_variant=variant;
    if(!copy_string(next.mod_set,sizeof(next.mod_set),mods?mods:"") || !valid_room(&next))return RNET_LAN_ROOM_ARGUMENT;
    if(memcmp(&next,&p->room,sizeof(next))){p->room=next;configuration_changed(p);}return 0;
}
int rnet_lan_room_start(RNetLanRoomPeer* p) {
    if(!p || !p->host || p->room.starting || !rnet_lan_room_all_ready(p))return RNET_LAN_ROOM_NOT_READY;
    p->want_start=1;return 0;
}
int rnet_lan_room_launch_ready(const RNetLanRoomPeer* p) {
    int i;if(!p || !p->joined || p->status<0 || !p->room.starting)return 0;
    if(!p->host)return p->start_seen && rnet_os_monotonic_ms()-p->start_seen>=HANDOFF_MS;
    for(i=0;i<p->room.max_slots;++i)if(p->links[i].id && p->links[i].start_ack!=p->room.revision)return 0;
    return 1;
}
int rnet_lan_room_member_rtt(const RNetLanRoomPeer* p,int slot) {
    if(!p || slot<0 || slot>=p->room.max_slots)return -1;
    if(!p->host)return p->joined && slot==p->room.host_slot?p->host_rtt:-1;
    return p->links[slot].id?p->links[slot].rtt:-1;
}
int rnet_lan_room_send_chat(RNetLanRoomPeer* p,const char* text) {
    char copy[RNET_LAN_CHAT_TEXT_LEN];Buffer b;
    if(!p || !p->joined || p->status<0 || !copy_string(copy,sizeof(copy),text) || !copy[0])return RNET_LAN_ROOM_ARGUMENT;
    if(p->host)return broadcast_chat(p,slot_of(p,p->id),copy);
    if(p->chat_sequence==UINT_MAX)return RNET_LAN_ROOM_ARGUMENT;
    ++p->chat_sequence;packet(&b,CHAT_REQUEST,p->room.epoch,p->id,p->chat_sequence,p->room.revision,0);
    string(&b,copy,sizeof(copy));return send_sealed(p,&p->key,p->id,&p->host_address,&b);
}
int rnet_lan_room_take_chat(RNetLanRoomPeer* p,RNetLanChatLine* out) {
    if(!p || !out || !p->chat_count)return 0;
    *out=p->chat[p->chat_head];p->chat_head=(p->chat_head+1)%RNET_LAN_CHAT_QUEUE;--p->chat_count;return 1;
}
int rnet_lan_room_set_stun(RNetLanRoomPeer* p,const char* server) {
    if(!p || !server || !resolve(server,&p->stun) || !unicast(&p->stun)
       || rnet_os_random_bytes(p->stun_id,sizeof(p->stun_id)))return RNET_LAN_ROOM_ARGUMENT;
    p->stun_on=1;p->stun_tries=0;p->stun_next=0;p->public_ip=0;p->public_port=0;return 0;
}
int rnet_lan_room_public(const RNetLanRoomPeer* p,char* out,size_t cap) {
    int n;if(!p || !out || !cap)return -1;
    out[0]=0;if(!p->public_ip)return p->stun_on && (p->stun_tries<STUN_TRIES || rnet_os_monotonic_ms()<p->stun_next)?0:-1;
    n=snprintf(out,cap,"%u.%u.%u.%u:%u",(unsigned)(p->public_ip>>24)&255u,(unsigned)(p->public_ip>>16)&255u,
        (unsigned)(p->public_ip>>8)&255u,(unsigned)p->public_ip&255u,(unsigned)p->public_port);
    if(n<0 || (size_t)n>=cap){out[0]=0;return -1;}
    return 1;
}
int rnet_lan_room_punch(RNetLanRoomPeer* p,const char* endpoint) {
    struct sockaddr_in to;PunchTarget* target=NULL;int i;
    if(!p || !endpoint || !resolve(endpoint,&to) || !unicast(&to))return RNET_LAN_ROOM_ARGUMENT;
    for(i=0;i<4;++i)if(p->punch[i].until && same_address(&p->punch[i].to,&to))target=&p->punch[i];
    if(!target)target=&p->punch[p->punch_at++%4];
    target->to=to;target->next=0;target->until=rnet_os_monotonic_ms()+PUNCH_MS;return 0;
}
void rnet_lan_room_set_join_timeout(RNetLanRoomPeer* p,int milliseconds) {
    if(p)p->join_timeout=milliseconds<1000?1000:milliseconds>600000?600000:milliseconds;
}
unsigned short rnet_lan_room_local_port(const RNetLanRoomPeer* p){return p?p->port:0;}
int rnet_lan_room_member_address(const RNetLanRoomPeer* p,int slot,char* out,size_t cap,unsigned short* port) {
    rnet_u32 ip;int n;
    if(!p || !p->host || !out || slot<0 || slot>=p->room.max_slots || !p->links[slot].id)return 0;
    ip=ntohl(p->links[slot].address.sin_addr.s_addr);if(port)*port=ntohs(p->links[slot].address.sin_port);
    n=snprintf(out,cap,"%u.%u.%u.%u",(unsigned)(ip>>24)&255u,(unsigned)(ip>>16)&255u,(unsigned)(ip>>8)&255u,(unsigned)ip&255u);
    return n>0 && (size_t)n<cap;
}
int rnet_lan_room_match_key(const RNetLanRoomPeer* p,int slot,RNetLinkKey* out) {
    if(!p || !out || !p->joined || !p->room.starting || !p->room.session_id || slot<0 || slot>=p->room.max_slots)return 0;
    if(p->host?slot==p->room.host_slot || !p->links[slot].id:slot!=slot_of(p,p->id))return 0;
    return !rnet_secure_match_key(out,p->host?&p->links[slot].key:&p->key,p->room.session_id,p->room.revision);
}
