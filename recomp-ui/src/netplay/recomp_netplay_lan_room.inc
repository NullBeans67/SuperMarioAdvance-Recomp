/* Shared optional LAN room adapter. Included after the ordinary backend's
 * callback table so online/legacy operations keep their existing paths. */
#include "recomp_net/room_code.h"
/* Direct rooms over the internet: r4_net = this room; r4_next = the next one. */
static int r4_net,r4_auto,r4_next,r4_stun;
static char r4_key[RNET_ROOM_CODE_KEY_MAX];
static unsigned long long r4_joined_at;
static RNetLanRoomPeer* r4_peer;
static RNetLanBeacon* r4_beacon;
static RNetLanRoom r4_last;
static RecompLauncherCNetplayLaunch r4_launch;
static int r4_active,r4_host,r4_reopen;
static unsigned long long r4_reopen_deadline,r4_reopen_next;
static char r4_endpoint[64],r4_bind[64],r4_password[RNET_LAN_LOBBY_PASSWORD_MAX];
static unsigned r4_published;
static unsigned r4_gate_configuration;
static int r4_gate_ready = -1;
static unsigned r4_start_configuration;
static unsigned long long r4_start_deadline;
static RecompLauncherCNetplayChatMessage r4_chat[64];
static unsigned r4_chat_head,r4_chat_count,r4_chat_sequence;
/* room4_mod_sync: the set the host last published, the set a guest last took. */
static char r4_host_set[RNET_LAN_LOBBY_MOD_SET_MAX];
static char r4_adopted_set[RNET_LAN_LOBBY_MOD_SET_MAX];
static int r4_adopt_failed;
static int room4_active(void){return r4_active;}
static int room4_host_role(void){return r4_host;}
static const RNetLanRoom* room4_state(void){return r4_peer?rnet_lan_room_state(r4_peer):&r4_last;}
static int room4_count(const RNetLanRoom* r){int i,n=0;for(i=0;i<r->max_slots;++i)n+=r->member[i].id!=0;return n;}
static void room4_error(int error) {
  const char* text=error==RNET_LAN_ROOM_PASSWORD?"bad_password":error==RNET_LAN_ROOM_FULL?"lan_full":
    error==RNET_LAN_ROOM_BLOCKED?"password_blocked":error==RNET_LAN_ROOM_STARTED?"lan_started":
    error==RNET_LAN_ROOM_IDENTITY?"lan_other_version":error==RNET_LAN_ROOM_VARIANT?"lan_other_variant":error==RNET_LAN_ROOM_KICKED?"kicked":
    error==RNET_LAN_ROOM_CRYPTO?"lan_no_crypto":
    error==RNET_LAN_ROOM_TIMEOUT?(r4_host || r4_last.max_slots?"lan_lost":"lan_no_answer"):error==RNET_LAN_ROOM_CLOSED?"host_left":"lan_room_failed";
  snprintf(g_runtime_error,sizeof(g_runtime_error),"%s",text);
}
static void room4_id(char* out,size_t cap,const char* endpoint){snprintf(out,cap,"lan:%s",endpoint);}
static int room4_index(RecompLauncherCNetplayLobby* out) {
  FILE* f;char magic[32],endpoint[66],game[66],version[34],name[98];int players,max,pw;
  f=fopen(lan_path(),"rb");if(!f)return 0;
  if(!fgets(magic,sizeof(magic),f)||!fgets(endpoint,sizeof(endpoint),f)||!fgets(game,sizeof(game),f)
      ||!fgets(version,sizeof(version),f)||!fgets(name,sizeof(name),f)
      ||fscanf(f,"%d %d %d",&players,&max,&pw)!=3){fclose(f);return 0;}
  fclose(f);
  magic[strcspn(magic,"\r\n")]=0;endpoint[strcspn(endpoint,"\r\n")]=0;game[strcspn(game,"\r\n")]=0;
  version[strcspn(version,"\r\n")]=0;name[strcspn(name,"\r\n")]=0;
  if(strcmp(magic,"RNET_LAN_ROOM_4")||strcmp(game,game_name())||strcmp(version,game_version())||max<2||max>4||players<1||players>max)return 0;
  memset(out,0,sizeof(*out));room4_id(out->lobby_id,sizeof(out->lobby_id),endpoint);
  snprintf(out->name,sizeof(out->name),"LAN - %.57s",name);snprintf(out->game_name,sizeof(out->game_name),"%s",game);
  snprintf(out->game_version,sizeof(out->game_version),"%s",version);out->player_count=players;out->max_slots=max;
  out->has_password=pw!=0;out->latency_ms=-1;return 1;
}
static void room4_publish(void) {
  const RNetLanRoom* room=room4_state();RNetLanBeaconRoom beacon;FILE* f;
  if(!r4_host || !r4_peer || r4_net || room->starting)return; /* an internet room is not announced */
  if(room->revision!=r4_published) {
    f=fopen(lan_path(),"wb");
    if(f){fprintf(f,"RNET_LAN_ROOM_4\n%s\n%s\n%s\n%s\n%d %d %d\n",room->endpoint,room->game,room->game_version,
      room->name,room4_count(room),room->max_slots,r4_password[0]!=0);fclose(f);r4_published=room->revision;}
  }
  if(!r4_beacon && rnet_lan_beacon_publish_open(&r4_beacon,0))return;
  memset(&beacon,0,sizeof(beacon));room4_id(beacon.lobby_id,sizeof(beacon.lobby_id),room->endpoint);
  snprintf(beacon.endpoint,sizeof(beacon.endpoint),"%s",room->endpoint);snprintf(beacon.game_name,sizeof(beacon.game_name),"%s",room->game);
  snprintf(beacon.game_version,sizeof(beacon.game_version),"%s",room->game_version);snprintf(beacon.room_name,sizeof(beacon.room_name),"%.63s",room->name);
  beacon.player_count=room4_count(room);beacon.max_slots=room->max_slots;beacon.has_password=r4_password[0]!=0;
  beacon.rollback=room->rollback;beacon.input_delay=room->input_delay;
  if(!rnet_lan_beacon_publish_set_room(r4_beacon,&beacon))rnet_lan_beacon_publish_tick(r4_beacon);
}
static void room4_unpublish(void) {
  RecompLauncherCNetplayLobby row;char id[40];room4_id(id,sizeof(id),r4_endpoint);
  if(r4_host && room4_index(&row) && !strcmp(row.lobby_id,id))remove(lan_path());
  rnet_lan_beacon_close(&r4_beacon);r4_published=0;
}
static int room4_leave(void) {
  room4_unpublish();rnet_lan_room_close(&r4_peer);memset(&r4_last,0,sizeof(r4_last));
  memset(&r4_launch,0,sizeof(r4_launch));r4_active=r4_host=r4_reopen=0;r4_endpoint[0]=r4_bind[0]=0;
  r4_gate_configuration=0;r4_gate_ready=-1;
  r4_start_configuration=0;r4_start_deadline=0;
  r4_chat_head=r4_chat_count=r4_chat_sequence=0;
  r4_host_set[0]=r4_adopted_set[0]=0;r4_adopt_failed=0;
  r4_net=r4_auto=r4_stun=0;r4_joined_at=0;memset(r4_key,0,sizeof(r4_key));
  memset(r4_password,0,sizeof(r4_password));return 0;
}
/* Two public servers that only say "I see you at this address"; the second
 * answers for the first. RECOMP_NETPLAY_STUN names another (tests). */
