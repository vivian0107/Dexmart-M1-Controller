#define _POSIX_C_SOURCE 200809L
#include "m1_motion.h"
#include "m1_battery.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef __unix__
#include <poll.h>
#include <time.h>
#include <unistd.h>
#endif

typedef struct {
    M1_Motion m;
    M1_Frame queue[128];
    unsigned head,tail,sends,enables,flushes,writes;
    int one_node_only;
    uint32_t now;
    uint16_t sw[4];
    int32_t target[4],velocity[4];
    uint32_t position[4];
    int64_t position_fraction[4];
    uint8_t mode[4],error[4],drop[4];
    uint8_t nmt[4];
    int drop_diagnostic;
    int drop_rated;
    uint32_t rated_current_ma;
    int16_t current_permille;
    int mismatch,abort_target,abort_units,ignore_target,stuck,no_standstill_bit,stdio_mode;
    unsigned unit_mismatch_node;
    char log[65536]; size_t log_size;
} Rig;
static uint32_t value(const uint8_t *p) {
    return (uint32_t)p[0]|((uint32_t)p[1]<<8)|((uint32_t)p[2]<<16)|((uint32_t)p[3]<<24);
}
static void put(uint8_t *p,uint32_t v) { unsigned i; for(i=0;i<4;++i) p[i]=(uint8_t)(v>>(8*i)); }
static int send_frame(void *user,const M1_Frame *f) {
    Rig *r=user;
    assert(m1_motion_frame_allowed(f)); assert(r->head-r->tail<128);
    if(r->one_node_only) {
        if(f->id==0) assert(f->data[1]==(unsigned)r->one_node_only);
        else assert(f->id==0x600u+(unsigned)r->one_node_only);
    }
    if(f->id==0 && f->data[0]==M1_NMT_START) {
        unsigned slot=f->data[1]-1u;
        assert(slot<4 && !(r->sw[slot]&4u) && !r->target[slot]);
    }
    if(f->id==0 && f->data[0]==M1_NMT_PRE_OPERATIONAL) {
        unsigned slot=f->data[1]-1u;
        assert(slot<4 && (r->sw[slot]&0x6fu)==0x40 && !r->velocity[slot]);
    }
    if(f->data[0]!=0x40) ++r->writes;
    r->queue[r->head++%128]=*f; ++r->sends;
    if(f->data[0]!=0x40 && f->data[1]==0x40 && f->data[2]==0x60 && f->data[4]==15) ++r->enables;
    return 1;
}
static void emit(void *user,const char *s) {
    Rig *r=user; size_t n=strlen(s);
    if(r->stdio_mode) { puts(s); fflush(stdout); }
    if(r->log_size+n+2>=sizeof(r->log)) r->log_size=0;
    memcpy(r->log+r->log_size,s,n); r->log_size+=n;
    r->log[r->log_size++]='\n'; r->log[r->log_size]=0;
}
static void flush(void *user) { Rig *r=user; r->tail=r->head; ++r->flushes; }
static void initialize(Rig *r) {
    unsigned i; memset(r,0,sizeof(*r)); for(i=0;i<4;++i) r->sw[i]=0x1240;
    r->rated_current_ma=23000; r->current_permille=-125;
    m1_motion_init(&r->m,send_frame,emit,flush,r); m1_motion_transport(&r->m,1);
}
static void reply(Rig *r,const M1_Frame *f) {
    if(f->id==0) {
        unsigned slot=f->data[1]-1u;
        if(slot<4 && !r->drop[slot])
            r->nmt[slot]=(uint8_t)(f->data[0]==M1_NMT_START?5:127);
        return;
    }
    unsigned node=(unsigned)(f->id-0x601),size=4;
    uint16_t index=(uint16_t)(f->data[1]|((uint16_t)f->data[2]<<8));
    if((r->drop_diagnostic && (index==0x3046 || index==0x6077 || index==0x6078 || index==0x6075)) ||
       (r->drop_rated && index==0x6075)) return;
    uint32_t v=value(f->data+4); M1_Frame answer=*f;
    if(node>3 || r->drop[node]) return;
    answer.id=(uint16_t)(0x581+node);
    if(f->data[0]!=0x40) {
        answer.data[0]=0x60;
        if(index==0x60ff) {
            if(r->abort_target && v) { answer.data[0]=0x80; put(answer.data+4,0x06090030); }
            else if(!r->ignore_target) { r->target[node]=(int32_t)v; if(!r->stuck && r->nmt[node]==5) r->velocity[node]=(int32_t)v; }
        }
        if(index==0x6060) r->mode[node]=(uint8_t)v;
        if(index==0x6040) {
            if(v==0) r->sw[node]=0x0240;
            if(v==6) r->sw[node]=0x0221;
            if(v==7) r->sw[node]=0x0223;
            if(v==15) r->sw[node]=0x0227;
            if(v==11) {
                if((r->sw[node]&0x6fu)!=0x40) r->sw[node]=0x0207;
                if(!r->stuck) r->velocity[node]=0;
            }
        }
    } else {
        switch(index) {
            case 0x303d: v=f->data[3]==11?(r->mismatch?4:5):0; size=2; break;
            case 0x60a9: v=r->unit_mismatch_node==node+1?0xfd010000u:0xfd010300u; break;
            case 0x60a8: v=0xfd010000u; break;
            case 0x608f: case 0x6090: v=f->data[3]==1?10000:1; break;
            case 0x6091: v=1; break;
            case 0x6092: v=f->data[3]==1?10000:1; break;
            case 0x6096: v=1; break;
            case 0x60ff: v=(uint32_t)r->target[node]; break;
            case 0x606b: v=r->nmt[node]==5?(uint32_t)r->target[node]:0; break;
            case 0x6040: v=0; size=2; break;
            case 0x607f: v=500000; break;
            case 0x6080: v=4000; break;
            case 0x6081: v=0; break;
            case 0x605a: v=2; size=2; break;
            case 0x605d: v=1; size=2; break;
            case 0x6086: case 0x1017: case 0x3045: v=0; size=2; break;
            case 0x303e: v=f->data[3]==1?3000:85; size=2; break;
            case 0x6083: case 0x6084: v=100; break;
            case 0x6085: v=200; break;
            case 0x6041: v=r->sw[node]|(r->velocity[node]==0 && !r->no_standstill_bit?0x1000u:0); size=2; break;
            case 0x6061: v=r->mode[node]; size=1; break;
            case 0x1001: v=r->error[node]; size=1; break;
            case 0x606c: v=(uint32_t)r->velocity[node]; break;
            case 0x6064: v=r->position[node]; break;
            case 0x3046: assert(f->data[3]==2); v=0; size=2; break;
            case 0x6075: v=r->rated_current_ma; break;
            case 0x6078: v=(uint16_t)r->current_permille; size=2; break;
            case 0x6077: v=0xfffdu; size=2; break;
            default: assert(0);
        }
        answer.data[0]=(uint8_t)(0x43|((4-size)<<2)); put(answer.data+4,v);
        if(r->abort_units && index==0x6090) { answer.data[0]=0x80; put(answer.data+4,0x06020000); }
    }
    m1_motion_receive(&r->m,&answer,r->now);
}
static void advance(Rig *r,unsigned ms) {
    unsigned i;
    for(i=0;i<ms;++i) {
        ++r->now;
        m1_motion_tick(&r->m,r->now);
        if(r->tail!=r->head) { M1_Frame f=r->queue[r->tail++%128]; reply(r,&f); }
        { unsigned slot;
          for(slot=0;slot<4;++slot) {
              r->position_fraction[slot]+=r->velocity[slot];
              r->position[slot]+=(uint32_t)(r->position_fraction[slot]/1000);
              r->position_fraction[slot]%=1000;
          }
        }
    }
}
static void input(Rig *r,const char *s) { while(*s) m1_motion_input(&r->m,(uint8_t)*s++); }
static void configure(Rig *r) {
    input(r,"M1M1 testlink 1 HELLO\n");
    input(r,"M1M1 testlink 2 CONFIG 1 2 1 -1 1 1 100 100 100 200 4244701952 1 1 1\n");
    assert(r->m.configured);
}
static void arm_rig(Rig *r) {
    configure(r); input(r,"M1M1 testlink 3 ARM\n"); advance(r,400);
    assert(r->m.state==M1_READY); assert(strstr(r->log,"cmd=ARM status=complete reason=ready"));
}
static void configure_four(Rig *r) {
    input(r,"M1M1 fourtest 1 HELLO\nM1M1 fourtest 2 CONFIG4 1 2 3 4 1 -1 -1 1 1 1 100 100 100 200 4244701952 1 1 1\n");
    assert(r->m.configured && r->m.config.motor_count==4);
}
static void tests(void) {
    {
        Rig diagnostic; unsigned s;
        initialize(&diagnostic); configure_four(&diagnostic);
        advance(&diagnostic,2200);
        assert(diagnostic.m.state==M1_OFF && !diagnostic.enables && !diagnostic.writes);
        for(s=0;s<4;++s) {
            assert(diagnostic.m.nodes[s].diagnostic_valid==15);
            assert(diagnostic.m.nodes[s].current_permille==-125);
            assert(diagnostic.m.nodes[s].rated_current_ma==23000);
            assert(diagnostic.m.nodes[s].torque_raw==-3);
            assert(diagnostic.m.nodes[s].alarm_code==0);
        }
        assert(strstr(diagnostic.log,"current_valid=1 current_raw=29")); /* |-125| * 23 A / 1000 -> 2.9 A */
        assert(strstr(diagnostic.log,"torque_valid=1 torque_raw=-3"));
        assert(strstr(diagnostic.log,"alarm_valid=1 alarm_code=0"));
        diagnostic.drop_diagnostic=1;
        advance(&diagnostic,3000);
        assert(diagnostic.m.state==M1_OFF && !diagnostic.enables);
        assert(strstr(diagnostic.log,"current_valid=0"));
        for(s=0;s<4;++s) assert(diagnostic.m.nodes[s].valid==15);
    }
    {
        Rig diagnostic; unsigned s;
        initialize(&diagnostic); configure_four(&diagnostic);
        diagnostic.current_permille=0; advance(&diagnostic,2200);
        assert(strstr(diagnostic.log,"current_valid=1 current_raw=0"));
        diagnostic.drop_rated=1; diagnostic.log_size=0; diagnostic.log[0]=0;
        advance(&diagnostic,3000);
        for(s=0;s<4;++s) {
            assert(diagnostic.now-diagnostic.m.nodes[s].diagnostic_at[0]<2500);
            assert(diagnostic.now-diagnostic.m.nodes[s].diagnostic_at[3]>2500);
            assert(diagnostic.m.nodes[s].valid==15);
        }
        assert(strstr(diagnostic.log,"current_valid=0"));
        assert(strstr(diagnostic.log,"torque_valid=1") && strstr(diagnostic.log,"alarm_valid=1"));
        assert(diagnostic.m.state==M1_OFF && !diagnostic.enables);
        initialize(&diagnostic); configure_four(&diagnostic);
        diagnostic.rated_current_ma=0; advance(&diagnostic,2200);
        assert(!strstr(diagnostic.log,"current_valid=1"));
        assert(strstr(diagnostic.log,"torque_valid=1") && strstr(diagnostic.log,"alarm_valid=1"));
        initialize(&diagnostic); configure_four(&diagnostic);
        diagnostic.rated_current_ma=UINT32_MAX; diagnostic.current_permille=INT16_MIN;
        advance(&diagnostic,2200);
        assert(!strstr(diagnostic.log,"current_valid=1")); /* Never wrap an unrepresentable 0.1 A value. */
        assert(diagnostic.m.state==M1_OFF && !diagnostic.enables);
    }
    {
        Rig quad; unsigned s;
        initialize(&quad); configure_four(&quad);
        input(&quad,"M1M1 fourtest 3 ARM\n"); advance(&quad,900);
        assert(quad.m.state==M1_READY && quad.enables==4);
        assert(strstr(quad.log,"left_rear=3 right_rear=4") && strstr(quad.log,"lrf=1 rrf=1"));
        input(&quad,"M1M1 fourtest 4 MOVE 0.1 0\n"); advance(&quad,100);
        assert(quad.target[0]>0 && quad.target[1]<0 && quad.target[2]<0 && quad.target[3]>0);
        assert(quad.target[0]==-quad.target[2] && quad.target[1]==-quad.target[3]);
        /* 30:1 requests ~130 rpm here; the fixture's 100 rpm cap still applies.
         * The old 10:1 conversion would only request ~43 rpm. */
        assert(quad.target[0]==100);
        input(&quad,"M1M1 fourtest 5 MOVE -0.1 0\n"); advance(&quad,100);
        assert(quad.target[0]<0 && quad.target[1]>0 && quad.target[2]>0 && quad.target[3]<0);
        input(&quad,"M1M1 fourtest 6 MOVE 0 0.2\n"); advance(&quad,100);
        assert(quad.target[0]<0 && quad.target[1]<0 && quad.target[2]>0 && quad.target[3]>0);
        input(&quad,"M1M1 fourtest 7 MOVE 0 -0.2\n"); advance(&quad,100);
        assert(quad.target[0]>0 && quad.target[1]>0 && quad.target[2]<0 && quad.target[3]<0);
        input(&quad,"M1M1 fourtest 8 STOP\n"); advance(&quad,500);
        assert(quad.m.state==M1_READY && strstr(quad.log,"seq=8 cmd=STOP status=complete"));
        input(&quad,"M1M1 fourtest 9 DISARM\n"); advance(&quad,600);
        assert(quad.m.state==M1_OFF);
        for(s=0;s<4;++s) assert(!quad.velocity[s] && (quad.sw[s]&0x6f)==0x40);
        for(s=0;s<4;++s) {
            unsigned j;
            initialize(&quad); configure_four(&quad);
            input(&quad,"M1M1 fourtest 3 ARM\n"); advance(&quad,900);
            input(&quad,"M1M1 fourtest 4 MOVE 0.1 0\n"); advance(&quad,100);
            quad.drop[s]=1; advance(&quad,600);
            assert(quad.m.state==M1_FAULT);
            for(j=0;j<4;++j) if(j!=s) assert(!quad.velocity[j]);
            quad.drop[s]=0; advance(&quad,200);
            input(&quad,"M1M1 fourtest 5 MOVE 0.1 0\n");
            assert(quad.m.state==M1_FAULT && strstr(quad.log,"seq=5 cmd=MOVE status=rejected"));
        }
        initialize(&quad); configure_four(&quad); quad.unit_mismatch_node=4;
        input(&quad,"M1M1 fourtest 3 ARM\n"); advance(&quad,900);
        assert(quad.m.state==M1_FAULT && !quad.enables && strstr(quad.log,"configuration_mismatch"));
        initialize(&quad);
        input(&quad,"M1M1 fourtest 1 HELLO\nM1M1 fourtest 2 CONFIG4 1 2 3 3 1 -1 1 -1 1 1 100 100 100 200 4244701952 1 1 1\n");
        assert(!quad.m.configured && !quad.enables);
        initialize(&quad); configure_four(&quad);
        input(&quad,"M1M1 fourtest 3 ARM\n"); advance(&quad,900);
        quad.log_size=0; quad.log[0]=0;
        for(s=0;s<20;++s) {
            char command[80]; unsigned node,field; const uint32_t issued=quad.now;
            snprintf(command,sizeof(command),"M1M1 fourtest %u MOVE 0.1 0\n",s+4);
            input(&quad,command); advance(&quad,50);
            assert(quad.m.state==M1_READY && !quad.m.operation);
            for(node=0;node<4;++node) for(field=0;field<4;++field) assert(quad.m.nodes[node].at[field]>=issued);
        }
        {
            unsigned reports=0; const char* at=quad.log;
            while((at=strstr(at,"M1M1 STATE "))!=NULL) { ++reports; ++at; }
            assert(reports<=11 && quad.log_size<11520); /* 115200 8N1 byte budget for one second. */
        }
        input(&quad,"M1M1 fourtest 24 DISARM\n"); advance(&quad,600);
        assert(quad.m.state==M1_OFF);
    }
    Rig r; unsigned n;
    initialize(&r); advance(&r,2000); assert(r.sends==0);
    input(&r,"ACTIVATE\nMOVE 1 0\n"); assert(r.sends==0);
    input(&r,"M1M1 testlink 1 HELLO\nM1M1 testlink 2 CONFIG 1 2 1 -1 1 1 100 100 100 200 4244701952 1 1 0\n");
    assert(!r.m.configured); assert(strstr(r.log,"commissioning_required"));

    initialize(&r); arm_rig(&r); advance(&r,1000); assert(r.m.state==M1_READY); /* stationary idle */
    input(&r,"M1M1 testlink 4 MOVE 0.1 0\n"); advance(&r,50);
    assert(r.target[0]>0 && r.target[1]<0);
    assert(strstr(r.log,"cmd=MOVE status=complete reason=targets_written"));
    input(&r,"M1M1 testlink 5 MOVE -0.1 0\n"); advance(&r,50);
    assert(r.target[0]<0 && r.target[1]>0);
    input(&r,"M1M1 testlink 6 MOVE 0 0.2\n"); advance(&r,50);
    assert(r.target[0]<0 && r.target[1]<0); /* left turn, mirrored right motor */
    input(&r,"M1M1 testlink 7 MOVE 0 -0.2\n"); advance(&r,50);
    assert(r.target[0]>0 && r.target[1]>0);
    n=r.sends; input(&r,"M1M1 testlink 7 MOVE 0.1 0\nM1M1 oldlink1 100 MOVE 0.1 0\n");
    assert(r.sends==n); assert(strstr(r.log,"stale_request"));
    input(&r,"M1M1 testlink 8 STOP\n"); advance(&r,500);
    assert(r.m.state==M1_READY && !r.target[0] && !r.target[1]);
    assert(strstr(r.log,"cmd=STOP status=complete reason=standstill_feedback"));
    input(&r,"M1M1 testlink 9 MOVE nan 0\n"); assert(strstr(r.log,"invalid_velocity"));
    input(&r,"M1M1 testlink 10 MOVE 0.1 0\n"); advance(&r,600);
    assert(r.m.state==M1_FAULT); assert(strstr(r.log,"command_timeout"));
    advance(&r,50); assert(!r.velocity[0] && !r.velocity[1]);
    input(&r,"M1M1 testlink 11 MOVE 0.1 0\n"); assert(strstr(r.log,"not_ready"));
    input(&r,"M1M1 testlink 12 DISARM\n"); advance(&r,600); assert(r.m.state==M1_OFF);

    initialize(&r); configure(&r); r.mismatch=1;
    input(&r,"M1M1 testlink 3 ARM\n"); advance(&r,500);
    assert(r.m.state==M1_FAULT && !r.enables); assert(strstr(r.log,"configuration_mismatch"));

    initialize(&r); arm_rig(&r); r.abort_target=1;
    input(&r,"M1M1 testlink 4 MOVE 0.1 0\n"); advance(&r,100);
    assert(r.m.state==M1_FAULT && strstr(r.log,"cmd=MOVE status=failed reason=sdo_abort"));

    initialize(&r); arm_rig(&r); r.drop[1]=1;
    input(&r,"M1M1 testlink 4 MOVE 0.1 0\n"); advance(&r,300);
    assert(r.m.state==M1_FAULT && strstr(r.log,"sdo_timeout"));
    assert(!strstr(r.log,"cmd=MOVE status=complete"));

    initialize(&r); arm_rig(&r);
    input(&r,"M1M1 testlink 4 MOVE 0.1 0\n"); advance(&r,50); r.stuck=1;
    input(&r,"M1M1 testlink 5 STOP\n"); advance(&r,3100);
    assert(r.m.state==M1_FAULT && strstr(r.log,"cmd=STOP status=failed"));
    assert(!strstr(r.log,"cmd=STOP status=complete"));

    initialize(&r); arm_rig(&r);
    input(&r,"M1M1 testlink 4 MOVE 0.1 0\nM1M1 testlink 5 ESTOP\n"); advance(&r,600);
    assert(r.m.state==M1_OFF && !r.target[0] && !r.target[1]);
    assert(strstr(r.log,"superseded_by_stop"));
    m1_motion_transport(&r.m,0); assert(r.m.state==M1_FAULT);

    initialize(&r); arm_rig(&r); m1_motion_input_lost(&r.m);
    assert(r.m.state==M1_FAULT && strstr(r.log,"uart_input_lost"));

    initialize(&r); arm_rig(&r);
    input(&r,"M1M1 testlink 4 MOVE 0.1 0\n"); advance(&r,40);
    input(&r,"M1M1 newlink1 1 HELLO\n"); advance(&r,600);
    assert(r.m.state==M1_OFF && !r.m.configured && !r.velocity[0] && !r.velocity[1]);
    assert(strstr(r.log,"session=newlink1 seq=1 cmd=HELLO status=complete reason=session_open"));
    input(&r,"M1M1 testlink 99 MOVE 0.1 0\n"); assert(r.m.state==M1_OFF);

    /* Real single-node path: no node 2 replies or virtual healthy second motor. */
    initialize(&r); r.one_node_only=1; r.drop[1]=1;
    input(&r,"M1M1 bench001 1 HELLO\nM1M1 bench001 2 INSPECT 1\n"); advance(&r,400);
    assert(!r.m.configured && !r.writes && !r.enables);
    assert(strstr(r.log,"cmd=INSPECT status=complete reason=inspected"));
    assert(strstr(r.log,"index=24745 sub=0 size=4 value=4244701952"));
    input(&r,"M1M1 bench001 3 BENCH_CONFIG 1 0 0 100 100 200 4244701952 1 1 0\n");
    input(&r,"M1M1 bench001 4 ARM\n"); advance(&r,400);
    assert(r.m.state==M1_READY && r.enables==1);
    input(&r,"M1M1 bench001 5 RPM 1\n");
    assert(strstr(r.log,"bench_units_or_ready_required")); assert(!r.target[0]);
    input(&r,"M1M1 bench001 6 DISARM\n"); advance(&r,500); assert(r.m.state==M1_OFF);

    initialize(&r); r.one_node_only=1; r.drop[1]=1;
    input(&r,"M1M1 bench001 1 HELLO\nM1M1 bench001 2 BENCH_CONFIG 1 1 1 100 100 200 4244701952 1 1 1\n");
    input(&r,"M1M1 bench001 3 ARM\n"); advance(&r,400); assert(r.m.state==M1_READY);
    input(&r,"M1M1 bench001 4 RPM 11\n"); assert(strstr(r.log,"invalid_bench_rpm"));
    input(&r,"M1M1 bench001 5 MOVE 0.1 0\n"); assert(!r.target[0]);
    for(n=0;n<23;++n) {
        char command[80];
        snprintf(command,sizeof(command),"M1M1 bench001 %u RPM 10\n",6+n);
        input(&r,command); advance(&r,100);
    }
    advance(&r,500);
    assert(r.m.state==M1_OFF && !r.velocity[0]);
    assert(strstr(r.log,"cmd=BENCH_END status=complete reason=standstill_feedback"));

    /* A higher single-motor ceiling needs an explicit disabled-state command.
     * The hard 4000 rpm ceiling and absolute run deadline remain independent. */
    initialize(&r); r.one_node_only=1; r.drop[1]=1;
    input(&r,"M1M1 fasttest 1 HELLO\nM1M1 fasttest 2 BENCH_CONFIG 1 1 1 100 100 200 4244701952 1 1 1\n");
    assert(r.m.config.limit_rpm==10);
    input(&r,"M1M1 fasttest 3 BENCH_LIMIT 4001\nM1M1 fasttest 4 BENCH_LIMIT nan\nM1M1 fasttest 5 BENCH_LIMIT 4000 junk\n");
    assert(r.m.config.limit_rpm==10);
    input(&r,"M1M1 fasttest 6 BENCH_LIMIT 4000\n");
    assert(r.m.config.limit_rpm==4000 && !r.enables && !r.writes);
    input(&r,"M1M1 fasttest 7 ARM\n"); advance(&r,400);
    assert(r.m.state==M1_READY);
    input(&r,"M1M1 fasttest 8 BENCH_LIMIT 30\n");
    assert(r.m.config.limit_rpm==4000 && strstr(r.log,"seq=8 cmd=BENCH_LIMIT status=rejected"));
    input(&r,"M1M1 fasttest 9 RPM 4001\n"); assert(!r.target[0]);
    for(n=0;n<23;++n) {
        char command[80];
        snprintf(command,sizeof(command),"M1M1 fasttest %u RPM -4000\n",10+n);
        input(&r,command); advance(&r,100);
        if(n==0) assert(r.target[0]==-4000 && r.velocity[0]==-4000);
    }
    advance(&r,500);
    assert(r.m.state==M1_OFF && !r.velocity[0]);
    assert(strstr(r.log,"cmd=BENCH_END status=complete reason=standstill_feedback"));
    input(&r,"M1M1 resettest 1 HELLO\n"); advance(&r,500);
    input(&r,"M1M1 resettest 2 BENCH_CONFIG 1 0 0 100 100 200 4244701952 1 1 0\nM1M1 resettest 3 BENCH_LIMIT 4000\n");
    assert(r.m.config.limit_rpm==10 && strstr(r.log,"cmd=BENCH_LIMIT status=rejected"));

    initialize(&r); r.one_node_only=1; r.drop[0]=1;
    input(&r,"M1M1 bench001 1 HELLO\nM1M1 bench001 2 INSPECT 1\n"); advance(&r,500);
    assert(!r.writes && !r.enables && !r.m.configured);
    assert(strstr(r.log,"cmd=INSPECT status=failed reason=sdo_timeout"));

    initialize(&r); r.one_node_only=1;
    input(&r,"M1M1 bench001 1 HELLO\nM1M1 bench001 2 BENCH_CONFIG 1 0 0 100 100 200 4244701952 1 1 0\n");
    input(&r,"M1M1 bench001 3 ARM\n"); advance(&r,2900);
    assert(r.enables==1 && r.m.state==M1_OFF && !r.target[0]);

    /* Unit discovery stays read-only, including unsupported objects and timeouts. */
    initialize(&r); r.one_node_only=2; r.drop[0]=1; r.abort_units=1;
    input(&r,"M1M1 bench002 1 HELLO\nM1M1 bench002 2 UNITS 2\n"); advance(&r,400);
    assert(!r.writes && !r.enables && !r.m.configured && r.m.state==M1_OFF);
    assert(strstr(r.log,"cmd=UNITS status=complete reason=inspected"));
    assert(strstr(r.log,"READ_ERROR session=bench002 seq=2 index=24720 sub=1 abort=100794368"));
    assert(strstr(r.log,"index=24722 sub=2 size=4 value=1")); /* Continues after abort. */
    initialize(&r); r.one_node_only=2; r.drop[1]=1;
    input(&r,"M1M1 bench002 1 HELLO\nM1M1 bench002 2 UNITS 2\n"); advance(&r,500);
    assert(!r.writes && !r.enables && !r.m.configured && r.m.state==M1_OFF);
    assert(strstr(r.log,"cmd=UNITS status=failed reason=sdo_timeout"));

    initialize(&r); r.one_node_only=2;
    input(&r,"M1M1 bench002 1 HELLO\nM1M1 bench002 2 LIMITS 2\n"); advance(&r,400);
    assert(!r.writes && !r.enables && !r.m.configured && r.m.state==M1_OFF);
    assert(strstr(r.log,"cmd=LIMITS status=complete reason=inspected"));
    assert(strstr(r.log,"index=24703 sub=0 size=4 value=500000"));
    input(&r,"M1M1 bench002 3 READ 2 24703 0 4\n"); advance(&r,400);
    assert(!r.writes && !r.enables && !r.m.configured);
    assert(strstr(r.log,"cmd=READ status=complete reason=inspected"));
    input(&r,"M1M1 bench002 4 READ 2 24703 0 0\n");
    assert(strstr(r.log,"cmd=READ status=rejected reason=invalid_inspection"));

    /* The commissioned bench drive now has CAN node 2; UART SubID 17 is unrelated. */
    initialize(&r); r.one_node_only=2; r.drop[0]=1;
    input(&r,"M1M1 bench002 1 HELLO\nM1M1 bench002 2 INSPECT 2\n"); advance(&r,400);
    assert(!r.writes && !r.m.configured);
    assert(strstr(r.log,"cmd=INSPECT status=complete reason=inspected"));
    input(&r,"M1M1 bench002 3 BENCH_CONFIG 2 1 1 100 100 200 4244701952 1 1 1\n");
    input(&r,"M1M1 bench002 4 ARM\n"); advance(&r,400); assert(r.m.state==M1_READY);
    assert(r.nmt[1]==5 && !r.nmt[0]);
    assert(strstr(r.log,"node=2 command=1 status=sent"));
    input(&r,"M1M1 bench002 5 RPM -10\n"); advance(&r,100);
    assert(r.target[1]==-10 && r.velocity[1]==-10 && !r.target[0]);
    assert(strstr(r.log,"index=24831 sub=0 size=4 value=4294967286"));
    assert(strstr(r.log,"index=24683 sub=0 size=4 value=4294967286"));
    input(&r,"M1M1 bench002 6 STOP\n"); advance(&r,400);
    assert(r.m.state==M1_READY && !r.velocity[1]);
    input(&r,"M1M1 bench002 7 RPM 10\n"); advance(&r,100);
    assert(r.target[1]==10 && r.velocity[1]==10 && !r.target[0]);
    input(&r,"M1M1 bench002 8 DISARM\n"); advance(&r,500);
    assert(r.m.state==M1_OFF && !r.velocity[1] && !r.target[1]);
    assert(r.nmt[1]==127 && !r.nmt[0]);
    assert(strstr(r.log,"node=2 command=128 status=sent"));

    { M1_Frame f={0,2,{1,2,0,0,0,0,0,0}};
      assert(m1_motion_frame_allowed(&f));
      f.data[1]=0; assert(!m1_motion_frame_allowed(&f));
      f.data[1]=2; f.data[0]=129; assert(!m1_motion_frame_allowed(&f));
      f.data[0]=128; assert(m1_motion_frame_allowed(&f)); }

    initialize(&r); r.one_node_only=2;
    input(&r,"M1M1 bench002 1 HELLO\nM1M1 bench002 2 BENCH_CONFIG 2 500 3 100 100 200 4244701952 1 1 1\n");
    input(&r,"M1M1 bench002 3 ARM\n"); advance(&r,400);
    r.stuck=1;
    input(&r,"M1M1 bench002 4 RPM 1\n"); advance(&r,100);
    assert(r.target[1]==166 && !r.velocity[1]);
    assert(strstr(r.log,"index=24831 sub=0 size=4 value=166"));
    assert(strstr(r.log,"index=24683 sub=0 size=4 value=166"));
    assert(strstr(r.log,"cmd=RPM status=complete reason=targets_written"));

    initialize(&r); r.one_node_only=2;
    input(&r,"M1M1 bench002 1 HELLO\nM1M1 bench002 2 BENCH_CONFIG 2 500 3 100 100 200 4244701952 1 1 1\n");
    input(&r,"M1M1 bench002 3 ARM\n"); advance(&r,400);
    r.ignore_target=1;
    input(&r,"M1M1 bench002 4 RPM 1\n"); advance(&r,100);
    assert(strstr(r.log,"cmd=RPM status=failed reason=target_readback_mismatch"));
    assert(!strstr(r.log,"cmd=RPM status=complete"));
    /* Real M1 can report disabled 0x0340 with PV bit 12 clear. A new host
     * session must recover without enabling or requiring that optional bit. */
    initialize(&r); r.one_node_only=2; r.no_standstill_bit=1; r.sw[1]=0x0340;
    input(&r,"M1M1 bench002 1 HELLO\nM1M1 bench002 2 BENCH_CONFIG 2 0 0 100 100 200 4244701952 1 1 0\n");
    r.m.state=M1_FAULT;
    input(&r,"M1M1 recover2 1 HELLO\n"); advance(&r,600);
    assert(r.m.state==M1_OFF && !r.m.configured && !r.enables);
    assert(strstr(r.log,"session=recover2 seq=1 cmd=HELLO status=complete reason=session_open"));

    /* Disabled alone is not standstill: a coasting velocity must still block
     * successful cleanup, even when bit 12 is absent. */
    initialize(&r); r.one_node_only=2; r.no_standstill_bit=1; r.sw[1]=0x0340;
    r.stuck=1; r.velocity[1]=5;
    input(&r,"M1M1 bench002 1 HELLO\nM1M1 bench002 2 BENCH_CONFIG 2 0 0 100 100 200 4244701952 1 1 0\n");
    r.m.state=M1_FAULT;
    input(&r,"M1M1 recover2 1 HELLO\n"); advance(&r,3100);
    assert(r.m.state==M1_FAULT && !r.enables);
    assert(strstr(r.log,"session=recover2 seq=1 cmd=HELLO status=failed reason=standstill_unconfirmed"));
    assert(!strstr(r.log,"session=recover2 seq=1 cmd=HELLO status=complete"));
    puts("M1 motion: differential commands, admission, ACKs, stop feedback, timeout and failures passed");
}
int main(int argc,char **argv) {
#ifdef __unix__
    if(argc==2 && (!strcmp(argv[1],"--stdio") || !strcmp(argv[1],"--stdio-battery") || !strcmp(argv[1],"--stdio-stuck"))) {
        Rig r; struct timespec start,now;
        uint32_t battery_at=0,battery_seq=0;
        const int battery_enabled=!strcmp(argv[1],"--stdio-battery");
        initialize(&r); r.stdio_mode=1; r.stuck=!strcmp(argv[1],"--stdio-stuck"); clock_gettime(CLOCK_MONOTONIC,&start);
        for(;;) {
            struct pollfd fd={STDIN_FILENO,POLLIN,0}; unsigned char bytes[512]; ssize_t n,i;
            (void)poll(&fd,1,1);
            clock_gettime(CLOCK_MONOTONIC,&now);
            { uint32_t t=(uint32_t)((now.tv_sec-start.tv_sec)*1000+(now.tv_nsec-start.tv_nsec)/1000000);
              if(t>r.now) advance(&r,t-r.now); }
            if(battery_enabled && r.now-battery_at>=500) {
                const M1_BatteryConfig config={180000,10000,54000,1}; /* simulator only */
                M1_BatterySample sample=m1_battery_convert(&config,3135,1500,1650,r.now);
                char line[220];
                m1_battery_format(&sample,"M1M1",r.m.session,++battery_seq,r.now,line,sizeof(line));
                emit(&r,line); battery_at=r.now;
            }
            if(fd.revents&(POLLIN|POLLHUP)) {
                n=read(STDIN_FILENO,bytes,sizeof(bytes)); if(n<=0) return 0;
                for(i=0;i<n;++i) m1_motion_input(&r.m,bytes[i]);
            }
        }
    }
#else
    (void)argc; (void)argv;
#endif
    tests(); return 0;
}
