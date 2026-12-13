#include "room_mqtt_client.h"
#include "room_mqtt_sample.h"
#include "room_runtime.h"
#include "esp_timer.h"
#include "mqtt_client.h"
#include "sdkconfig.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <math.h>
#include <stdatomic.h>
#include <stdio.h>
#include <string.h>

/* esp-mqtt v1.1.0 does blocking self-posts. Reserve a slot for SDK events.
 * This module is the only producer of custom events on its private client. */
#if !defined(CONFIG_MQTT_EVENT_QUEUE_SIZE) || CONFIG_MQTT_EVENT_QUEUE_SIZE < 2
#error "Set MQTT_USE_CUSTOM_CONFIG and MQTT_EVENT_QUEUE_SIZE >= 2"
#endif
#ifndef CONFIG_MQTT_TRANSPORT_SSL
#error "Enable MQTT_TRANSPORT_SSL for the external broker"
#endif

#define SUB_N (2u*ROOM_BOILER_COUNT+2u)
#define PERIOD_MS 250u
#define NETWORK_TIMEOUT_MS 1000u
#define CONNECT_LIMIT_MS 25000u
#define CONTROL_MAX_AGE_MS 2500u
static const char * const fields[ROOM_BOILER_COUNT]={"BoilerT","RetT","Modulation","Flame","CH"};
static portMUX_TYPE snapshot_lock=portMUX_INITIALIZER_UNLOCKED;
static room_buderus snapshot;
static struct {
    room_mqtt_client_config cfg;
    room_mqtt_client_gate online, authorized, control;
    char subscribe[SUB_N][96], command[ROOM_MQTT_TOPIC_CAP], generic[64];
    room_buderus boiler;  /* Owned by the ESP-MQTT task while active. */
    uint64_t session, connected_at, attempted_ms;
    int sub_id;
    atomic_bool ready, fault, retiring, tick_pending;
} m;
static atomic_bool launched=ATOMIC_VAR_INIT(false);

static uint64_t now_ms(void) { return (uint64_t)esp_timer_get_time()/1000u; }
static bool active(void) { return m.online() && m.authorized(); }
static bool visible(const char *s,size_t cap,size_t min) {
    size_t n=0;
    while(n<cap && s[n]) {
        unsigned char c=(unsigned char)s[n++];
        if(c<0x21u || c>0x7eu) return false;
    }
    return n>=min && n<cap;
}
static bool alnum_ascii(unsigned char c) {
    return (c>='a'&&c<='z')||(c>='A'&&c<='Z')||(c>='0'&&c<='9');
}
static bool id(const char *s,size_t cap) {
    if(!visible(s,cap,1)) return false;
    for(;*s;s++) if(!alnum_ascii((unsigned char)*s) && *s!='-' && *s!='_') return false;
    return true;
}
static bool host(const char *s) {
    if(!visible(s,128,1)) return false;
    size_t n=0;
    bool alpha=false;
    for(;*s;s++) {
        if(*s=='.') { if(!n || s[-1]=='-') return false; n=0; continue; }
        if((!alnum_ascii((unsigned char)*s)&&*s!='-') || (!n&&*s=='-') || ++n>63) return false;
        if((*s>='a'&&*s<='z')||(*s>='A'&&*s<='Z')) alpha=true;
    }
    return alpha && n && s[-1]!='-';
}
static void sync_boiler(void) {
    portENTER_CRITICAL(&snapshot_lock);
    snapshot=m.boiler;
    portEXIT_CRITICAL(&snapshot_lock);
}
static void clear_session(void) {
    atomic_store(&m.ready,false);
    (void)room_buderus_clear(&m.boiler,m.session);
    sync_boiler();
    m.sub_id=-1;
}
uint32_t room_mqtt_client_boiler_snapshot(uint64_t now,uint64_t age,int32_t out[ROOM_BOILER_COUNT]) {
    if(!out) return 0;
    if(!atomic_load(&m.ready) || atomic_load(&m.fault) || !active()) {
        for(unsigned i=0;i<ROOM_BOILER_COUNT;i++) out[i]=0;
        return 0;
    }
    room_buderus copy;
    portENTER_CRITICAL(&snapshot_lock);
    copy=snapshot;
    portEXIT_CRITICAL(&snapshot_lock);
    return room_buderus_read(&copy,now,age,out);
}
static bool decimal3(double v,char out[ROOM_MQTT_VALUE_CAP]) {
    if(!isfinite(v) || v< -125.0 || v>125.0) return false;
    unsigned q=(unsigned)(fabs(v)*1000.0+0.5);
    int n=snprintf(out,ROOM_MQTT_VALUE_CAP,"%s%u.%03u",v<0&&q?"-":"",q/1000u,q%1000u);
    return n>0 && n<ROOM_MQTT_VALUE_CAP;
}

/* The custom event carries no sample or command. Acquire current data inside
 * the SDK event task immediately before synchronous QoS0 publication. */