static void room4_outside(void) {
  static const char* const servers[]={"stun.l.google.com:19302","stun.cloudflare.com:3478"};
  const char* own=getenv("RECOMP_NETPLAY_STUN");char seen[64];
  if(!r4_net || !r4_peer || r4_stun>=2 || (r4_stun && rnet_lan_room_public(r4_peer,seen,sizeof(seen))>=0))return;
  (void)rnet_lan_room_set_stun(r4_peer,own&&own[0]?own:servers[r4_stun]);++r4_stun;
}
static int room4_open(int report) {
  const char* name=cb_player_name(NULL);int result;
  if(r4_host)result=rnet_lan_room_host_open(&r4_peer,r4_bind,&r4_last,r4_password);
  else result=rnet_lan_room_guest_open(&r4_peer,r4_bind,r4_endpoint,game_name(),game_version(),r4_password,
      name&&name[0]?name:"Player",g_h.lan_max_players);
  if(!result) {
    /* The match dials from (and listens on) this same port: the opening each
     * router made for the room then serves the match too. */
    snprintf(r4_bind,sizeof(r4_bind),"0.0.0.0:%u",(unsigned)rnet_lan_room_local_port(r4_peer));
    r4_joined_at=host_now_ms();r4_stun=0;room4_outside();
    if(!r4_host && r4_net)rnet_lan_room_set_join_timeout(r4_peer,180000);
  }
  if(result && report)room4_error(result);return result;
}
static void room4_rematch(void) {
  rnet_lan_room_close(&r4_peer);memset(&r4_launch,0,sizeof(r4_launch));r4_reopen=1;
  r4_reopen_deadline=host_now_ms()+g_lan_rejoin_window_ms;r4_reopen_next=0;g_runtime_error[0]=0;
  r4_last.starting=0;r4_last.session_id=0;r4_last.ready_mask=0;r4_published=0;
  r4_gate_configuration=0;r4_gate_ready=-1;
  r4_start_configuration=0;r4_start_deadline=0;
  r4_chat_head=r4_chat_count=r4_chat_sequence=0;
}
static int room4_create(void* ctx,const char* name,char* endpoint,const char* password,
                         const RecompLauncherCSettings* settings,int lan,int slots) {
  RNetLobbyMatchCaps caps;const char* player;const char* colon;
  if(!lan)return cb_create(ctx,name,endpoint,password,settings,lan,slots);
  recomp_netplay_host_leave();memset(&r4_last,0,sizeof(r4_last));caps=default_caps(settings);r4_net=r4_next&1;r4_auto=(r4_next&2)!=0;player=cb_player_name(NULL);
  if(slots<2)slots=2;if(slots>g_h.lan_max_players)slots=g_h.lan_max_players;
  snprintf(r4_last.name,sizeof(r4_last.name),"%s",name&&name[0]?name:"Lobby");
  snprintf(r4_last.game,sizeof(r4_last.game),"%s",game_name());snprintf(r4_last.game_version,sizeof(r4_last.game_version),"%s",game_version());
  snprintf(r4_endpoint,sizeof(r4_endpoint),"%s",endpoint);snprintf(r4_last.endpoint,sizeof(r4_last.endpoint),"%s",endpoint);
  snprintf(r4_password,sizeof(r4_password),"%s",password?password:"");
  if(r4_net && !r4_password[0]) {
    /* Never an open door to the internet. Kept across a match (which reopens
     * the launcher), so the friends' code still works afterwards. */
    const char* kept=getenv("RECOMP_NETPLAY_ROOM_KEY");
    if(kept && strlen(kept)==6 && strspn(kept,"0123456789ABCDEFGHJKMNPQRSTVWXYZ")==6)snprintf(r4_key,sizeof(r4_key),"%s",kept);
    else if(rnet_room_code_new_key(r4_key)){room4_leave();return -4;}
#ifdef _WIN32
    _putenv_s("RECOMP_NETPLAY_ROOM_KEY",r4_key);
#else
    setenv("RECOMP_NETPLAY_ROOM_KEY",r4_key,1);
#endif
    snprintf(r4_password,sizeof(r4_password),"%s",r4_key);
  }
  snprintf(r4_last.member[0].name,sizeof(r4_last.member[0].name),"%s",player&&player[0]?player:"Host");
  r4_last.max_slots=slots;r4_last.input_delay=caps.input_delay;r4_last.rollback=caps.rollback;
  r4_last.input_prediction=caps.input_prediction>=2?caps.input_prediction:4+caps.input_delay;
  if(r4_last.input_prediction>16)r4_last.input_prediction=16;
  r4_last.session_variant=caps.session_variant;snprintf(r4_last.mod_set,sizeof(r4_last.mod_set),"%s",caps.mod_set);
  colon=strrchr(endpoint,':');if(!colon){room4_leave();return -1;}
  snprintf(r4_bind,sizeof(r4_bind),"0.0.0.0:%s",colon+1);
  if(!strncmp(endpoint,"0.0.0.0:",8)) {
    /* Everyone on this PC: advertise a concrete address and a free port. */
    RNetIpv4Address own;int want=atoi(colon+1),port=want;
    while(port<want+10 && !rnet_lan_direct_port_free((unsigned short)port))++port;
    if(port==want+10)port=want;
    snprintf(r4_bind,sizeof(r4_bind),"0.0.0.0:%d",port);
    snprintf(r4_endpoint,sizeof(r4_endpoint),"%s:%d",rnet_ipv4_enumerate(&own,1)>0 && own.address[0]?own.address:"127.0.0.1",port);
    snprintf(r4_last.endpoint,sizeof(r4_last.endpoint),"%s",r4_endpoint);
  }
  r4_host=r4_active=1;if(room4_open(1)){room4_leave();return -4;}
  snprintf(g_resume_endpoint,sizeof(g_resume_endpoint),"%s",r4_endpoint);room4_publish();return 0;
}
static int room4_join(void* ctx,const char* id,const char* password,char* bind) {
  const char* endpoint;
  if(!strncmp(id,"lr4:",4))endpoint=id+4;
  else if(!strncmp(id,"lan:",4))endpoint=id+4;
  else return cb_join(ctx,id,password,bind);
  recomp_netplay_host_leave();r4_net=r4_next&1;snprintf(r4_endpoint,sizeof(r4_endpoint),"%s",endpoint);
  snprintf(r4_bind,sizeof(r4_bind),"%s",bind&&bind[0]?bind:"0.0.0.0:0");
  snprintf(r4_password,sizeof(r4_password),"%s",password?password:"");r4_active=1;r4_host=0;
  if(room4_open(1)){room4_leave();return -1;}
  snprintf(g_resume_endpoint,sizeof(g_resume_endpoint),"%s",r4_endpoint);return 0;
}
/* Mods in a three- or four-player LAN room, the same model as every other
 * room (mod_set_sync_step): the host says which mods are on, each guest takes
 * that set for the session, and the only failure is a dependency a guest
 * lacks (an imported ROM or patch), which keeps that guest not ready.
 *   host:  republish whenever its effective set changes, so the room never
 *          carries the set it was created with after the host has moved on;
 *   guest: adopt the room's set once per distinct set (adopt_set is a
 *          temporary session selection; the player's own returns afterwards).
 * room4_launch_gate then readies a guest only when its set matches. */
