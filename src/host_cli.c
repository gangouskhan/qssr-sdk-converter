/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "matcher.h"
#include <stdio.h>
#include <string.h>

int main(int argc,char **argv) {
    struct qm_config cfg={QM_ROOT,"/mnt/sandbox"};const char *title=NULL;
    for(int i=1;i<argc;i++) {
        if(i+1>=argc) return 2;
        if(!strcmp(argv[i],"--root")) cfg.root=argv[++i];
        else if(!strcmp(argv[i],"--sandbox")) cfg.sandbox=argv[++i];
        else if(!strcmp(argv[i],"--title")) title=argv[++i];
        else return 2;
    }
    if(!title) return 2;
    struct qm_host host={0};struct qm_result result={0};char error[512];
    if(qm_detect(&cfg,title,&host,error,sizeof error) ||
       qm_convert(&cfg,&host,&result,error,sizeof error)) {
        fprintf(stderr,"%s\n",error);return 1;
    }
    printf("%s\n%s\n%s\n",host.name,result.path,result.sha256);
    return 0;
}
