#include "m1_motion.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SDO_MS 100u
#define FRESH_MS 400u
#define COMMAND_MS 500u
#define OPERATION_MS 3000u
#define BENCH_MAX_MS 2000u
#define MAX_VEHICLE_MPS 9.166667 /* 33 km/h, rounded to the six-decimal wire format. */
#define CHECK_STANDSTILL_OR_DISABLED 2u
#define CHECK_DIAGNOSTIC 3u
#define DIAGNOSTIC_SDO_MS 40u
#define DIAGNOSTIC_FRESH_MS 2500u
#define DIAGNOSTIC_RETRY_MS 5000u
static unsigned drive_count(const M1_Motion *m) { return m->bench?1u:(m->config.motor_count==4?4u:2u); }
static int due(uint32_t now, uint32_t deadline) { return now-deadline<0x80000000u; }
static const char *state_name(M1_MotionState s) {
    static const char *names[]={"off","arming","ready","stopping","fault"};
    return names[(unsigned)s];
}
static void output(M1_Motion *m, const char *line) { if(m->emit) m->emit(m->user,line); }
static void ack_to(M1_Motion *m, const char *session, uint32_t seq, const char *verb,
                   const char *status, const char *reason) {
    char line[180];
    snprintf(line,sizeof(line),"M1M1 ACK session=%s seq=%lu cmd=%s status=%s reason=%s",
             session,(unsigned long)seq,verb,status,reason); output(m,line);
}
static void ack(M1_Motion *m, const char *status, const char *reason) {
    ack_to(m,m->session,m->operation_sequence,m->verb,status,reason);
}
static int fresh(const M1_Motion *m, unsigned slot) {
    unsigned i;
    if(!m->link_ok || m->nodes[slot].valid!=15) return 0;
    for(i=0;i<4;++i) if(m->now-m->nodes[slot].at[i]>FRESH_MS) return 0;
    return 1;
}
static int healthy(const M1_Motion *m, unsigned s) {
    return fresh(m,s) && !m->nodes[s].error && !(m->nodes[s].sw&8u);
}
static int ready(const M1_Motion *m, unsigned s) {
    return healthy(m,s) && m->nodes[s].mode==3 &&
           (m->nodes[s].sw&0x026fu)==0x0227u;
}
static int all_ready(const M1_Motion *m) {
    unsigned s; for(s=0;s<drive_count(m);++s) if(!ready(m,s)) return 0;
    return 1;
}
static void report(M1_Motion *m) {
    char line[640];
    snprintf(line,sizeof(line),"M1M1 STATE session=%s seq=%lu state=%s configured=%u reason=%s left=%u right=%u lf=%d rf=%d lh=%d rh=%d lsw=%u rsw=%u lm=%u rm=%u le=%u re=%u lv=%ld rv=%ld",
        m->session[0]?m->session:"none",(unsigned long)++m->sequence,state_name(m->state),m->configured,
        m->reason[0]?m->reason:"ok",m->config.nodes[0],m->config.nodes[1],fresh(m,0),fresh(m,1),healthy(m,0),healthy(m,1),
        m->nodes[0].sw,m->nodes[1].sw,m->nodes[0].mode,m->nodes[1].mode,m->nodes[0].error,m->nodes[1].error,
        (long)m->nodes[0].velocity,(long)m->nodes[1].velocity);
    if(m->config.motor_count==4) {
        size_t used=strlen(line);
        snprintf(line+used,sizeof(line)-used," left_rear=%u right_rear=%u lrf=%d rrf=%d lrh=%d rrh=%d lrsw=%u rrsw=%u lrm=%u rrm=%u lre=%u rre=%u lrv=%ld rrv=%ld",
            m->config.nodes[2],m->config.nodes[3],fresh(m,2),fresh(m,3),healthy(m,2),healthy(m,3),
            m->nodes[2].sw,m->nodes[3].sw,m->nodes[2].mode,m->nodes[3].mode,m->nodes[2].error,m->nodes[3].error,
            (long)m->nodes[2].velocity,(long)m->nodes[3].velocity);
    }
    output(m,line);
}
/* Diagnostics have separate leases and never renew motion feedback. */
static unsigned diagnostic_field(const M1_MotionOp *o) {
    if(o->index==0x6078 && !o->sub) return 0;
    if(o->index==0x6077 && !o->sub) return 1;
    if(o->index==0x6075 && !o->sub) return 3;
    return 2; /* 3046:02, M1 alarm (manual pages 44 and 63). */
}
static void report_diagnostic(M1_Motion *m) {
    const unsigned slot=m->diagnostic_report_slot++%drive_count(m);
    const M1_MotionNode *n=&m->nodes[slot];
    unsigned i,valid[4]; uint32_t age[4],current_raw=0; char line[360];
    for(i=0;i<4;++i) {
        age[i]=m->now-n->diagnostic_at[i];
        valid[i]=m->link_ok && (n->diagnostic_valid&(1u<<i)) && age[i]<=DIAGNOSTIC_FRESH_MS;
    }
    /* Keep the existing unsigned 0.1 A wire contract: current is magnitude.
     * 6078 is signed per mille of 6075 (mA), per manual page 144. Both
     * independent measurements must be fresh; never assume rated current. */
    valid[0]=valid[0] && valid[3] && n->rated_current_ma>0;
    if(valid[0]) {
        const uint32_t magnitude=n->current_permille<0?
            (uint32_t)(-(int32_t)n->current_permille):(uint32_t)n->current_permille;
        const uint64_t deciamp=((uint64_t)magnitude*n->rated_current_ma+50000u)/100000u;
        if(deciamp>UINT16_MAX) valid[0]=0;
        else current_raw=(uint32_t)deciamp;
    }
    if(age[3]>age[0]) age[0]=age[3];
    snprintf(line,sizeof(line),"M1M1 DRIVE session=%s seq=%lu node=%u current_valid=%u current_raw=%u current_age_ms=%lu torque_valid=%u torque_raw=%d torque_age_ms=%lu alarm_valid=%u alarm_code=%u alarm_age_ms=%lu",
        m->session,(unsigned long)++m->diagnostic_sequence,m->config.nodes[slot],
        valid[0],(unsigned)current_raw,(unsigned long)age[0],valid[1],(int)n->torque_raw,(unsigned long)age[1],
        valid[2],n->alarm_code,(unsigned long)age[2]);
    output(m,line);
}
static int next_diagnostic(M1_Motion *m, M1_MotionOp *op) {
    static const uint16_t indices[]={0x6075,0x6078,0x6077,0x3046};
    static const uint8_t subs[]={0,0,0,2};
    const unsigned count=drive_count(m); unsigned attempt;
    for(attempt=0;attempt<4*count;++attempt) {
        const unsigned cursor=m->diagnostic_cursor++%(4*count),query=cursor/count,slot=cursor%count;
        const unsigned field=query==0?3:query-1;
        const M1_MotionNode *n=&m->nodes[slot];
        if(n->diagnostic_retry[field] && !due(m->now,n->diagnostic_retry[field])) continue;
        *op=(M1_MotionOp){.index=indices[query],.node=(uint8_t)slot,
            .sub=subs[query],.size=(uint8_t)(query==0?4:2),.check=CHECK_DIAGNOSTIC};
        return 1;
    }
    return 0;
}
static void diagnostic_failed(M1_Motion *m) {
    M1_MotionNode *n=&m->nodes[m->current.node];
    const unsigned field=diagnostic_field(&m->current);
    n->diagnostic_valid&=(uint8_t)~(1u<<field);
    n->diagnostic_retry[field]=m->now+DIAGNOSTIC_RETRY_MS;
    m->pending=0;
    /* Other object indices correlate independently; late diagnostic replies
     * cannot satisfy core reads. Retry this object only after five seconds. */
    m->quiet_until=m->now+2;
    if(m->operation && m->pending_operation) ++m->cursor;
}
static void cancel_pending(M1_Motion *m) {
    if(m->flush) m->flush(m->user);
    m->pending=0; m->count=m->cursor=0; m->stop_refresh_remaining=0;
    /* SDO has no transaction ID. Quarantine aborted exchanges before reuse. */
    m->quiet_until=m->now+2*SDO_MS;
}
static void best_effort_stop(M1_Motion *m) {
    unsigned i; M1_Frame f;
    if(!m->configured || !m->send || m->inspecting) return;
    for(i=0;i<drive_count(m);++i) {
        (void)m1_sdo_write(m->config.nodes[i],0x6040,0,M1_CW_QUICK_STOP,2,&f); (void)m->send(m->user,&f);
    }
    for(i=0;i<drive_count(m);++i) {
        (void)m1_sdo_write(m->config.nodes[i],0x60ff,0,0,4,&f); (void)m->send(m->user,&f);
    }
}
static void fail(M1_Motion *m, const char *reason) {
    if(m->operation) ack(m,"failed",reason);
    m->operation=0; m->moving=0; m->state=M1_FAULT;
    snprintf(m->reason,sizeof(m->reason),"%s",reason);
    cancel_pending(m);
    if(m->inspecting) { m->configured=0; m->inspecting=0; m->state=M1_OFF; }
    else best_effort_stop(m);
    report(m);
}
static void add(M1_Motion *m, unsigned slot, uint16_t index, uint8_t sub,
                 uint8_t size, int write, uint32_t value, uint32_t mask, uint8_t check) {
    M1_MotionOp *o=&m->ops[m->count++];
    o->node=(uint8_t)slot; o->index=index; o->sub=sub; o->size=size;
    o->write=(uint8_t)write; o->value=value; o->mask=mask; o->check=check;
}
static void pair_write(M1_Motion *m, uint16_t index, uint32_t value, uint8_t size) {
    unsigned i; for(i=0;i<drive_count(m);++i) add(m,i,index,0,size,1,value,0,0);
}
static void pair_nmt(M1_Motion *m, M1_NmtCommand command) {
    unsigned i;
    /* Index zero is an internal queue marker, never an SDO request. */
    for(i=0;i<drive_count(m);++i) add(m,i,0,0,0,1,(uint32_t)command,0,0);
}
static void pair_state(M1_Motion *m, uint16_t expected) {
    unsigned i; for(i=0;i<drive_count(m);++i) add(m,i,0x6041,0,2,0,expected,0x006f,1);
}
static void sample_ops(M1_Motion *m) {
    unsigned s;
    for(s=0;s<drive_count(m);++s) {
        add(m,s,0x6041,0,2,0,0,0,0); add(m,s,0x6061,0,1,0,0,0,0);
        add(m,s,0x1001,0,1,0,0,0,0); add(m,s,0x606c,0,4,0,0,0,0);
    }
}
static M1_MotionOp feedback_op(const M1_Motion *m, unsigned cursor) {
    static const uint16_t indices[]={0x6041,0x6061,0x1001,0x606c};
    static const uint8_t sizes[]={2,1,1,4};
    const unsigned count=drive_count(m), c=cursor%(4*count), field=c/count;
    return (M1_MotionOp){indices[field],(uint8_t)(c%count),0,sizes[field],0,0,0,0};
}
static void begin(M1_Motion *m, uint32_t sequence, const char *verb) {
    m->operation=1; m->operation_sequence=sequence;
    snprintf(m->verb,sizeof(m->verb),"%s",verb);
    m->operation_at=m->now; m->count=m->cursor=0; m->stop_refresh_remaining=0;
    ack(m,"accepted","pending");
}
static void arm(M1_Motion *m, uint32_t seq) {
    unsigned s;
    begin(m,seq,"ARM"); m->state=M1_ARMING; m->bench_run=0;
    for(s=0;s<drive_count(m);++s) {
        add(m,s,0x303d,0x0b,2,0,5,0xffff,1);
        add(m,s,0x60a9,0,4,0,m->config.si_velocity,0xffffffffu,1);
        add(m,s,0x6096,1,4,0,m->config.factor_num,0xffffffffu,1);
        add(m,s,0x6096,2,4,0,m->config.factor_den,0xffffffffu,1);
        add(m,s,0x1001,0,1,0,0,0xff,1);
        /* Explicitly start from disabled and stationary, never reset faults. */
        add(m,s,0x6041,0,2,0,0x0040,0x006f,1);
        add(m,s,0x606c,0,4,0,0,0xffffffffu,1);
    }
    pair_write(m,0x60ff,0,4);
    /* SDO replies and the CiA402 statusword do not establish the CANopen
     * network state. Start only the selected, disabled, zero-target nodes. */
    pair_nmt(m,M1_NMT_START);
    pair_write(m,0x6083,m->config.accel,4);
    pair_write(m,0x6084,m->config.decel,4);
    pair_write(m,0x6085,m->config.quick_decel,4);
    pair_write(m,0x6060,3,1);
    for(s=0;s<drive_count(m);++s) add(m,s,0x6061,0,1,0,3,0xff,1);
    pair_write(m,0x6040,M1_CW_SHUTDOWN,2); pair_state(m,0x0021);
    pair_write(m,0x6040,M1_CW_SWITCH_ON,2); pair_state(m,0x0023);
    pair_write(m,0x6040,M1_CW_ENABLE_OPERATION,2); pair_state(m,0x0027);
    sample_ops(m);
}
static void stop(M1_Motion *m, uint32_t seq, const char *verb, int disable) {
    unsigned s;
    if(m->operation) ack(m,"failed","superseded_by_stop");
    cancel_pending(m); begin(m,seq,verb); m->state=M1_STOPPING;
    m->stopping_disable=(uint8_t)disable;
    pair_write(m,0x60ff,0,4);
    if(disable) pair_write(m,0x6040,M1_CW_QUICK_STOP,2);
    /* PV bit 12 can be clear once M1 is already disabled (e.g. 0x0340).
     * Accept that state here, but still require a new zero-velocity read and
     * the final disabled-state readback below. Disabled alone is not rest. */
    for(s=0;s<drive_count(m);++s) {
        add(m,s,0x6041,0,2,0,0x1000,0x1000,CHECK_STANDSTILL_OR_DISABLED);
        add(m,s,0x606c,0,4,0,0,0xffffffffu,1);
    }
    if(disable) { pair_write(m,0x6040,M1_CW_DISABLE_VOLTAGE,2); pair_state(m,0x0040); }
    sample_ops(m);
    if(disable) pair_nmt(m,M1_NMT_PRE_OPERATIONAL);
}
static void complete(M1_Motion *m) {
    unsigned s;
    if(m->inspecting) {
        m->inspecting=0; m->configured=0; m->state=M1_OFF;
        ack(m,"complete","inspected");
    } else if(!strcmp(m->verb,"ARM")) {
        if(!all_ready(m)) { fail(m,"not_ready"); return; }
        m->state=M1_READY; m->command_at=m->now;
        if(m->bench) { m->bench_run=1; m->bench_started_at=m->now; }
        ack(m,"complete","ready");
    } else if(!strcmp(m->verb,"MOVE") || !strcmp(m->verb,"RPM")) {
        if(!all_ready(m)) { fail(m,"not_ready"); return; }
        ack(m,"complete","targets_written");
    } else {
        for(s=0;s<drive_count(m);++s)
            if(!fresh(m,s) || m->nodes[s].velocity) {
                /* Separate SDO samples are not simultaneous. A wheel may
                 * still be settling after an earlier zero read. Resample all
                 * fields within the ORIGINAL stop deadline; never accept a
                 * nonzero 606C or renew evidence without an actual reply. */
                m->count=m->cursor=0; sample_ops(m); return;
            }
        m->state=m->stopping_disable?M1_OFF:M1_READY; m->moving=0;
        if(m->state==M1_OFF) m->bench_run=0;
        m->command_at=m->now;
        if(!strcmp(m->verb,"HELLO")) {
            m->configured=0; memset(m->nodes,0,sizeof(m->nodes));
            ack(m,"complete","session_open");
        } else ack(m,"complete","standstill_feedback");
    }
    m->reason[0]=0; m->operation=0; m->count=m->cursor=0;
    /* Four-wheel MOVE already refreshes all drive feedback below. Keep full
     * STATE on its 100 ms schedule instead of flooding 115200 UART at 20 Hz. */
    if(strcmp(m->verb,"MOVE") || m->config.motor_count!=4) report(m);
}
void m1_motion_init(M1_Motion *m, M1_MotionSend send, M1_MotionEmit emit,
                     M1_MotionFlush flush, void *user) {
    memset(m,0,sizeof(*m)); m->send=send; m->emit=emit; m->flush=flush; m->user=user;
    output(m,"M1M1 BOOT firmware=m1-motion-24 passive=1 bench=1 units=1 limits=1 nmt=1 read=1 bench_limit=1 bench_max_rpm=4000 quad=1 streaming_feedback=1 vehicle_speed_33kph=1 stop_feedback_refresh=1 gear_ratio=30");
}
void m1_motion_tick(M1_Motion *m, uint32_t now) {
    M1_Frame f; M1_Result r;
    m->now=now;
    if(m->bench && m->bench_run && m->state==M1_READY && now-m->bench_started_at>=BENCH_MAX_MS) {
        stop(m,0,"BENCH_END",1);
    }
    if(m->state==M1_READY && ((m->moving && now-m->command_at>=COMMAND_MS) || !all_ready(m))) {
        fail(m,m->moving && now-m->command_at>=COMMAND_MS?"command_timeout":"feedback_lost");
    }
    if(m->operation && now-m->operation_at>=OPERATION_MS) {
        fail(m,m->state==M1_STOPPING?"standstill_unconfirmed":"operation_timeout");
    }
    if(m->pending && now-m->sent_at>=(m->current.check==CHECK_DIAGNOSTIC?DIAGNOSTIC_SDO_MS:SDO_MS)) {
        if(m->current.check==CHECK_DIAGNOSTIC) diagnostic_failed(m);
        else if(m->operation || m->state==M1_READY) fail(m,"sdo_timeout");
        else { m->nodes[m->current.node].valid=0; cancel_pending(m); }
    }
    /* Console writes are blocking. Do not age a diagnostic SDO behind a
     * scheduled report, or timestamp a new read before that UART write. */
    if(m->pending && m->current.check==CHECK_DIAGNOSTIC) return;
    if(now-m->report_at>=100) { report(m); m->report_at=now; return; }
    /* One short record at a time bounds UART occupancy; each wheel is
     * reported every 500 ms on a four-controller chassis. */
    if(m->configured && !m->inspecting && now-m->diagnostic_report_at>=125) {
        report_diagnostic(m); m->diagnostic_report_at=now; return;
    }
    if(!m->configured || !m->link_ok || m->pending || !due(now,m->quiet_until)) return;
    if(m->operation) {
        if(m->cursor==m->count) { complete(m); return; }
        if(m->stop_refresh_remaining) {
            m->current=feedback_op(m,4*drive_count(m)-m->stop_refresh_remaining);
            m->pending_operation=0;
        } else {
            m->current=m->ops[m->cursor]; m->pending_operation=1;
        }
    } else {
        int selected=0;
        if(m->poll_cursor!=m->diagnostic_core_cursor && m->poll_cursor%(4*drive_count(m))==0) {
            m->diagnostic_core_cursor=m->poll_cursor;
            selected=next_diagnostic(m,&m->current);
        }
        if(!selected) m->current=feedback_op(m,m->poll_cursor++);
        m->pending_operation=0;
    }
    if(!m->current.index) {
        char line[160];
        r=m1_nmt(m->config.nodes[m->current.node],(M1_NmtCommand)m->current.value,&f);
        if(r!=M1_OK || !m->send || !m->send(m->user,&f)) { fail(m,"can_send_failed"); return; }
        snprintf(line,sizeof(line),"M1M1 NMT session=%s seq=%lu node=%u command=%lu status=sent",
            m->session,(unsigned long)m->operation_sequence,m->config.nodes[m->current.node],(unsigned long)m->current.value);
        output(m,line);
        /* NMT commands have no SDO acknowledgement. A queued send is not a
         * heartbeat confirmation; the subsequent drive feedback is separate. */
        ++m->cursor; m->quiet_until=now+2; return;
    }
    if(m->current.write)
        r=m1_sdo_write(m->config.nodes[m->current.node],m->current.index,m->current.sub,m->current.value,m->current.size,&f);
    else r=m1_sdo_read(m->config.nodes[m->current.node],m->current.index,m->current.sub,&f);
    if(r!=M1_OK || !m->send || !m->send(m->user,&f)) { fail(m,"can_send_failed"); return; }
    m->pending=1; m->sent_at=now;
}
void m1_motion_receive(M1_Motion *m, const M1_Frame *f, uint32_t now) {
    M1_SdoReply reply; M1_Result result; M1_MotionOp *o=&m->current;
    M1_MotionNode *n; unsigned field=4, s;
    m->now=now;
    for(s=0;s<drive_count(m);++s) {
        if(!m->configured) break;
        if(f->id==0x80u+m->config.nodes[s] && f->length==8 && (f->data[0] || f->data[1])) {
            m->nodes[s].valid=0; fail(m,"drive_emcy"); return;
        }
        if(f->id==0x700u+m->config.nodes[s] && f->length==1 && f->data[0]==0) {
            m->nodes[s].valid=0; m->nodes[s].diagnostic_valid=0; fail(m,"drive_reboot"); return;
        }
    }
    if(!m->pending) return;
    /* A late reply cannot beat tick's timeout or renew a stale lease. */
    if(now-m->sent_at>=(o->check==CHECK_DIAGNOSTIC?DIAGNOSTIC_SDO_MS:SDO_MS)) { m1_motion_tick(m,now); return; }
    result=m1_sdo_reply(f,m->config.nodes[o->node],o->index,o->sub,o->write,&reply);
    if(result==M1_UNRELATED_FRAME) return;
    if(o->check==CHECK_DIAGNOSTIC) {
        const unsigned field=diagnostic_field(o);
        n=&m->nodes[o->node];
        if(result!=M1_OK || reply.size!=o->size || (field==3 && !reply.value)) { diagnostic_failed(m); return; }
        if(field==0) n->current_permille=reply.value<=0x7fffu?(int16_t)reply.value:(int16_t)(-1-(int32_t)(0xffffu-reply.value));
        else if(field==1) n->torque_raw=reply.value<=0x7fffu?(int16_t)reply.value:(int16_t)(-1-(int32_t)(0xffffu-reply.value));
        else if(field==2) n->alarm_code=(uint16_t)reply.value;
        else n->rated_current_ma=reply.value;
        n->diagnostic_at[field]=now; n->diagnostic_valid|=(uint8_t)(1u<<field);
        n->diagnostic_retry[field]=now+500;
        m->pending=0; m->quiet_until=now+2;
        if(m->operation && m->pending_operation) ++m->cursor;
        return;
    }
    /* Optional unit/limit objects vary with drive firmware. Record an
     * explicit abort and continue this read-only inventory, never invent data. */
    if(result==M1_SDO_ABORT && m->inspecting && strcmp(m->verb,"INSPECT")) {
        char line[200];
        snprintf(line,sizeof(line),"M1M1 READ_ERROR session=%s seq=%lu index=%u sub=%u abort=%lu",
            m->session,(unsigned long)m->operation_sequence,o->index,o->sub,(unsigned long)reply.abort_code);
        output(m,line); m->pending=0; m->quiet_until=now+2; ++m->cursor; return;
    }
    if(result!=M1_OK || (!o->write && reply.size!=o->size)) {
        if(m->operation || m->state==M1_READY) fail(m,result==M1_SDO_ABORT?"sdo_abort":"bad_sdo");
        else { m->nodes[o->node].valid=0; cancel_pending(m); }
        return;
    }
    m->pending=0; m->quiet_until=now+2;
    n=&m->nodes[o->node];
    if(!o->write && !o->sub) {
        switch(o->index) {
            case 0x6041: n->sw=(uint16_t)reply.value; field=0; break;
            case 0x6061: n->mode=(uint8_t)reply.value; field=1; break;
            case 0x1001: n->error=(uint8_t)reply.value; field=2; break;
            case 0x606c:
                n->velocity=reply.value<=0x7fffffffu?(int32_t)reply.value:-1-(int32_t)(0xffffffffu-reply.value);
                field=3; break;
            default: break;
        }
        if(field<4) { n->at[field]=now; n->valid|=(uint8_t)(1u<<field); }
    }
    if(m->operation && m->pending_operation) {
        if((m->inspecting || !strcmp(m->verb,"RPM")) && !o->write) {
            char line[200];
            snprintf(line,sizeof(line),"M1M1 READ session=%s seq=%lu index=%u sub=%u size=%u value=%lu",
                m->session,(unsigned long)m->operation_sequence,o->index,o->sub,reply.size,(unsigned long)reply.value);
            output(m,line);
        }
        if(o->check && (reply.value&o->mask)!=o->value &&
            !(o->check==CHECK_STANDSTILL_OR_DISABLED && o->index==0x6041 && (reply.value&0x006fu)==0x0040u)) {
            /* State/zero-speed transitions may take time; immutable admission
             * fingerprints and drive errors must fail immediately. */
            if(o->index==0x6041 || o->index==0x606c || o->index==0x6061) {
                /* While one drive decelerates, refresh every drive's real
                 * feedback instead of repeatedly reading only this object
                 * until the other 400 ms leases expire. */
                if(m->state==M1_STOPPING) m->stop_refresh_remaining=(uint8_t)(4*drive_count(m));
                return;
            }
            fail(m,o->index==0x60ff?"target_readback_mismatch":"configuration_mismatch"); return;
        }
        ++m->cursor;
    } else if(m->operation && m->stop_refresh_remaining) --m->stop_refresh_remaining;
}
void m1_motion_transport(M1_Motion *m, int available) {
    if(!available && m->link_ok && m->configured) {
        unsigned s; for(s=0;s<drive_count(m);++s) { m->nodes[s].valid=0; m->nodes[s].diagnostic_valid=0; }
        fail(m,"can_unavailable");
    }
    m->link_ok=(uint8_t)(available!=0);
}
void m1_motion_input_lost(M1_Motion *m) {
    m->discard=1; m->line_size=0;
    if(m->configured) fail(m,"uart_input_lost");
}
static int session_ok(const char *s) {
    size_t i,n=strlen(s);
    if(n<8 || n>24) return 0;
    for(i=0;i<n;++i) if(!((s[i]>='a' && s[i]<='z') || (s[i]>='A' && s[i]<='Z') ||
        (s[i]>='0' && s[i]<='9') || s[i]=='-')) return 0;
    return 1;
}
static void command(M1_Motion *m, const char *line) {
    char magic[8], session[25], verb[16], extra;
    unsigned long seq;
    int used=0;
    if(sscanf(line,"%7s %24s %lu %15s %n",magic,session,&seq,verb,&used)!=4 ||
       strcmp(magic,"M1M1") || !session_ok(session) || !seq || seq>0xffffffffu) return;
    if(!strcmp(verb,"HELLO") && !line[used]) {
        if(!strcmp(session,m->session)) {
            ack_to(m,session,(uint32_t)seq,verb,"rejected","new_session_required"); return;
        }
        if(m->inspecting) {
            ack(m,"failed","session_change"); cancel_pending(m);
            m->operation=0; m->inspecting=0; m->configured=0;
        }
        if(m->configured && (m->state!=M1_OFF || m->operation)) {
            if(m->operation) ack(m,"failed","session_change");
            m->operation=0;
            strcpy(m->session,session); m->request_sequence=(uint32_t)seq;
            stop(m,(uint32_t)seq,"HELLO",1); return;
        }
        cancel_pending(m); m->configured=0; memset(m->nodes,0,sizeof(m->nodes));
        strcpy(m->session,session); m->request_sequence=(uint32_t)seq; m->reason[0]=0;
        ack_to(m,session,(uint32_t)seq,verb,"complete","session_open"); return;
    }
    if(strcmp(session,m->session) || seq<=m->request_sequence) {
        ack_to(m,session,(uint32_t)seq,verb,"rejected","stale_request"); return;
    }
    m->request_sequence=(uint32_t)seq;
    if(!strcmp(verb,"STATUS") && !line[used]) {
        report(m); ack_to(m,session,(uint32_t)seq,verb,"complete","ok"); return;
    }
    if(!strcmp(verb,"INFO") && !line[used]) {
        char info[208];
        snprintf(info,sizeof(info),"M1M1 INFO session=%s seq=%lu firmware=m1-motion-24 quad=1 streaming_feedback=1 vehicle_speed_33kph=1 stop_feedback_refresh=1 gear_ratio=%u",session,seq,M1_VEHICLE_GEAR_RATIO);
        output(m,info); ack_to(m,session,(uint32_t)seq,verb,"complete","capabilities"); return;
    }
    if((!strcmp(verb,"STOP") || !strcmp(verb,"DISARM") || !strcmp(verb,"ESTOP")) && !line[used]) {
        if(!m->configured || m->inspecting) { ack_to(m,session,(uint32_t)seq,verb,"rejected","not_configured"); return; }
        stop(m,(uint32_t)seq,verb,strcmp(verb,"STOP")!=0 || m->state!=M1_READY); return;
    }
    if(m->operation) { ack_to(m,session,(uint32_t)seq,verb,"rejected","busy"); return; }
    if(!strcmp(verb,"INSPECT") || !strcmp(verb,"UNITS") || !strcmp(verb,"LIMITS") || !strcmp(verb,"READ")) {
        unsigned node,index=0,sub=0,size=0;
        static const M1_MotionOp reads[]={
            {0x303d,0,0x0b,2,0,0,0,0},{0x1001,0,0,1,0,0,0,0},
            {0x6041,0,0,2,0,0,0,0},{0x6061,0,0,1,0,0,0,0},{0x606c,0,0,4,0,0,0,0},
            {0x60a9,0,0,4,0,0,0,0},{0x6096,0,1,4,0,0,0,0},{0x6096,0,2,4,0,0,0,0},
            {0x6083,0,0,4,0,0,0,0},{0x6084,0,0,4,0,0,0,0},{0x6085,0,0,4,0,0,0,0}
        };
        static const M1_MotionOp units[]={
            {0x60a8,0,0,4,0,0,0,0},
            {0x608f,0,1,4,0,0,0,0},{0x608f,0,2,4,0,0,0,0},
            {0x6090,0,1,4,0,0,0,0},{0x6090,0,2,4,0,0,0,0},
            {0x6091,0,1,4,0,0,0,0},{0x6091,0,2,4,0,0,0,0},
            {0x6092,0,1,4,0,0,0,0},{0x6092,0,2,4,0,0,0,0}
        };
        static const M1_MotionOp limits[]={
            {0x6040,0,0,2,0,0,0,0},
            {0x607f,0,0,4,0,0,0,0},{0x6080,0,0,4,0,0,0,0},{0x6081,0,0,4,0,0,0,0},
            {0x605a,0,0,2,0,0,0,0},{0x605d,0,0,2,0,0,0,0},{0x6086,0,0,2,0,0,0,0},
            {0x303e,0,1,2,0,0,0,0},{0x303e,0,2,2,0,0,0,0},{0x303d,0,14,2,0,0,0,0},
            {0x3045,0,17,2,0,0,0,0},{0x1017,0,0,2,0,0,0,0}
        };
        const int query_units=!strcmp(verb,"UNITS");
        const int query_limits=!strcmp(verb,"LIMITS");
        const int query_read=!strcmp(verb,"READ");
        if(m->configured || m->state!=M1_OFF || !m->link_ok ||
            (query_read?sscanf(line+used,"%u %u %u %u %c",&node,&index,&sub,&size,&extra)!=4:
                        sscanf(line+used,"%u %c",&node,&extra)!=1) || node<1 || node>127 ||
            (query_read && (!index || index>0xffffu || sub>255 || (size!=1 && size!=2 && size!=4)))) {
            ack_to(m,session,(uint32_t)seq,verb,"rejected","invalid_inspection"); return;
        }
        cancel_pending(m); memset(&m->config,0,sizeof(m->config)); memset(m->nodes,0,sizeof(m->nodes));
        m->config.nodes[0]=(uint8_t)node; m->bench=1; m->inspecting=1; m->configured=1;
        begin(m,(uint32_t)seq,verb);
        if(query_read) { add(m,0,(uint16_t)index,(uint8_t)sub,(uint8_t)size,0,0,0,0); return; }
        memcpy(m->ops,query_limits?limits:query_units?units:reads,
            query_limits?sizeof(limits):query_units?sizeof(units):sizeof(reads));
        m->count=query_limits?sizeof(limits)/sizeof(limits[0]):query_units?sizeof(units)/sizeof(units[0]):sizeof(reads)/sizeof(reads[0]); return;
    }
    if(!strcmp(verb,"BENCH_CONFIG")) {
        M1_MotionConfig c; unsigned node; int verified;
        unsigned long num,den,a,d,q,si,fn,fd;
        memset(&c,0,sizeof(c));
        if(m->configured || m->state!=M1_OFF ||
            sscanf(line+used,"%u %lu %lu %lu %lu %lu %lu %lu %lu %d %c",&node,&num,&den,&a,&d,&q,&si,&fn,&fd,&verified,&extra)!=10 ||
            node<1 || node>127 || num>0xffffffffu || den>0xffffffffu || !a || a>0xffffffffu || !d || d>0xffffffffu ||
            !q || q>0xffffffffu || !si || si>0xffffffffu || !fn || fn>0xffffffffu || !fd || fd>0xffffffffu ||
            (verified!=0 && verified!=1) || (verified && (!num || !den)) || (!verified && (num || den))) {
            ack_to(m,session,(uint32_t)seq,verb,"rejected","invalid_bench_config"); return;
        }
        c.nodes[0]=(uint8_t)node; c.signs[0]=1; c.units_num=(uint32_t)num; c.units_den=(uint32_t)den;
        c.accel=(uint32_t)a; c.decel=(uint32_t)d; c.quick_decel=(uint32_t)q;
        c.si_velocity=(uint32_t)si; c.factor_num=(uint32_t)fn; c.factor_den=(uint32_t)fd;
        c.limit_rpm=10; c.commissioned=verified; c.motor_count=1;
        memset(m->nodes,0,sizeof(m->nodes)); m->config=c; m->bench=1; m->bench_run=0; m->configured=1;
        ack_to(m,session,(uint32_t)seq,verb,"complete","bench_configured"); return;
    }
    if(!strcmp(verb,"CONFIG") || !strcmp(verb,"CONFIG4")) {
        M1_MotionConfig c; unsigned ids[4]={0},s,t; unsigned long num,den,a,d,q,si,fn,fd; int verified,parsed,valid=1;
        const int quad=!strcmp(verb,"CONFIG4");
        memset(&c,0,sizeof(c));
        if(m->state!=M1_OFF || m->configured) { ack_to(m,session,(uint32_t)seq,verb,"rejected","disarm_required"); return; }
        c.motor_count=(uint8_t)(quad?4:2);
        if(quad) parsed=sscanf(line+used,"%u %u %u %u %d %d %d %d %lu %lu %lf %lu %lu %lu %lu %lu %lu %d %c",
            &ids[0],&ids[1],&ids[2],&ids[3],&c.signs[0],&c.signs[1],&c.signs[2],&c.signs[3],&num,&den,&c.limit_rpm,&a,&d,&q,&si,&fn,&fd,&verified,&extra);
        else parsed=sscanf(line+used,"%u %u %d %d %lu %lu %lf %lu %lu %lu %lu %lu %lu %d %c",
            &ids[0],&ids[1],&c.signs[0],&c.signs[1],&num,&den,&c.limit_rpm,&a,&d,&q,&si,&fn,&fd,&verified,&extra);
        for(s=0;s<c.motor_count;++s) {
            if(ids[s]<1 || ids[s]>127 || (c.signs[s]!=1 && c.signs[s]!=-1)) valid=0;
            for(t=0;t<s;++t) if(ids[s]==ids[t]) valid=0;
        }
        if(parsed!=(quad?18:14) || !valid ||
            !num || num>0xffffffffu || !den || den>0xffffffffu || !isfinite(c.limit_rpm) || c.limit_rpm<=0 || c.limit_rpm>4000 ||
            !a || a>0xffffffffu || !d || d>0xffffffffu || !q || q>0xffffffffu || !si || si>0xffffffffu ||
            !fn || fn>0xffffffffu || !fd || fd>0xffffffffu || verified!=1) {
            ack_to(m,session,(uint32_t)seq,verb,"rejected","commissioning_required"); return;
        }
        for(s=0;s<c.motor_count;++s) c.nodes[s]=(uint8_t)ids[s];
        c.units_num=(uint32_t)num; c.units_den=(uint32_t)den;
        c.accel=(uint32_t)a; c.decel=(uint32_t)d; c.quick_decel=(uint32_t)q; c.si_velocity=(uint32_t)si;
        c.factor_num=(uint32_t)fn; c.factor_den=(uint32_t)fd; c.commissioned=1;
        memset(m->nodes,0,sizeof(m->nodes)); m->config=c; m->bench=0; m->configured=1; m->quiet_until=m->now;
        ack_to(m,session,(uint32_t)seq,verb,"complete","configured"); return;
    }
    if(!m->configured || !m->link_ok) { ack_to(m,session,(uint32_t)seq,verb,"rejected","not_configured"); return; }
    if(!strcmp(verb,"BENCH_LIMIT")) {
        double limit;
        if(!m->bench || !m->config.commissioned || m->state!=M1_OFF ||
            sscanf(line+used,"%lf %c",&limit,&extra)!=1 || !isfinite(limit) || limit<10 || limit>4000) {
            ack_to(m,session,(uint32_t)seq,verb,"rejected","invalid_bench_limit"); return;
        }
        m->config.limit_rpm=limit;
        ack_to(m,session,(uint32_t)seq,verb,"complete","bench_limit_set"); return;
    }
    if(!strcmp(verb,"ARM") && !line[used]) {
        if(m->state!=M1_OFF) { ack_to(m,session,(uint32_t)seq,verb,"rejected","disarm_required"); return; }
        arm(m,(uint32_t)seq); return;
    }
    if(!strcmp(verb,"RPM")) {
        double rpm; int32_t raw;
        M1_VelocityScale scale={m->config.units_num,m->config.units_den,m->config.commissioned};
        if(!m->bench || !m->config.commissioned || m->state!=M1_READY || !all_ready(m)) {
            ack_to(m,session,(uint32_t)seq,verb,"rejected","bench_units_or_ready_required"); return;
        }
        if(sscanf(line+used,"%lf %c",&rpm,&extra)!=1 || !isfinite(rpm) || fabs(rpm)>m->config.limit_rpm ||
            m1_rpm_to_raw(&scale,rpm,m->config.limit_rpm,&raw)!=M1_OK || (rpm!=0 && !raw)) {
            ack_to(m,session,(uint32_t)seq,verb,"rejected","invalid_bench_rpm"); return;
        }
        begin(m,(uint32_t)seq,verb); m->command_at=m->now; m->moving=(uint8_t)(rpm!=0);
        if(rpm!=0 && !m->bench_run) { m->bench_run=1; m->bench_started_at=m->now; }
        add(m,0,0x60ff,0,4,1,(uint32_t)raw,0,0);
        /* A download ACK alone does not prove the drive retained or used the
         * requested target. Expose target, trajectory demand and actual speed. */
        add(m,0,0x60ff,0,4,0,(uint32_t)raw,0xffffffffu,1);
        add(m,0,0x606b,0,4,0,0,0,0);
        add(m,0,0x606c,0,4,0,0,0,0); return;
    }
    if(!strcmp(verb,"MOVE")) {
        double vx,wz,left,right; int32_t raw[4]; unsigned s;
        M1_VelocityScale scale={m->config.units_num,m->config.units_den,1};
        M1_DifferentialConfig geometry={0.739,0.220,0.220,M1_VEHICLE_GEAR_RATIO,M1_VEHICLE_GEAR_RATIO,m->config.limit_rpm,1,1,1};
        if(m->bench || m->state!=M1_READY || !all_ready(m)) { ack_to(m,session,(uint32_t)seq,verb,"rejected","not_ready"); return; }
        if(sscanf(line+used,"%lf %lf %c",&vx,&wz,&extra)!=2 || !isfinite(vx) || !isfinite(wz) ||
            fabs(vx)>MAX_VEHICLE_MPS || fabs(wz)>1.0 || m1_differential_rpm(&geometry,vx,wz,&left,&right)!=M1_OK) {
            ack_to(m,session,(uint32_t)seq,verb,"rejected","invalid_velocity"); return;
        }
        for(s=0;s<drive_count(m);++s)
            if(m1_rpm_to_raw(&scale,(s%2?right:left)*m->config.signs[s],m->config.limit_rpm,&raw[s])!=M1_OK) {
                ack_to(m,session,(uint32_t)seq,verb,"rejected","invalid_velocity"); return;
            }
        begin(m,(uint32_t)seq,verb); m->command_at=m->now;
        m->moving=(uint8_t)(vx!=0 || wz!=0);
        for(s=0;s<drive_count(m);++s) add(m,s,0x60ff,0,4,1,(uint32_t)raw[s],0,0);
        /* A continuous command stream must not starve background polling.
         * Refresh all four nodes before confirming this target update. */
        if(m->config.motor_count==4) sample_ops(m);
        /* At most one bounded read after core feedback prevents continuous
         * MOVE traffic from starving diagnostics or motion feedback. */
        { M1_MotionOp diagnostic; if(next_diagnostic(m,&diagnostic)) m->ops[m->count++]=diagnostic; }
        return;
    }
    ack_to(m,session,(uint32_t)seq,verb,"rejected","unsupported");
}
void m1_motion_input(M1_Motion *m, uint8_t b) {
    if(b=='\r' || b=='\n') {
        if(!m->discard && m->line_size) { m->line[m->line_size]=0; command(m,m->line); }
        m->line_size=0; m->discard=0;
    } else if(b<32 || b>126 || m->line_size>=sizeof(m->line)-1) m1_motion_input_lost(m);
    else if(!m->discard) m->line[m->line_size++]=(char)b;
}
int m1_motion_frame_allowed(const M1_Frame *f) {
    uint16_t index; uint8_t cmd;
    if(f && f->id==0 && f->length==2)
        return (f->data[0]==M1_NMT_START || f->data[0]==M1_NMT_PRE_OPERATIONAL) &&
            f->data[1]>=1 && f->data[1]<=127;
    if(!f || f->id<0x601 || f->id>0x67f || f->length!=8) return 0;
    cmd=f->data[0]; index=(uint16_t)(f->data[1]|((uint16_t)f->data[2]<<8));
    if(cmd==0x40) return 1;
    if(f->data[3]) return 0;
    if(index==0x6040 && cmd==0x2b) {
        uint16_t cw=(uint16_t)(f->data[4]|((uint16_t)f->data[5]<<8));
        return cw==0 || cw==6 || cw==7 || cw==15 || cw==11;
    }
    if(index==0x6060 && cmd==0x2f) return f->data[4]==3;
    return cmd==0x23 && (index==0x60ff || index==0x6083 || index==0x6084 || index==0x6085);
}
