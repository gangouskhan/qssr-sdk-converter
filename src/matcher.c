/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "matcher.h"
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include "sdk_metadata.h"

static int error(char *out,size_t size,const char *fmt,...) {
    va_list ap;va_start(ap,fmt);vsnprintf(out,size,fmt,ap);va_end(ap);return -1;
}
static int path(char *out,size_t size,const char *a,const char *b) {
    int n=snprintf(out,size,"%s/%s",a,b);return n>0 && (size_t)n<size;
}
int qm_directory(const char *p) {
    struct stat st;
    if(lstat(p,&st)) {
        if(errno!=ENOENT || mkdir(p,0755) || lstat(p,&st)) return 0;
    }
    return S_ISDIR(st.st_mode);
}
static int image(const char *name,uint8_t *data,struct qs_sdk_param *param) {
    struct stat before,after;
    if(lstat(name,&before) || !S_ISREG(before.st_mode) || before.st_size!=QM_MODULE_BYTES) return 0;
    int fd=open(name,O_RDONLY|O_NOFOLLOW|O_NONBLOCK);
    if(fd<0) return 0;
    if(fstat(fd,&after) || !S_ISREG(after.st_mode) || after.st_dev!=before.st_dev ||
       after.st_ino!=before.st_ino || after.st_size!=QM_MODULE_BYTES) {close(fd);return 0;}
    FILE *f=fdopen(fd,"rb");
    if(!f) {close(fd);return 0;}
    struct qs_offsets offsets;
    int ok=fread(data,1,QM_MODULE_BYTES,f)==QM_MODULE_BYTES && fgetc(f)==EOF &&
       !ferror(f) && qs_prx_offsets(f,QM_MODULE_BYTES,&offsets) &&
       !memcmp(&offsets,&qs_reference,sizeof offsets) &&
       qs_sdk_parameters(f,QM_MODULE_BYTES,0x61000002u,param);
    if(fclose(f)) ok=0;
    return ok;
}
static void digest(const uint8_t *data,char out[65]) {
    br_sha256_context c;uint8_t bytes[32];const char hex[]="0123456789abcdef";
    br_sha256_init(&c);br_sha256_update(&c,data,QM_MODULE_BYTES);br_sha256_out(&c,bytes);
    for(unsigned i=0;i<32;i++) {out[2*i]=hex[bytes[i]>>4];out[2*i+1]=hex[bytes[i]&15];}
    out[64]=0;
}
static int read_metadata(const char *name,const char *id,struct qm_host *h) {
    struct stat st;
    if(stat(name,&st) || !S_ISREG(st.st_mode) || st.st_size<=0 || st.st_size>65536) return 0;
    FILE *f=fopen(name,"rb");if(!f) return 0;
    char *data=malloc((size_t)st.st_size+1);int ok=0;
    if(data && fread(data,1,(size_t)st.st_size,f)==(size_t)st.st_size && !ferror(f)) {
        data[st.st_size]=0;ok=qm_metadata(data,(size_t)st.st_size,id,h);
    }
    free(data);fclose(f);return ok;
}
int qm_detect(const struct qm_config *cfg,const char *id,struct qm_host *out,char *why,size_t cap) {
    if(!qm_title_id(id)) return error(why,cap,"Unsupported or system title ID");
    for(unsigned pass=0;pass<2;pass++) {
        DIR *d=opendir(cfg->sandbox);
        if(!d) return error(why,cap,"Cannot read mounted applications: %d",errno);
        struct dirent *entry;int found=0,named=0;
        struct qs_sdk_pair pair={0};struct qm_host selected={0};
        while((entry=readdir(d))) {
            const char *m=entry->d_name;
            if(strlen(m)!=13 || memcmp(m,id,9) || m[9]!='_' ||
               m[10]<'0' || m[10]>'9' || m[11]<'0' || m[11]>'9' || m[12]<'0' || m[12]>'9') continue;
            char mount[512],reference[512],metadata[512];
            if(!path(mount,sizeof mount,cfg->sandbox,m) ||
               !path(reference,sizeof reference,mount,pass?"app0/sce_module/libc.prx":"app0/eboot.bin") ||
               !path(metadata,sizeof metadata,mount,"app0/sce_sys/param.json")) continue;
            struct qs_sdk_param p;
            if(!qs_sdk_file(reference,pass?0x61000002u:0x61000001u,&p)) continue;
            if(found && !qs_sdk_same(pair,p.words)) {
                closedir(d);return error(why,cap,"Mounted copies disagree about SDK values");
            }
            pair=p.words;found=1;
            struct qm_host h={0};
            if(!read_metadata(metadata,id,&h)) continue;
            h.words[0]=pair.abi;h.words[1]=pair.sdk;h.reference_kind=pass?2:1;
            strcpy(h.reference,reference);strcpy(h.parameters,metadata);
            if(!named || strcmp(h.reference,selected.reference)<0) selected=h;
            named=1;
        }
        closedir(d);
        if(named) {*out=selected;return 0;}
        if(found) return error(why,cap,"SDK found; waiting for a readable installed game name");
    }
    return error(why,cap,"Waiting for readable process or libc SDK parameters");
}
static int chmod_file(const char *p) {
    int fd=open(p,O_RDONLY|O_NOFOLLOW|O_NONBLOCK);
    if(fd<0) return 0;
    struct stat st;int ok=!fstat(fd,&st) && S_ISREG(st.st_mode) && st.st_nlink==1 && !fchmod(fd,0755);
    if(close(fd)) ok=0;return ok;
}
static int family(uint8_t *data,const struct qs_sdk_param *p,const uint8_t *source,const struct qs_sdk_param *original) {
    if(p->offset!=original->offset || p->offset>QM_MODULE_BYTES-8) return 0;
    uint8_t saved[8];memcpy(saved,data+p->offset,8);
    memcpy(data+p->offset,source+original->offset,8);
    int ok=!memcmp(data,source,QM_MODULE_BYTES);
    memcpy(data+p->offset,saved,8);return ok;
}
static void quote(FILE *f,const char *s) {
    fputc('"',f);
    for(;*s;s++) {
        unsigned c=(unsigned char)*s;
        if(c=='"' || c=='\\') {fputc('\\',f);fputc((int)c,f);}
        else if(c<32) fprintf(f,"\\u%04x",c);
        else fputc((int)c,f);
    }
    fputc('"',f);
}
static int metadata(const char *folder,const struct qm_host *h,const struct qm_result *r) {
    char target[768],temporary[768];struct stat st;
    if(!path(target,sizeof target,folder,"match.json") ||
       !path(temporary,sizeof temporary,folder,".match-XXXXXX")) return 0;
    if(!lstat(target,&st) && !S_ISREG(st.st_mode)) return 0;
    int fd=mkstemp(temporary);if(fd<0) return 0;
    FILE *f=fdopen(fd,"w");if(!f) {close(fd);unlink(temporary);return 0;}
    fputs("{\n  \"matcher_version\": \"" QM_VERSION "\",\n  \"game_name\": ",f);quote(f,h->name);
    fputs(",\n  \"game_folder\": ",f);quote(f,h->folder);
    fputs(",\n  \"title_id\": ",f);quote(f,h->title);
    fputs(",\n  \"game_version\": ",f);quote(f,h->version);
    fputs(",\n  \"sdk_reference\": ",f);quote(f,h->reference);
    fprintf(f,",\n  \"reference_kind\": \"%s\",\n  \"sdk_words\": [\"0x%08x\", \"0x%08x\"],\n",
            h->reference_kind==1?"process":"libc module",h->words[0],h->words[1]);
    fputs("  \"original_sha256\": \"" QM_ORIGINAL_SHA "\",\n  \"matched_sha256\": ",f);quote(f,r->sha256);
    fputs(",\n  \"module_path\": ",f);quote(f,r->path);
    fprintf(f,",\n  \"bytes\": %u,\n  \"changed_byte_count\": %d,\n  \"public_exports_checked\": 8,\n  \"mode\": \"0755\",\n  \"cache_reused\": %s\n}\n",
            QM_MODULE_BYTES,r->changed_bytes,r->reused?"true":"false");
    int ok=!fflush(f) && !ferror(f) && !fsync(fd);
    if(fclose(f)) ok=0;
    if(ok && !rename(temporary,target)) return 1;
    unlink(temporary);return 0;
}
int qm_convert(const struct qm_config *cfg,const struct qm_host *h,struct qm_result *r,char *why,size_t cap) {
    char original_path[768],folder[768],temporary[768],hash[65];
    uint8_t *source=NULL,*copy=NULL;int status=-1,fd=-1;FILE *f=NULL;
    struct qs_sdk_param p,q;struct stat st;
    memset(r,0,sizeof *r);temporary[0]=0;
    char normalized[192];
    if(!qm_title_id(h->title) || !h->words[0] || !h->words[1] ||
       !qm_folder_name(h->name,normalized,sizeof normalized) || strcmp(normalized,h->folder))
        return error(why,cap,"Invalid game identity or output folder");
    if(!qm_directory(cfg->root) || !path(folder,sizeof folder,cfg->root,"original") ||
       !qm_directory(folder) || !path(original_path,sizeof original_path,folder,QM_MODULE))
        return error(why,cap,"Original directory is unavailable");
    source=malloc(QM_MODULE_BYTES);copy=malloc(QM_MODULE_BYTES);
    if(!source || !copy) {error(why,cap,"Cannot allocate module verification buffers");goto done;}
    if(!image(original_path,source,&p)) {error(why,cap,"Original PRX is missing, unreadable, or its eight exports are invalid");goto done;}
    digest(source,hash);
    if(strcmp(hash,QM_ORIGINAL_SHA)) {error(why,cap,"Original PRX checksum differs from the supported untouched module");goto done;}
    memcpy(copy,source,QM_MODULE_BYTES);
    memcpy(copy+p.offset,h->words,8);
    for(size_t i=0;i<QM_MODULE_BYTES;i++) r->changed_bytes+=copy[i]!=source[i];
    digest(copy,r->sha256);
    if(!path(folder,sizeof folder,cfg->root,h->folder) || !qm_directory(folder) ||
       !path(r->path,sizeof r->path,folder,QM_MODULE)) {error(why,cap,"Cannot create named game folder");goto done;}
    if(!lstat(r->path,&st)) {
        if(!image(r->path,copy,&q) || st.st_nlink!=1 || !family(copy,&q,source,&p)) {
            error(why,cap,"An unrelated, linked, or invalid file already occupies the output path");goto done;
        }
        digest(copy,hash);
        if(!strcmp(hash,r->sha256)) {
            if(!chmod_file(r->path)) {error(why,cap,"Cannot set cached module mode 0755");goto done;}
            r->reused=1;goto publish;
        }
    } else if(errno!=ENOENT) {error(why,cap,"Cannot inspect output path: %d",errno);goto done;}
    memcpy(copy,source,QM_MODULE_BYTES);memcpy(copy+p.offset,h->words,8);
    if(!path(temporary,sizeof temporary,folder,".module-XXXXXX") || (fd=mkstemp(temporary))<0) {
        temporary[0]=0;error(why,cap,"Cannot create temporary module: %d",errno);goto done;
    }
    f=fdopen(fd,"wb");
    if(!f) {close(fd);fd=-1;error(why,cap,"Cannot open temporary module stream");goto done;}
    int written=fwrite(copy,1,QM_MODULE_BYTES,f)==QM_MODULE_BYTES && !fflush(f) &&
                !ferror(f) && !fchmod(fd,0755) && !fsync(fd);
    if(fclose(f)) written=0;f=NULL;fd=-1;
    if(!written || !image(temporary,copy,&q) || !family(copy,&q,source,&p)) {
        error(why,cap,"Temporary module failed write or export verification");goto done;
    }
    digest(copy,hash);
    if(strcmp(hash,r->sha256) || rename(temporary,r->path)) {error(why,cap,"Cannot publish verified module");goto done;}
    temporary[0]=0;
publish:
    if(!image(r->path,copy,&q)) {error(why,cap,"Published module verification failed");goto done;}
    digest(copy,hash);
    if(strcmp(hash,r->sha256) || !metadata(folder,h,r)) {error(why,cap,"Cannot publish conversion metadata");goto done;}
    status=0;
done:
    if(f) fclose(f);
    if(temporary[0]) unlink(temporary);
    free(source);free(copy);return status;
}