static void room4_mod_sync(void) {
  const RNetLanRoom* room=room4_state();char text[1024],wire[RNET_LAN_LOBBY_MOD_SET_MAX],want[1024],reason[160];int need;
  if(!r4_peer || !g_mods || room->starting)return;
  if(r4_host) {
    if(!g_mods->effective_set)return;
    need=g_mods->effective_set(g_mods->ctx,text,(uint32_t)sizeof(text));
    if(need<=0 || need>=(int)sizeof(text) || mod_set_to_wire(text,wire,sizeof(wire))!=0)return;
    if(!strcmp(wire,room->mod_set) || !strcmp(wire,r4_host_set))return;
    snprintf(r4_host_set,sizeof(r4_host_set),"%s",wire);
    if(rnet_lan_room_set_caps(r4_peer,room->input_delay,room->rollback,room->input_prediction,room->session_variant,wire)==0)
      fprintf(stderr,"netplay: mod configuration changed - republishing to the LAN room\n");
    else r4_host_set[0]=0;
    return;
  }
  if(!room->mod_set[0] || !strcmp(r4_adopted_set,room->mod_set))return;
  snprintf(r4_adopted_set,sizeof(r4_adopted_set),"%s",room->mod_set);r4_adopt_failed=0;
  if(mod_set_from_wire(room->mod_set,want,sizeof(want))!=0){r4_adopt_failed=1;return;}
  reason[0]=0;
  if(g_mods->check_set && g_mods->check_set(g_mods->ctx,want,reason,(uint32_t)sizeof(reason))==0)return;
  if(g_mods->adopt_set && g_mods->adopt_set(g_mods->ctx,want,reason,(uint32_t)sizeof(reason))==0) {
    fprintf(stderr,"netplay: matched the host's mod configuration:\n%s",want);
  } else {
    r4_adopt_failed=1;
    fprintf(stderr,"netplay: cannot match the host's mod set: %s\n",reason[0]?reason:"(no reason given)");
  }
}
static void room4_pump(void* ctx) {
  int status;cb_pump(ctx);if(!r4_active)return;
  if(r4_reopen && !r4_peer) {
    unsigned long long now=host_now_ms();
    if(now>=r4_reopen_deadline){r4_reopen=0;room4_error(RNET_LAN_ROOM_TIMEOUT);return;}
    if(now<r4_reopen_next)return;
    if(!room4_open(0))r4_reopen=0;
    else {r4_reopen_next=now+250;return;}
  }
  if(!r4_peer)return;status=rnet_lan_room_pump(r4_peer);
  if(status<0){room4_error(status);return;}
  room4_outside();
  r4_last=*rnet_lan_room_state(r4_peer);room4_publish();room4_mod_sync();
  if(r4_start_configuration) {
    if(r4_last.configuration!=r4_start_configuration || host_now_ms()>=r4_start_deadline) {
      r4_start_configuration=0;
      snprintf(g_runtime_error,sizeof(g_runtime_error),"peer_not_ready");
    } else if(rnet_lan_room_all_ready(r4_peer)) {
      status=rnet_lan_room_start(r4_peer);r4_start_configuration=0;
      if(status<0)room4_error(status);
    }
  }
  {
    RNetLanChatLine line;int local=rnet_lan_room_local_slot(r4_peer);char local_id[64];
    snprintf(local_id,sizeof(local_id),"lan:%08x",local>=0?(unsigned)r4_last.member[local].id:0);
    while(rnet_lan_room_take_chat(r4_peer,&line)) {
      unsigned index;RecompLauncherCNetplayChatMessage* message;
      if(r4_chat_count<64){index=(r4_chat_head+r4_chat_count)%64;++r4_chat_count;}
      else {index=r4_chat_head;r4_chat_head=(r4_chat_head+1)%64;}
      message=&r4_chat[index];memset(message,0,sizeof(*message));
      snprintf(message->from,sizeof(message->from),"%s",line.from);rnet_chat_filter_copy(line.text,message->text,sizeof(message->text));
      message->is_local=!strcmp(local_id,line.player_id);message->seq=++r4_chat_sequence;
    }
  }
}
static int room4_list_count(void* ctx) {
  RecompLauncherCNetplayLobby index,row;int i,n=cb_list_count(ctx);
  if(g_list_scope==RECOMP_LAUNCHER_LIST_SCOPE_LAN)return n; /* only rooms heard on the wire */
  if(room4_index(&index)) {
    for(i=0;i<n;++i)if(cb_list_get(ctx,i,&row)&&!strcmp(row.lobby_id,index.lobby_id))return n;
    return n+1;
  }
  return n;
}
static int room4_list_get(void* ctx,int index,RecompLauncherCNetplayLobby* out) {
  int n=cb_list_count(ctx);if(index<n)return cb_list_get(ctx,index,out);
  return index==n && room4_list_count(ctx)>n && room4_index(out);
}
static int room4_in_lobby(void* ctx){return r4_active?1:cb_in_lobby(ctx);}
static int room4_is_host(void* ctx){return r4_active?r4_host:cb_is_host(ctx);}
static int room4_member_count(void* ctx){return r4_active?room4_count(room4_state()):cb_member_count(ctx);}
static int room4_member_get(void* ctx,int index,RecompLauncherCNetplayMember* out) {
  const RNetLanRoom* room;int i,local;
  if(!r4_active)return cb_member_get(ctx,index,out);if(!out||index<0)return 0;room=room4_state();
  local=r4_peer?rnet_lan_room_local_slot(r4_peer):-1;
  for(i=0;i<room->max_slots;++i)if(room->member[i].id && index--==0) {
    memset(out,0,sizeof(*out));out->slot=i;out->ready=(room->ready_mask&(1u<<i))!=0;
    out->is_host=i==room->host_slot;out->is_local=i==local;out->latency_ms=rnet_lan_room_member_rtt(r4_peer,i);
    snprintf(out->display_name,sizeof(out->display_name),"%s",room->member[i].name);
    if(i==room->host_slot)snprintf(out->address,sizeof(out->address),"%s",r4_host?r4_last.endpoint:r4_endpoint);
    else if(!rnet_lan_room_member_address(r4_peer,i,out->address,sizeof(out->address),NULL))out->address[0]=0;
    return 1;
  }
  return 0;
}
static int room4_move(void* ctx,int from,int to){return r4_active?rnet_lan_room_move(r4_peer,from,to):cb_move_member(ctx,from,to);}
static int room4_move_self(void* ctx,int to){return r4_active?rnet_lan_room_move(r4_peer,rnet_lan_room_local_slot(r4_peer),to):cb_seat_move_self(ctx,to);}
static int room4_kick(void* ctx,int slot){return r4_active?rnet_lan_room_kick(r4_peer,slot):cb_kick_member(ctx,slot);}
static int room4_local_ready(void* ctx) {
  int local;if(!r4_active)return cb_local_ready(ctx);local=rnet_lan_room_local_slot(r4_peer);
  return local>=0 && (room4_state()->ready_mask&(1u<<local))!=0;
}
static int room4_all_ready(void* ctx){return r4_active?rnet_lan_room_all_ready(r4_peer):cb_all_ready(ctx);}
static int room4_ready(void* ctx,int ready){return r4_active?rnet_lan_room_set_ready(r4_peer,ready):cb_set_ready(ctx,ready);}
static void room4_launch_gate(void* ctx,int can_launch) {
  const RNetLanRoom* room;char want[1024],reason[160];int ready;
  if(!r4_active){cb_local_launch_gate_set(ctx,can_launch);return;}
  if(!r4_peer || rnet_lan_room_local_slot(r4_peer)<0)return;
  room=room4_state();if(room->starting)return;
  ready=can_launch!=0;
  /* The real launcher supplies its verified-ROM gate. LAN rooms must also
   * match the host's plan; online's launch-blocked flag cannot ready LAN. */
  if(!room->mod_set[0])snprintf(want,sizeof(want),"(none)\n");
  else if(mod_set_from_wire(room->mod_set,want,sizeof(want))!=0)ready=0;
  if(g_mods && g_mods->check_set)ready=ready && g_mods->check_set(g_mods->ctx,want,reason,sizeof(reason))==0;
  else if(room->mod_set[0])ready=0;
  /* The host's set could not be taken (a dependency this peer lacks): say so. */
  if(!ready && r4_adopt_failed && !r4_host)snprintf(g_runtime_error,sizeof(g_runtime_error),"mod_set_mismatch");
  /* One reliable request per policy/configuration change: repeated frames
   * must not replace a pending seat-move request or flood the room. */
  if(ready!=r4_gate_ready || room->configuration!=r4_gate_configuration) {
    if(rnet_lan_room_set_ready(r4_peer,ready)==0) {
      r4_gate_ready=ready;r4_gate_configuration=room->configuration;
    }
  }
}
/* Delay and prediction for the pings just measured. A press travels half a
 * round trip to the host; between two guests, half of each one's. The delay
 * covers that trip plus one frame, up to DELAY_MAX; prediction takes the rest
 * and the bursts. A short LAN trip keeps the usual three frames. */
