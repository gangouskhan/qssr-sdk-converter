/* SPDX-License-Identifier: GPL-3.0-or-later */
#define SYS_thr_set_name 464
#define main qm_payload_main
#include "../src/main.c"
#undef main

static const char *scenario;
static unsigned scans,delays,conversions,notifications;
static int closing;
int klog_printf(const char *format,...) {(void)format;return 0;}
long syscall(long number,...) {(void)number;return 0;}
int usleep(useconds_t usec) {if(usec!=1000000) abort();delays++;return 0;}
int sceKernelSendNotificationRequest(int a,struct notification *n,size_t bytes,int b) {
    (void)a;(void)b;
    if(bytes!=sizeof *n) abort();
    notifications++;
    if(strstr(n->message,"Payload closing")) closing=1;
    return 0;
}
int sceKernelGetAppInfo(pid_t pid,void *info) {
    if(pid!=93 && pid!=94) return -1;
    memset(info,0,256);
    const char *title=!strcmp(scenario,"invalid")?"PPSA_BAD_":
                      !strcmp(scenario,"system")?"NPXS40087":
                      pid==93?"PPSA99962":"PPSA94004";
    memcpy((unsigned char *)info+0x10,title,9);
    return 0;
}
int sysctl(const int *mib,unsigned n,void *out,size_t *bytes,const void *in,size_t input_bytes) {
    (void)in;(void)input_bytes;
    if(n!=4 || mib[2]!=KERN_PROC_PROC) abort();
    if(!strcmp(scenario,"sysctl")) {errno=EPERM;return -1;}
    unsigned count=!strcmp(scenario,"none")?1:!strcmp(scenario,"multiple")?3:2;
    if(!out) {
        /* Deliberately underestimate once: the process list grew. */
        *bytes=(count-1)*1096+1;return 0;
    }
    scans++;
    if(*bytes<count*1096) abort();
    memset(out,0,count*1096);*bytes=count*1096;
    for(unsigned i=0;i<count;i++) {
        struct kinfo_proc p={.ki_structsize=1096,.ki_pid=(pid_t)(92+i),.ki_start={10,20}};
        strcpy(p.ki_comm,i?"eboot.bin":"SceShellCore");
        if(!strcmp(scenario,"changed") && scans>1) p.ki_start.tv_sec++;
        memcpy((unsigned char *)out+i*1096,&p,sizeof p);
    }
    if(!strcmp(scenario,"malformed")) memset(out,0,4);
    return 0;
}
int qm_directory(const char *path) {struct stat st;return !stat(path,&st) && S_ISDIR(st.st_mode);}
int qm_detect(const struct qm_config *cfg,const char *title,struct qm_host *h,char *why,size_t cap) {
    (void)cfg;
    if(!strcmp(scenario,"metadata")) {snprintf(why,cap,"fixture metadata unreadable");return -1;}
    strcpy(h->title,title);strcpy(h->name,"Fixture Game");strcpy(h->folder,"Fixture Game");
    strcpy(h->version,"01.000.000");strcpy(h->reference,"fixture/eboot.bin");
    h->words[0]=0x08050001;h->words[1]=0x02000009;return 0;
}
int qm_convert(const struct qm_config *cfg,const struct qm_host *h,struct qm_result *r,char *why,size_t cap) {
    (void)h;conversions++;
    if(!strcmp(scenario,"conversion")) {snprintf(why,cap,"fixture conversion failure");return -1;}
    snprintf(r->path,sizeof r->path,"%s/Fixture Game/" QM_MODULE,cfg->root);
    memset(r->sha256,'a',64);r->sha256[64]=0;
    r->reused=!strcmp(scenario,"cached");r->changed_bytes=4;return 0;
}
int main(int argc,char **argv) {
    if(argc!=2) return 100;
    scenario=argv[1];
    log_file=NULL;
    int rc=qm_payload_main();
    int success=!strcmp(scenario,"success") || !strcmp(scenario,"cached");
    if((rc==0)!=success || !closing || notifications!=1 || delays>9) return 101;
    if(success && (conversions!=1 || delays || scans!=2)) return 102;
    if(!success && strcmp(scenario,"conversion") && conversions) return 103;
    if(!strcmp(scenario,"conversion") && conversions!=10) return 104;
    FILE *f=fopen(QM_ROOT "/status.txt","r");if(!f) return 105;
    char body[2048]={0};fread(body,1,sizeof body-1,f);fclose(f);
    if(success && (!strstr(body,"Payload exiting") || !strstr(body,"Ready: Fixture Game"))) return 106;
    if(!success && strstr(body,"Ready:")) return 107;
    printf("Single-run lifecycle passed: %s (conversions %u, delays %u)\n",scenario,conversions,delays);
    return 0;
}
