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
struct scan {unsigned records,candidates,rejected;int error;};
static int processes(struct process out[16],struct scan *scan) {
    int mib[]={CTL_KERN,KERN_PROC,KERN_PROC_PROC,0};size_t size=0;
    memset(scan,0,sizeof *scan);
    if(sysctl(mib,4,NULL,&size,NULL,0)) {scan->error=errno;return -1;}
    if(!size || size>16*1024*1024-65536) {scan->error=EOVERFLOW;return -1;}
    /* Processes can appear between the two sysctl calls. Leave room for new
     * records, and follow each returned record's size (1096 on 14.42), not
     * sizeof(struct kinfo_proc) from the SDK (1088). */
    size+=65536;
    uint8_t *buffer=malloc(size);if(!buffer) {scan->error=ENOMEM;return -1;}
    if(sysctl(mib,4,buffer,&size,NULL,0)) {scan->error=errno;free(buffer);return -1;}
    int count=0;
    for(size_t offset=0;offset<size;) {
        if(size-offset<sizeof(int)) {scan->error=EINVAL;free(buffer);return -1;}
        int step;memcpy(&step,buffer+offset,sizeof step);
        size_t needed=offsetof(struct kinfo_proc,ki_comm)+sizeof(((struct kinfo_proc *)0)->ki_comm);
        size_t end=offsetof(struct kinfo_proc,ki_start)+sizeof(((struct kinfo_proc *)0)->ki_start);
        if(needed<end) needed=end;
        if(step<=0 || (size_t)step>size-offset || (size_t)step<needed) {
            scan->error=EINVAL;free(buffer);return -1;
        }
        struct kinfo_proc p={0};
        memcpy(&p,buffer+offset,(size_t)step<sizeof p?(size_t)step:sizeof p);
        offset+=(size_t)step;
        scan->records++;
        if(p.ki_pid<=0 || p.ki_pid==getpid() || strncmp(p.ki_comm,"eboot.bin",9) || p.ki_comm[9]) continue;
        scan->candidates++;
        struct process item={.pid=p.ki_pid,.start=p.ki_start};
        if(!app_title(p.ki_pid,item.title)) {scan->rejected++;continue;}
        if(count==16) {scan->error=EOVERFLOW;free(buffer);return -1;}
        out[count++]=item;
    }
    free(buffer);return count;
}
static int same(const struct process *a,const struct process *b) {
    return a->pid==b->pid && a->start.tv_sec==b->start.tv_sec &&
           a->start.tv_usec==b->start.tv_usec && !strcmp(a->title,b->title);
}
static int still_running(const struct process *expected) {
    struct process running[16];struct scan scan;
    int n=processes(running,&scan);
    if(n<0) return 0;
    for(int i=0;i<n;i++) if(same(expected,&running[i])) return 1;
    return 0;
}
int main(void) {
    int lock=claim();
    if(lock<0) {notify("another converter is running, or its instance port is unavailable");return 1;}
    if(!qm_directory(QM_ROOT)) {notify("cannot open " QM_ROOT);close(lock);return 1;}
    (void)syscall(SYS_thr_set_name,-1,"QSSR.SDK.Matcher");
    int fd=open(QM_ROOT "/matcher.log",O_WRONLY|O_APPEND|O_CREAT|O_NOFOLLOW|O_NONBLOCK,0644);
    if(fd>=0) {
        struct stat st;
        if(!fstat(fd,&st) && S_ISREG(st.st_mode)) log_file=fdopen(fd,"a");
        if(!log_file) close(fd);
    }
    const struct qm_config cfg={QM_ROOT,"/mnt/sandbox"};
    char why[512]="No running native game found. Open the game, then launch the converter again.";
    char last[512]={0};int result_code=1;
    log_line("Version " QM_VERSION "; single conversion, then exit; source " QM_ROOT "/original/" QM_MODULE);
    status("Checking the currently running game. The payload exits after conversion.");
    for(unsigned attempt=0;attempt<10;attempt++) {
        struct process running[16];struct scan scan;int n=processes(running,&scan);
        log_line("Scan %u: %u records, %u eboot candidates, %u rejected titles, %d games, errno %d",
                 attempt+1,scan.records,scan.candidates,scan.rejected,n,scan.error);
        if(n<0) snprintf(why,sizeof why,"Cannot enumerate running applications (errno %d)",scan.error);
        else if(n==0) snprintf(why,sizeof why,"No running native game found. Open the game, then launch the converter again.");
        else if(n!=1) {
            snprintf(why,sizeof why,"Found %d native game processes; leave only the intended game running and try again.",n);
            break;
        } else {
            struct qm_host host={0};struct qm_result result={0};
            log_line("Game process %d, title %s detected",running[0].pid,running[0].title);
            int rc=qm_detect(&cfg,running[0].title,&host,why,sizeof why);
            if(!rc && !still_running(&running[0])) {
                snprintf(why,sizeof why,"The game process changed during detection. Run the converter again.");
                break;
            }
            if(!rc) rc=qm_convert(&cfg,&host,&result,why,sizeof why);
            if(!rc) {
                char message[1024];
                snprintf(message,sizeof message,"Ready: %s (%s)\nSDK %08x/%08x\n%s\nSHA-256 %s\nConversion complete. Payload exiting.",
                         host.name,host.version,host.words[0],host.words[1],result.path,result.sha256);
                status(message);log_line("%s",message);
                log_line("Reference %s; %s; %d changed bytes; original preserved",host.reference,
                         result.reused?"existing verified copy reused":"new copy verified",result.changed_bytes);
                notify("%s matched. Payload closing.\n%s",host.name,result.path);
                result_code=0;break;
            }
        }
        if(strcmp(last,why)) {snprintf(last,sizeof last,"%s",why);log_line("%s",why);status(why);}
        if(attempt<9) usleep(1000000);
    }
    if(result_code) {status(why);notify("%s\nPayload closing.",why);}
    log_line("Payload exiting with status %d",result_code);
    if(log_file) fclose(log_file);close(lock);return result_code;
}
