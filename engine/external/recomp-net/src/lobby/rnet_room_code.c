#include "recomp_net/room_code.h"
#include "platform/rnet_platform.h"
#include <stdio.h>
#include <string.h>

/* 18 letters x 5 bits: kind 2, address 32, port 16, key 30, check 10. */
static const char letters[33]="0123456789ABCDEFGHJKMNPQRSTVWXYZ";
static int letter(char c) {
    const char* at;
    if(c>='a' && c<='z')c=(char)(c-32);
    if(c=='O')c='0';
    if(c=='I' || c=='L')c='1';
    at=c?strchr(letters,c):NULL;return at?(int)(at-letters):-1;
}
static rnet_u32 check(const rnet_u8* bit) {
    rnet_u32 h=2166136261u;int i;for(i=0;i<80;++i)h=(h^bit[i])*16777619u;return (h^h>>10^h>>20)&1023u;
}
static void put(rnet_u8* bit,int at,int n,rnet_u32 v){int i;for(i=0;i<n;++i)bit[at+i]=(rnet_u8)(v>>(n-1-i)&1u);}
static rnet_u32 get(const rnet_u8* bit,int at,int n){rnet_u32 v=0;int i;for(i=0;i<n;++i)v=v<<1|bit[at+i];return v;}
static int dialable(rnet_u32 ip,rnet_u32 port){return port && ip>>24 && ip>>28<14;}
int rnet_room_code_new_key(char out[RNET_ROOM_CODE_KEY_MAX]) {
    rnet_u8 r[6];int i;if(!out || rnet_os_random_bytes(r,sizeof(r)))return -1;
    for(i=0;i<6;++i)out[i]=letters[r[i]&31];out[6]=0;return 0;
}
int rnet_room_code_encode(char out[RNET_ROOM_CODE_TEXT_MAX],int kind,const char* endpoint,const char* key) {
    rnet_u8 bit[90];char host[128];rnet_u16 port;struct sockaddr_in a;int i,at=0;rnet_u32 secret=0;
    if(!out)return -1;
    out[0]=0;
    if(kind<0 || kind>2 || !endpoint || rnet_os_parse_hostport(endpoint,host,sizeof(host),&port)
       || rnet_os_resolve_sockaddr(host,port,&a) || !dialable(ntohl(a.sin_addr.s_addr),port))return -1;
    if(kind==RNET_ROOM_CODE_HOST_KEY) {
        if(!key || strlen(key)!=6)return -1;
        for(i=0;i<6;++i){const int v=letter(key[i]);if(v<0 || letters[v]!=key[i])return -1;secret=secret<<5|(rnet_u32)v;}
    }
    put(bit,0,2,(rnet_u32)kind);put(bit,2,32,ntohl(a.sin_addr.s_addr));put(bit,34,16,port);put(bit,50,30,secret);
    put(bit,80,10,check(bit));
    for(i=0;i<18;++i){if(i && i%6==0)out[at++]='-';out[at++]=letters[get(bit,5*i,5)];}
    out[at]=0;return 0;
}
int rnet_room_code_decode(const char* text,char* endpoint,size_t cap,char key[RNET_ROOM_CODE_KEY_MAX]) {
    rnet_u8 bit[90];int n=0,i,kind;rnet_u32 ip,port,secret;
    if(!text || !endpoint || !cap || !key)return -1;
    endpoint[0]=key[0]=0;
    for(i=0;text[i];++i) {
        int v;if(i>=64)return -1;
        if(text[i]=='-' || text[i]==' ' || text[i]=='\t' || text[i]=='\r' || text[i]=='\n')continue;
        v=letter(text[i]);if(v<0 || n==18)return -1;
        put(bit,5*n++,5,(rnet_u32)v);
    }
    if(n!=18 || get(bit,80,10)!=check(bit))return -1;
    kind=(int)get(bit,0,2);ip=get(bit,2,32);port=get(bit,34,16);secret=get(bit,50,30);
    if(kind>2 || !dialable(ip,port) || (kind!=RNET_ROOM_CODE_HOST_KEY && secret))return -1;
    i=snprintf(endpoint,cap,"%u.%u.%u.%u:%u",(unsigned)(ip>>24),(unsigned)(ip>>16)&255u,(unsigned)(ip>>8)&255u,(unsigned)ip&255u,(unsigned)port);
    if(i<0 || (size_t)i>=cap){endpoint[0]=0;return -1;}
    if(kind==RNET_ROOM_CODE_HOST_KEY){for(i=0;i<6;++i)key[i]=letters[secret>>(25-5*i)&31u];key[6]=0;}
    return kind;
}