static void room4_auto_caps(void) {
  const RNetLanRoom* room=room4_state();int i,a=0,b=0,trip,delay,prediction;
  enum { FRAME_US=16743, DELAY_MAX=12 };
  if(!r4_auto || !r4_host || !r4_peer || !room->rollback)return;
  for(i=0;i<room->max_slots;++i) {
    int rtt=room->member[i].id?rnet_lan_room_member_rtt(r4_peer,i):0;
    if(rtt>a){b=a;a=rtt;}else if(rtt>b)b=rtt;
  }
  trip=(a+b)*500;delay=(trip+FRAME_US-1)/FRAME_US+(r4_net?b?3:2:1); /* a repair stalls everybody: cover jitter and one loss per hop */
  if(delay<3)delay=3;if(delay>DELAY_MAX)delay=DELAY_MAX;
  prediction=(trip+FRAME_US-1)/FRAME_US+(r4_net?6:4);
  if(prediction<8)prediction=8;if(prediction>16)prediction=16;
  if(delay==room->input_delay && prediction==room->input_prediction)return;
  fprintf(stderr,"netplay: longest trip %d ms: delay %d, prediction %d\n",trip/1000,delay,prediction);
  (void)rnet_lan_room_set_caps(r4_peer,delay,room->rollback,prediction,room->session_variant,room->mod_set);
}
static int room4_start(void* ctx,const RecompLauncherCSettings* settings) {
  int status;
  if(!r4_active)return cb_request_start(ctx,settings);
  room4_auto_caps();
  status=rnet_lan_room_start(r4_peer);
  /* PLAY may just have settled Auto D/P, invalidating the old ready mask.
   * Finish this click after every peer verifies that exact new configuration.
   * A roster/settings change cancels it; never start a different room plan. */
  if(status==RNET_LAN_ROOM_NOT_READY && r4_host && r4_gate_ready==1 &&
      room4_state()->configuration!=r4_gate_configuration && room4_count(room4_state())>=2) {
    r4_start_configuration=room4_state()->configuration;r4_start_deadline=host_now_ms()+10000;
    return 0;
  }
  return status;
}
static int room4_launch_pending(void* ctx) {
  if(!r4_active)return cb_launch_pending(ctx);room4_pump(ctx);
  return r4_launch.enabled || rnet_lan_room_launch_ready(r4_peer);
}
static void room4_clear_launch(void* ctx){if(!r4_active)cb_clear_launch_pending(ctx);}
static int room4_fill_launch(void* ctx,RecompLauncherCNetplayLaunch* out) {
  const RNetLanRoom* room;int seats[4],count=0,i,local;SlotPlan plan;
  if(!r4_active)return cb_fill_launch(ctx,out);if(!out)return 0;
  if(r4_launch.enabled){*out=r4_launch;return !g_h.launch_prepare || g_h.launch_prepare(g_h.ctx,out);}
  if(!rnet_lan_room_launch_ready(r4_peer))return 0;
  room=room4_state();if(!supports_session_variant(room->session_variant))return 0;
  local=rnet_lan_room_local_slot(r4_peer);if(local<0)return 0;
  for(i=0;i<room->max_slots;++i)if(room->member[i].id)seats[count++]=i;
  plan_session_slots(seats,count,room->host_slot,local,r4_host,&plan);
  memset(&r4_launch,0,sizeof(r4_launch));r4_launch.enabled=1;r4_launch.local_slot=plan.local_slot;
  launch_apply_plan(&r4_launch,&plan);r4_launch.player_count=count;r4_launch.max_slots=room->max_slots;
  r4_launch.input_player=g_h.input_player;r4_launch.input_delay=room->input_delay;r4_launch.rollback=room->rollback;
  r4_launch.input_prediction=room->input_prediction;r4_launch.session_id=room->session_id;r4_launch.session_variant=room->session_variant;
  r4_launch.transport_host=1;snprintf(r4_launch.bind_hostport,sizeof(r4_launch.bind_hostport),"%s",r4_bind);
  if(!r4_host)snprintf(r4_launch.peer_hostport,sizeof(r4_launch.peer_hostport),"%s",r4_endpoint);
  else for(i=0;i<count;++i) {
    /* The match takes each player only from the address they joined from. */
    char* where=r4_launch.guest_hosts[i];int seat=r4_launch.slot_port_valid?r4_launch.slot_port[i]:i;
    unsigned short port=0;size_t len;
    if(seat==room->host_slot || !rnet_lan_room_member_address(r4_peer,seat,where,sizeof(r4_launch.guest_hosts[i]),&port)){where[0]=0;continue;}
    if(count==2)snprintf(r4_launch.peer_hostport,sizeof(r4_launch.peer_hostport),"%s:0",where);
    len=strlen(where);if(port)snprintf(where+len,sizeof(r4_launch.guest_hosts[i])-len,":%u",(unsigned)port);
  }
  for(i=0;i<count;++i) {
    /* No keys, no match: it is never played in the clear. */
    int seat=r4_launch.slot_port_valid?r4_launch.slot_port[i]:i;RNetLinkKey key;
    if(r4_host?seat==room->host_slot:i!=plan.local_slot)continue;
    if(!rnet_lan_room_match_key(r4_peer,seat,&key)){room4_leave();room4_error(RNET_LAN_ROOM_CRYPTO);return 0;}
    memcpy(r4_launch.link_keys[i],key.tx,32);memcpy(r4_launch.link_keys[i]+32,key.rx,32);rnet_link_key_wipe(&key,1);
    r4_launch.link_encrypted=1;
  }
  r4_last=*room;room4_unpublish();rnet_lan_room_close(&r4_peer);*out=r4_launch;return !g_h.launch_prepare || g_h.launch_prepare(g_h.ctx,out);
}
static int room4_max_slots(void* ctx){return r4_active?room4_state()->max_slots:cb_lobby_max_slots(ctx);}
static int room4_create_max(void* ctx,int lan){return lan?g_h.lan_max_players:cb_create_max_slots(ctx,lan);}
static int room4_caps(int delay,int rollback,int prediction,int variant) {
  return rnet_lan_room_set_caps(r4_peer,delay,rollback,prediction,variant,room4_state()->mod_set);
}
static int room4_delay_get(void* ctx){return r4_active?room4_state()->input_delay:cb_input_delay_get(ctx);}
static int room4_delay_set(void* ctx,int value){const RNetLanRoom* r=room4_state();return r4_active?room4_caps(clamp_input_delay(value),r->rollback,r->input_prediction,r->session_variant):cb_input_delay_set(ctx,value);}
static int room4_prediction_get(void* ctx){return r4_active?room4_state()->input_prediction:cb_input_prediction_get(ctx);}
static int room4_prediction_set(void* ctx,int value){const RNetLanRoom* r=room4_state();return r4_active?room4_caps(r->input_delay,r->rollback,clamp_input_prediction(value),r->session_variant):cb_input_prediction_set(ctx,value);}
static int room4_rollback_get(void* ctx){return r4_active?room4_state()->rollback:cb_rollback_get(ctx);}
static int room4_rollback_set(void* ctx,int value){const RNetLanRoom* r=room4_state();return r4_active?room4_caps(r->input_delay,value!=0,r->input_prediction,r->session_variant):cb_rollback_set(ctx,value);}
static int room4_variant_get(void* ctx){return r4_active?room4_state()->session_variant:cb_session_variant_get(ctx);}
static int room4_variant_set(void* ctx,int value){const RNetLanRoom* r=room4_state();return r4_active && supports_session_variant(value)?room4_caps(r->input_delay,r->rollback,r->input_prediction,value):cb_session_variant_set(ctx,value);}
static int room4_no_gallery(void* ctx){return r4_active?0:cb_lobby_allow_spectators(ctx);}
static int room4_no_host_gallery(void* ctx){return !r4_active && g_callbacks.host_can_spectate?g_callbacks.host_can_spectate(ctx):0;}
static int room4_chat_count(void* ctx){return r4_active?(int)r4_chat_count:cb_chat_count(ctx);}
static int room4_chat_send(void* ctx,const char* text){return r4_active?rnet_lan_room_send_chat(r4_peer,text):cb_chat_send(ctx,text);}
static int room4_chat_get(void* ctx,int index,RecompLauncherCNetplayChatMessage* out) {
  if(!r4_active)return cb_chat_get(ctx,index,out);
  if(!out || index<0 || (unsigned)index>=r4_chat_count)return 0;
  *out=r4_chat[(r4_chat_head+(unsigned)index)%64];return 1;
}
static int room4_swap_request(void* ctx,int slot){return r4_active?-1:cb_seat_swap_request(ctx,slot);}
static int room4_swap_incoming(void* ctx,char* who,size_t cap,int* slot){return r4_active?0:cb_seat_swap_incoming(ctx,who,cap,slot);}
static int room4_swap_respond(void* ctx,int accept){return r4_active?-1:cb_seat_swap_respond(ctx,accept);}
static int room4_swap_outgoing(void* ctx){return r4_active?0:cb_seat_swap_outgoing(ctx);}
static void room4_swap_clear(void* ctx){if(!r4_active)cb_seat_swap_clear(ctx);}
static int room4_direct_set(void* ctx,int flags){(void)ctx;r4_next=flags;return 0;}
static int room4_direct_address(void* ctx,char* out,size_t cap,char* password,size_t password_cap) {
  (void)ctx;if(password && password_cap)snprintf(password,password_cap,"%s",r4_host?r4_password:"");
  if(!r4_net || !r4_peer)return -1;
  {int known=rnet_lan_room_public(r4_peer,out,cap);return known<0 && r4_stun<2?0:known;}
}
static int room4_direct_code(void* ctx,char* out,size_t cap) {
  char seen[64],code[RNET_ROOM_CODE_TEXT_MAX];int known=room4_direct_address(ctx,seen,sizeof(seen),NULL,0);
  if(out && cap)out[0]=0;if(known!=1)return known;
  if(rnet_room_code_encode(code,!r4_host?RNET_ROOM_CODE_REPLY:r4_key[0]?RNET_ROOM_CODE_HOST_KEY:RNET_ROOM_CODE_HOST,seen,r4_key))return -1;
  return (size_t)snprintf(out,cap,"%s",code)<cap?1:-1;
}
/* "a.b.c.d" or "a.b.c.d:port", nothing else. */
static int room4_plain_address(const char* text,char* out,size_t cap) {
  unsigned a,b,c,d,port=7777;char rest;int n=sscanf(text," %3u.%3u.%3u.%3u:%5u %c",&a,&b,&c,&d,&port,&rest);
  if(n!=5){port=7777;if(sscanf(text," %3u.%3u.%3u.%3u %c",&a,&b,&c,&d,&rest)!=4)return 0;}
  if(a>255||b>255||c>255||d>255||!port||port>65535)return 0;
  snprintf(out,cap,"%u.%u.%u.%u:%u",a,b,c,d,port);return 1;
}
static int room4_direct_reply(void* ctx,const char* text) {
  char where[64],key[RNET_ROOM_CODE_KEY_MAX];(void)ctx;
  if(!text || !r4_host || !r4_peer)return -1;
  if(!room4_plain_address(text,where,sizeof(where)) && rnet_room_code_decode(text,where,sizeof(where),key)!=RNET_ROOM_CODE_REPLY)return -1;
  return rnet_lan_room_punch(r4_peer,where)?-1:0;
}
static int room4_direct_join(void* ctx,const char* text,const char* password) {
  char id[72]="lan:",key[RNET_ROOM_CODE_KEY_MAX]="",bind[64]="";int kind;
  if(!text)return -1;
  if(!room4_plain_address(text,id+4,sizeof(id)-4)) {
    kind=rnet_room_code_decode(text,id+4,sizeof(id)-4,key);
    if(kind!=RNET_ROOM_CODE_HOST && kind!=RNET_ROOM_CODE_HOST_KEY)return -1;
    if(kind==RNET_ROOM_CODE_HOST_KEY)password=key;
  }
  return room4_join(ctx,id,password,bind)?-2:0;
}
static int room4_direct_waiting(void* ctx) {
  (void)ctx;if(!r4_active || r4_host || !r4_peer || rnet_lan_room_local_slot(r4_peer)>=0)return -1;
  return (int)(host_now_ms()-r4_joined_at);
}
static const RecompLauncherCNetplayCallbacks* room4_callbacks(void) {
  static RecompLauncherCNetplayCallbacks callbacks;
  callbacks=g_callbacks;callbacks.create=room4_create;callbacks.join=room4_join;callbacks.pump=room4_pump;
  callbacks.list_count=room4_list_count;callbacks.list_get=room4_list_get;callbacks.in_lobby=room4_in_lobby;callbacks.is_host=room4_is_host;
  callbacks.member_count=room4_member_count;callbacks.member_get=room4_member_get;callbacks.move_member=room4_move;callbacks.seat_move_self=room4_move_self;
  callbacks.kick_member=room4_kick;callbacks.local_ready=room4_local_ready;callbacks.all_ready=room4_all_ready;callbacks.set_ready=room4_ready;
  callbacks.local_launch_gate_set=room4_launch_gate;
  callbacks.request_start=room4_start;callbacks.launch_pending=room4_launch_pending;callbacks.clear_launch_pending=room4_clear_launch;
  callbacks.fill_launch=room4_fill_launch;callbacks.lobby_max_slots=room4_max_slots;callbacks.create_max_slots=room4_create_max;
  callbacks.input_delay_get=room4_delay_get;callbacks.input_delay_set=room4_delay_set;
  callbacks.input_prediction_get=room4_prediction_get;callbacks.input_prediction_set=room4_prediction_set;
  callbacks.rollback_get=room4_rollback_get;callbacks.rollback_set=room4_rollback_set;
  callbacks.session_variant_get=room4_variant_get;callbacks.session_variant_set=room4_variant_set;
  callbacks.lobby_allow_spectators=room4_no_gallery;callbacks.host_can_spectate=room4_no_host_gallery;
  callbacks.chat_count=room4_chat_count;callbacks.chat_send=room4_chat_send;callbacks.chat_get=room4_chat_get;
  callbacks.direct_set=room4_direct_set;callbacks.direct_code=room4_direct_code;callbacks.direct_address=room4_direct_address;
  callbacks.direct_reply=room4_direct_reply;callbacks.direct_join=room4_direct_join;callbacks.direct_waiting=room4_direct_waiting;
  /* The wire currently has no consent exchange for occupied-seat trades. */
  callbacks.seat_swap_request=r4_active?NULL:room4_swap_request;callbacks.seat_swap_incoming=room4_swap_incoming;callbacks.seat_swap_respond=room4_swap_respond;
  callbacks.seat_swap_outgoing=room4_swap_outgoing;callbacks.seat_swap_clear=room4_swap_clear;return &callbacks;
}
