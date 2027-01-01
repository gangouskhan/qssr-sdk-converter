/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "matcher.h"
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <stddef.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/sysctl.h>
#include <sys/types.h>
#include <sys/user.h>
#include <time.h>
#include <unistd.h>
#include <ps5/klog.h>

int sceKernelGetAppInfo(pid_t,void *);
struct notification { char pad[45],message[3075]; };
int sceKernelSendNotificationRequest(int,struct notification *,size_t,int);
static FILE *log_file;
static void log_line(const char *fmt,...) {
    char line[1024];va_list ap;va_start(ap,fmt);vsnprintf(line,sizeof line,fmt,ap);va_end(ap);
    klog_printf("[QSSR SDK Matcher] %s\n",line);
    if(log_file && ftell(log_file)<1024*1024) {fprintf(log_file,"%s\n",line);fflush(log_file);}
}
static void notify(const char *fmt,...) {
    struct notification n={0};va_list ap;
    strcpy(n.message,"QSSR SDK Matcher: ");
    va_start(ap,fmt);vsnprintf(n.message+strlen(n.message),sizeof n.message-strlen(n.message),fmt,ap);va_end(ap);
    log_line("%s",n.message);sceKernelSendNotificationRequest(0,&n,sizeof n,0);
}
static void status(const char *message) {
    char temporary[]=QM_ROOT "/.status-XXXXXX";
    struct stat st;
    if(!lstat(QM_ROOT "/status.txt",&st) && !S_ISREG(st.st_mode)) return;
    int fd=mkstemp(temporary);if(fd<0) return;
    FILE *f=fdopen(fd,"w");
    if(!f) {close(fd);unlink(temporary);return;}
    int ok=fprintf(f,"QSSR SDK Matcher " QM_VERSION "\n%s\n",message)>0 && !fflush(f) && !ferror(f);
    if(fclose(f)) ok=0;
    if(!ok || rename(temporary,QM_ROOT "/status.txt")) unlink(temporary);
}
static int claim(void) {
    int fd=socket(AF_INET,SOCK_DGRAM,0);if(fd<0) return -1;
    struct sockaddr_in a={0};a.sin_family=AF_INET;a.sin_addr.s_addr=htonl(INADDR_LOOPBACK);a.sin_port=htons(47994);
    if(!bind(fd,(struct sockaddr *)&a,sizeof a)) return fd;
    close(fd);return -1;
}
static int app_title(pid_t pid,char out[10]) {
    uint8_t info[256]={0};
    if(sceKernelGetAppInfo(pid,info)) return 0;
    memcpy(out,info+0x10,9);out[9]=0;
    return qm_title_id(out);
}
struct process { pid_t pid;struct timeval start;char title[10]; };
static int processes(struct process out[16]) {
    int mib[]={CTL_KERN,KERN_PROC,KERN_PROC_PROC,0};size_t size=0;
    if(sysctl(mib,4,NULL,&size,NULL,0) || !size || size>16*1024*1024) return -1;
    uint8_t *buffer=malloc(size);if(!buffer) return -1;
    if(sysctl(mib,4,buffer,&size,NULL,0)) {free(buffer);return -1;}
    int count=0;
    for(size_t offset=0;offset+sizeof(int)<=size && count<16;) {
        int step;memcpy(&step,buffer+offset,sizeof step);
        size_t needed=offsetof(struct kinfo_proc,ki_comm)+sizeof(((struct kinfo_proc *)0)->ki_comm);
        size_t end=offsetof(struct kinfo_proc,ki_start)+sizeof(((struct kinfo_proc *)0)->ki_start);
        if(needed<end) needed=end;
        if(step<=0 || (size_t)step>size-offset || (size_t)step<needed) break;
        struct kinfo_proc p={0};
        memcpy(&p,buffer+offset,(size_t)step<sizeof p?(size_t)step:sizeof p);
        offset+=(size_t)step;
        if(p.ki_pid<=0 || p.ki_pid==getpid() || strncmp(p.ki_comm,"eboot.bin",9) || p.ki_comm[9]) continue;
        struct process item={.pid=p.ki_pid,.start=p.ki_start};
        if(app_title(p.ki_pid,item.title)) out[count++]=item;
    }
    free(buffer);return count;
}
static uint64_t milliseconds(void) {
    struct timespec t;if(clock_gettime(CLOCK_MONOTONIC,&t)) return 0;
    return (uint64_t)t.tv_sec*1000+(uint64_t)t.tv_nsec/1000000;
}
struct seen { struct process process;uint64_t since,next;int used,visible,finished;char error[512]; };
static int same(const struct process *a,const struct process *b) {
    return a->pid==b->pid && a->start.tv_sec==b->start.tv_sec &&
           a->start.tv_usec==b->start.tv_usec && !strcmp(a->title,b->title);
}
int main(void) {
    int lock=claim();
    if(lock<0) {notify("already running, or cannot acquire its instance port");return 1;}
    if(!qm_directory(QM_ROOT)) {notify("cannot open " QM_ROOT);close(lock);return 1;}
    struct stat initial_stop;
    if(!lstat(QM_ROOT "/stop",&initial_stop)) {
        notify("remove " QM_ROOT "/stop before starting again");close(lock);return 0;
    }
    (void)syscall(SYS_thr_set_name,-1,"QSSR.SDK.Matcher");
    int fd=open(QM_ROOT "/matcher.log",O_WRONLY|O_APPEND|O_CREAT|O_NOFOLLOW|O_NONBLOCK,0644);
    if(fd>=0) {
        struct stat st;
        if(!fstat(fd,&st) && S_ISREG(st.st_mode)) log_file=fdopen(fd,"a");
        if(!log_file) close(fd);
    }
    const struct qm_config cfg={QM_ROOT,"/mnt/sandbox"};
    struct seen seen[16]={0};
    log_line("Version " QM_VERSION "; source " QM_ROOT "/original/" QM_MODULE);
    status("Waiting for a native game. Matched modules stay in named folders under " QM_ROOT ".");
    notify("" QM_VERSION " ready. Launch a game. Copies stay in " QM_ROOT ".");
    for(;;) {
        struct stat stop;
        if(!lstat(QM_ROOT "/stop",&stop)) break;
        uint64_t now=milliseconds();if(!now) break;
        struct process running[16];int n=processes(running);
        if(n<0) {usleep(1000000);continue;}
        for(unsigned i=0;i<16;i++) seen[i].visible=0;
        for(int p=0;p<n;p++) {
            struct seen *s=NULL;
            for(unsigned i=0;i<16;i++) if(seen[i].used && same(&seen[i].process,&running[p])) {s=&seen[i];break;}
            if(!s) for(unsigned i=0;i<16;i++) if(!seen[i].used) {
                s=&seen[i];memset(s,0,sizeof *s);s->used=1;s->process=running[p];s->since=now;
                log_line("Game process %d, title %s detected",running[p].pid,running[p].title);break;
            }
            if(!s) continue;
            s->visible=1;
            if(s->finished || now<s->next) continue;
            s->next=now+5000;
            struct qm_host host={0};struct qm_result result={0};char why[512]={0},still[10];
            int rc=qm_detect(&cfg,s->process.title,&host,why,sizeof why);
            if(!rc && (!app_title(s->process.pid,still) || strcmp(still,s->process.title))) continue;
            if(!rc) rc=qm_convert(&cfg,&host,&result,why,sizeof why);
            if(!rc) {
                char message[1024];
                snprintf(message,sizeof message,"Ready: %s (%s)\nSDK %08x/%08x\n%s\nSHA-256 %s",
                         host.name,host.version,host.words[0],host.words[1],result.path,result.sha256);
                status(message);log_line("%s",message);
                log_line("Reference %s; %s; %d changed bytes; original preserved",host.reference,
                         result.reused?"existing verified copy reused":"new copy verified",result.changed_bytes);
                notify("%s matched.\n%s",host.name,result.path);s->finished=1;
            } else {
                if(strcmp(s->error,why)) {
                    snprintf(s->error,sizeof s->error,"%s",why);
                    log_line("%s: %s",s->process.title,why);status(why);
                }
                if(now-s->since>=120000) {
                    notify("could not prepare %s: %s",s->process.title,why);s->finished=1;
                }
            }
        }
        for(unsigned i=0;i<16;i++) if(seen[i].used && !seen[i].visible) memset(&seen[i],0,sizeof seen[i]);
        usleep(1000000);
    }
    status("Stopped. Remove " QM_ROOT "/stop before launching the matcher again.");
    log_line("Matcher stopped");if(log_file) fclose(log_file);close(lock);return 0;
}