static void publish_fresh(esp_mqtt_client_handle_t c) {
    if(!atomic_load(&m.ready) || !active()) return;
    sht40_sample s={0};
    room_settings_result status=ROOM_SETTINGS_IO_ERROR;
    room_settings settings={0};
    if(room_runtime_snapshot(&s,&status)!=ROOM_OK || !s.valid ||
       (status!=ROOM_SETTINGS_OK && status!=ROOM_SETTINGS_MISSING) ||
       !room_runtime_settings(&settings,&status) || !room_settings_valid(settings) ||
       (status!=ROOM_SETTINGS_OK && status!=ROOM_SETTINGS_MISSING) ||
       s.measured_ms<=m.attempted_ms || s.measured_ms<m.connected_at || s.humidity<0 || s.humidity>100) return;
    char t[ROOM_MQTT_VALUE_CAP],h[ROOM_MQTT_VALUE_CAP];
    if(!decimal3(s.temperature,t) || !decimal3(s.humidity,h)) return;
    uint64_t now=now_ms();
    if(now<s.measured_ms || now-s.measured_ms>=settings.interval_ms) return;
    /* Do not retry a particular observed sample, even after a socket error. */
    m.attempted_ms=s.measured_ms;
    if(m.control && m.control() && active() && s.temperature>=-50 && s.temperature<=50 &&
       now-s.measured_ms+NETWORK_TIMEOUT_MS < CONTROL_MAX_AGE_MS &&
       now-s.measured_ms+NETWORK_TIMEOUT_MS < settings.interval_ms) {
        if(esp_mqtt_client_publish(c,m.command,t,(int)strlen(t),0,0)<0) {
            atomic_store(&m.fault,true); return;
        }
    }
    now=now_ms();
    if(!active() || now<s.measured_ms || now-s.measured_ms>=settings.interval_ms) return;
    char json[100];
    int n=snprintf(json,sizeof json,"{\"temperature\":%s,\"humidity\":%s}",t,h);
    if(n>0 && (size_t)n<sizeof json && esp_mqtt_client_publish(c,m.generic,json,n,0,0)<0)
        atomic_store(&m.fault,true);
}

