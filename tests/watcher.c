#define SYS_thr_set_name 464
#define main qm_payload_main
#include "../src/main.c"
#undef main

static unsigned char process_records[2192];
static int invalid_title;
int sceKernelGetAppInfo(pid_t pid,void *info) {
    if(pid!=93) return -1;
    memset(info,0,256);
    memcpy((unsigned char *)info+0x10,invalid_title?"PPSA_BAD_":"PPSA99962",9);
    return 0;
}
int sysctl(const int *mib,unsigned n,void *out,size_t *bytes,const void *in,size_t input_bytes) {
    (void)in;(void)input_bytes;
    if(n!=4 || mib[2]!=KERN_PROC_PROC) return -1;
    if(!out) {*bytes=sizeof process_records;return 0;}
    if(*bytes<sizeof process_records) return -1;
    memcpy(out,process_records,sizeof process_records);*bytes=sizeof process_records;return 0;
}
int main(void) {
    struct kinfo_proc system={.ki_structsize=1096,.ki_pid=92,.ki_start={9,10}};
    struct kinfo_proc game={.ki_structsize=1096,.ki_pid=93,.ki_start={10,20}};
    strcpy(system.ki_comm,"SceShellCore");strcpy(game.ki_comm,"eboot.bin");
    memcpy(process_records,&system,sizeof system);memcpy(process_records+1096,&game,sizeof game);
    struct process result[16];struct scan scan;
    if(processes(result,&scan)!=1 || result[0].pid!=93 || strcmp(result[0].title,"PPSA99962") ||
       result[0].start.tv_sec!=10 || result[0].start.tv_usec!=20) return 1;
    invalid_title=1;
    if(processes(result,&scan)!=0 || scan.rejected!=1) return 2;
    invalid_title=0;
    memset(process_records,0,4);
    if(processes(result,&scan)!=-1 || scan.error!=EINVAL) return 3;
    puts("Process discovery: app-info title offset, variable process-record stride and invalid metadata checks passed");
    return 0;
}
