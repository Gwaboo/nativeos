#include "view.h"
static NxSpace nx_local;
static unsigned nx_entry;
static NxLocalMail *nx_mail(const NxSpace *s){
    return (NxLocalMail *)(s->data+NX_MAIL_OFFSET);
}
static void nx_publish(const NxLocalMail *m){
    NappProgram *p=&sandbox.program;
    copy_text(p->title,sizeof p->title,m->title);
    for(unsigned i=0;i<NAPP_ROWS;i++)copy_text(p->line[i],sizeof p->line[i],m->line[i]);
    p->maximum=m->maximum;
    sandbox.state.r[0]=m->level;
}
static void nx_local_close(void){
    nx_release(&nx_local);
    nx_entry=0;
}
static int nx_local_event(unsigned event,unsigned age,NappResult *result){
    NxLocalMail *m=nx_mail(&nx_local);
    m->magic=m->after_ms=0;
    m->seconds=age;m->event=event;
    NxFrame frame={.rip=NX_TEXT+nx_entry};
    const char *why=nx_dispatch(&nx_local,&frame);
    if(why){terminal_line(why);return 1;}
    if((int)frame.rax||!m->magic)return 1;
    if(!nx_valid_view(m)){terminal_line("Invalid x86-64 window reply.");return 1;}
    nx_publish(m);
    *result=(NappResult){m->after_ms?1:-1,m->after_ms};
    return 0;
}
// Validate the candidate before retiring an existing C or NAPP window.
// Its first event ran in the launching task. Subsequent events use the
// same key FIFO, alarm, render snapshot and close path as the interpreter.
static int nx_local_open(NxSpace *s,unsigned entry){
    NxLocalMail *m=nx_mail(s);
    if(!hz||!nx_valid_view(m))return 0;
    sandbox_close();
    nx_local=*s;nx_entry=entry;
    *s=(NxSpace){0};
    sandbox.native=sandbox.active=1;
    sandbox.started=ordered_time();
    sandbox.alarm.fire=sandbox_alarm;
    nx_publish(m);
    if(m->after_ms){
        if(!timer_after_ms(m->after_ms,&sandbox.alarm)){sandbox_stop();return 0;}
        sandbox.armed=1;
    }
    nav_open(APP_SANDBOX);
    return 1;
}