static void mqtt_event(void *arg,esp_event_base_t base,int32_t which,void *data) {
    (void)arg; (void)base;
    esp_mqtt_event_handle_t e=data;
    if(!e || !e->client) return;
    if(atomic_load(&m.retiring) || atomic_load(&m.fault) || !active()) {
        clear_session();
        if(which==MQTT_USER_EVENT) atomic_store(&m.tick_pending,false);
        return;
    }
    switch(which) {
    case MQTT_EVENT_BEFORE_CONNECT:
        clear_session();
        break;
    case MQTT_EVENT_ERROR:
    case MQTT_EVENT_DISCONNECTED:
        clear_session();
        atomic_store(&m.fault,true);
        break;
    case MQTT_EVENT_CONNECTED: {
        clear_session();
        if(e->session_present || m.session==UINT64_MAX) { atomic_store(&m.fault,true); break; }
        m.connected_at=now_ms();
        if(!room_buderus_bind(&m.boiler,m.cfg.controller_id,++m.session,m.connected_at)) {
            atomic_store(&m.fault,true); break;
        }
        esp_mqtt_topic_t list[SUB_N];
        for(unsigned i=0;i<SUB_N;i++) list[i]=(esp_mqtt_topic_t){.filter=m.subscribe[i],.qos=0};
        m.sub_id=esp_mqtt_client_subscribe_multiple(e->client,list,(int)SUB_N);
        if(m.sub_id<=0) atomic_store(&m.fault,true);
        break;
    }
    case MQTT_EVENT_SUBSCRIBED:
        if(m.sub_id<=0 || e->msg_id!=m.sub_id || e->data_len!=(int)SUB_N || !e->data) {
            atomic_store(&m.fault,true); break;
        }
        for(unsigned i=0;i<SUB_N;i++) {
            if(e->data[i]!=0) { atomic_store(&m.fault,true); return; }
        }
        atomic_store(&m.ready,true);
        break;
    case MQTT_EVENT_DATA:
        if(atomic_load(&m.ready) && e->current_data_offset==0 && e->data_len==e->total_data_len &&
           e->data_len>0 && e->data_len<=10 && e->topic && e->topic_len>0 && e->topic_len<=95 &&
           e->qos==0 && !e->dup && e->data) {
            (void)room_buderus_feed(&m.boiler,m.session,now_ms(),e->topic,(size_t)e->topic_len,
                                   e->data,(size_t)e->data_len,e->retain);
            sync_boiler();
        }
        break;
    case MQTT_USER_EVENT:
        publish_fresh(e->client);
        atomic_store(&m.tick_pending,false);
        break;
    default:
        break;
    }
}
static void pause_ms(unsigned delay) {
    TickType_t ticks=pdMS_TO_TICKS(delay);
    vTaskDelay(ticks?ticks:1);
}
static void owner(void *arg) {
    (void)arg;
    unsigned backoff=1000;
    for(;;) {
        if(!active()) { pause_ms(PERIOD_MS); continue; }
        clear_session();
        atomic_store(&m.retiring,false);
        atomic_store(&m.fault,false);
        atomic_store(&m.tick_pending,false);
        const esp_mqtt_client_config_t cfg={
            .broker.address={.hostname=m.cfg.hostname,.port=m.cfg.port,.transport=MQTT_TRANSPORT_OVER_SSL},
            .broker.verification={.certificate=m.cfg.ca_pem,.skip_cert_common_name_check=false},
            .credentials={.username=m.cfg.username,.client_id=m.cfg.client_id,.authentication={.password=m.cfg.password}},
            .session={.disable_clean_session=false,.keepalive=30,.protocol_ver=MQTT_PROTOCOL_V_3_1_1},
            .network={.timeout_ms=(int)NETWORK_TIMEOUT_MS,.disable_auto_reconnect=true},
            .task={.priority=4,.stack_size=7168},
            .buffer={.size=1152,.out_size=1152},.outbox={.limit=1152}
        };
        const uint64_t started=now_ms();
        bool qualified=false;
        esp_mqtt_client_handle_t c=esp_mqtt_client_init(&cfg);
        if(c && esp_mqtt_client_register_event(c,MQTT_EVENT_ANY,mqtt_event,NULL)==ESP_OK &&
           active() && esp_mqtt_client_start(c)==ESP_OK) {
            while(active()&&!atomic_load(&m.fault)) {
                if(atomic_load(&m.ready)) {
                    qualified=true;
                    bool idle=false;
                    if(atomic_compare_exchange_strong(&m.tick_pending,&idle,true)) {
                        esp_mqtt_event_t tick={.client=c,.event_id=MQTT_USER_EVENT};
                        if(esp_mqtt_dispatch_custom_event(c,&tick)!=ESP_OK)
                            atomic_store(&m.tick_pending,false);
                    }
                } else if(now_ms()-started>=CONNECT_LIMIT_MS) break;
                pause_ms(PERIOD_MS);
            }
        }
        atomic_store(&m.ready,false);
        atomic_store(&m.retiring,true);
        if(c && esp_mqtt_client_destroy(c)!=ESP_OK) {
            /* Can't prove callbacks joined: do not reclaim or start another. */
            portENTER_CRITICAL(&snapshot_lock);
            snapshot=(room_buderus){0};
            portEXIT_CRITICAL(&snapshot_lock);
            vTaskDelete(NULL);
            return;
        }
        clear_session();
        if(qualified) backoff=1000;
        pause_ms(backoff);
        if(backoff<16000) backoff*=2;
        else backoff=30000;
    }
}
bool room_mqtt_client_start(const room_mqtt_client_config *fixed,room_mqtt_client_gate online,
                           room_mqtt_client_gate authorized,room_mqtt_client_gate control_authorized) {
    if(!fixed || !online || !authorized || !fixed->port || !fixed->telemetry_acl_confirmed ||
       !host(fixed->hostname) || !visible(fixed->username,sizeof fixed->username,1) ||
       !visible(fixed->password,sizeof fixed->password,12) || !id(fixed->client_id,sizeof fixed->client_id) ||
       !id(fixed->controller_id,sizeof fixed->controller_id) || !memchr(fixed->ca_pem,0,sizeof fixed->ca_pem) ||
       strncmp(fixed->ca_pem,"-----BEGIN CERTIFICATE-----",27)!=0) return false;
    bool idle=false;
    if(!atomic_compare_exchange_strong(&launched,&idle,true)) return false;
    m.cfg=*fixed; m.online=online; m.authorized=authorized; m.control=control_authorized;
    if(!room_mqtt_expected_topic("aha",m.cfg.controller_id,ROOM_MQTT_INDOOR,m.command,sizeof m.command)) goto fail;
    int n=snprintf(m.generic,sizeof m.generic,"room/%s/measurements",m.cfg.client_id);
    if(n<=0 || (size_t)n>=sizeof m.generic) goto fail;
    for(unsigned i=0;i<SUB_N-2u;i++) {
        char *d=m.subscribe[i];
        n=snprintf(d,sizeof m.subscribe[i],"aha/%s/%s_%s/%s",m.cfg.controller_id,m.cfg.controller_id,
                   fields[i/2u],i%2u?"stat_t":"avty_t");
        if(n<=0 || (size_t)n>=sizeof m.subscribe[i]) goto fail;
    }
    n=snprintf(m.subscribe[SUB_N-2u],sizeof m.subscribe[0],"aha/%s/avty_t",m.cfg.controller_id);
    if(n<=0 || (size_t)n>=sizeof m.subscribe[0]) goto fail;
    n=snprintf(m.subscribe[SUB_N-1u],sizeof m.subscribe[0],"aha/%s/%s_OT/stat_t",m.cfg.controller_id,m.cfg.controller_id);
    if(n<=0 || (size_t)n>=sizeof m.subscribe[0]) goto fail;
    if(xTaskCreate(owner,"room_mqtt",4096,NULL,3,NULL)==pdPASS) return true;
fail:
    memset(&m.cfg,0,sizeof m.cfg);
    atomic_store(&launched,false);
    return false;
}
