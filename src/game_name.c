/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "matcher.h"
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#define JSMN_STATIC
#define JSMN_STRICT
#include "jsmn/jsmn.h"

int qm_title_id(const char *s) {
    if(strlen(s)!=9 || !memcmp(s,"NPXS",4) || !memcmp(s,"CUSA",4)) return 0;
    for(unsigned i=0;i<9;i++)
        if(i<4 ? (s[i]<'A' || s[i]>'Z') : (s[i]<'0' || s[i]>'9')) return 0;
    return 1;
}
static int hex4(const char *p,uint32_t *v) {
    *v=0;
    for(int i=0;i<4;i++) {
        unsigned c=(unsigned char)p[i],x;
        if(c>='0' && c<='9') x=c-'0';
        else if(c>='a' && c<='f') x=c-'a'+10;
        else if(c>='A' && c<='F') x=c-'A'+10;
        else return 0;
        *v=(*v<<4)|x;
    }
    return 1;
}
static int utf8(const char *s,size_t n,uint32_t *cp,size_t *used) {
    unsigned c=(unsigned char)s[0],count; uint32_t v,min;
    if(c<128) { *cp=c;*used=1;return 1; }
    if(c>=0xc2 && c<=0xdf) {count=2;v=c&31;min=0x80;}
    else if(c>=0xe0 && c<=0xef) {count=3;v=c&15;min=0x800;}
    else if(c>=0xf0 && c<=0xf4) {count=4;v=c&7;min=0x10000;}
    else return 0;
    if(count>n) return 0;
    for(unsigned i=1;i<count;i++) {
        unsigned b=(unsigned char)s[i];
        if((b&0xc0)!=0x80) return 0;
        v=(v<<6)|(b&63);
    }
    if(v<min || v>0x10ffff || (v>=0xd800 && v<=0xdfff)) return 0;
    *cp=v;*used=count;return 1;
}
static int emit(char *out,size_t cap,size_t *n,uint32_t c) {
    unsigned char b[4];size_t count;
    if(!c || c>0x10ffff || (c>=0xd800 && c<=0xdfff)) return 0;
    if(c<0x80) {b[0]=(unsigned char)c;count=1;}
    else if(c<0x800) {b[0]=0xc0|(c>>6);b[1]=0x80|(c&63);count=2;}
    else if(c<0x10000) {b[0]=0xe0|(c>>12);b[1]=0x80|((c>>6)&63);b[2]=0x80|(c&63);count=3;}
    else {b[0]=0xf0|(c>>18);b[1]=0x80|((c>>12)&63);b[2]=0x80|((c>>6)&63);b[3]=0x80|(c&63);count=4;}
    if(count>=cap-*n) return 0;
    memcpy(out+*n,b,count);*n+=count;return 1;
}
static int decode_string(const char *json,const jsmntok_t *t,char *out,size_t cap) {
    if(t->type!=JSMN_STRING || !cap) return 0;
    size_t n=0;
    for(int p=t->start;p<t->end;) {
        uint32_t c;size_t used;
        if(json[p]!='\\') {
            if(!utf8(json+p,(size_t)(t->end-p),&c,&used)) return 0;
            p+=(int)used;
        } else {
            if(++p>=t->end) return 0;
            char e=json[p++];
            if(e=='u') {
                if(p+4>t->end || !hex4(json+p,&c)) return 0;
                p+=4;
                if(c>=0xd800 && c<=0xdbff) {
                    uint32_t low;
                    if(p+6>t->end || json[p]!='\\' || json[p+1]!='u' ||
                       !hex4(json+p+2,&low) || low<0xdc00 || low>0xdfff) return 0;
                    c=0x10000+((c-0xd800)<<10)+(low-0xdc00);p+=6;
                }
            } else {
                switch(e) {
                case '"':case '\\':case '/':c=(unsigned)e;break;
                case 'b':c=8;break;case 'f':c=12;break;case 'n':c=10;break;
                case 'r':c=13;break;case 't':c=9;break;default:return 0;
                }
            }
        }
        if(!emit(out,cap,&n,c)) return 0;
    }
    out[n]=0;return 1;
}
static int string(const char *json,const jsmntok_t *t,char *out,size_t cap) {
    if(!cap) return 0;
    int ok=decode_string(json,t,out,cap);
    if(!ok) out[0]=0;
    return ok;
}
static int next(const jsmntok_t *t,int count,int index) {
    int end=t[index].end;
    for(++index;index<count && t[index].start<end;index++) {}
    return index;
}
static int field(const char *j,const jsmntok_t *t,int count,int object,const char *key) {
    if(object<0 || object>=count || t[object].type!=JSMN_OBJECT) return -1;
    int found=-1;
    for(int i=object+1;i<count && t[i].start<t[object].end;) {
        char name[128];
        if(i+1>=count || !string(j,t+i,name,sizeof name)) return -2;
        if(!strcmp(name,key)) {if(found!=-1) return -2;found=i+1;}
        i=next(t,count,i+1);
    }
    return found;
}
int qm_folder_name(const char *name,char *out,size_t cap) {
    size_t n=0,length=strlen(name);
    for(size_t i=0;i<length;) {
        uint32_t c;size_t used;
        if(!utf8(name+i,length-i,&c,&used)) return 0;
        i+=used;
        if(c<32 || c==127 || (c>=0x80 && c<=0x9f) ||
           (c>=0x202a && c<=0x202e) || (c<128 && strchr("/\\:*?\"<>|",(int)c))) c='_';
        if(c==' ' && (!n || out[n-1]==' ')) continue;
        if(!emit(out,cap,&n,c)) return 0;
    }
    while(n && (out[n-1]==' ' || out[n-1]=='.')) --n;
    if(!n) return 0;
    out[n]=0;
    if(!strcmp(out,".") || !strcmp(out,"..") || qm_title_id(out)) return 0;
    char reserved[16];
    if(n<sizeof reserved) {
        for(size_t i=0;i<=n;i++) reserved[i]=(out[i]>='A' && out[i]<='Z')?out[i]+32:out[i];
        if(!strcmp(reserved,"original")) return 0;
    }
    return 1;
}
static int title(const char *j,const jsmntok_t *t,int n,int object,char *out,size_t cap) {
    int i=field(j,t,n,object,"titleName");
    return i>=0 && string(j,t+i,out,cap) && out[0];
}
int qm_metadata(const char *j,size_t size,const char *id,struct qm_host *host) {
    if(!size || size>65536 || !qm_title_id(id)) return 0;
    jsmntok_t *t=calloc(4096,sizeof *t);
    if(!t) return 0;
    jsmn_parser parser;jsmn_init(&parser);
    int n=jsmn_parse(&parser,j,size,t,4096),ok=0;
    if(n<1 || t[0].type!=JSMN_OBJECT || next(t,n,0)!=n) goto done;
    for(size_t i=(size_t)t[0].end;i<size;i++)
        if(j[i]!=' ' && j[i]!='\r' && j[i]!='\n' && j[i]!='\t') goto done;
    char value[64];int i=field(j,t,n,0,"titleId");
    if(i==-2 || (i>=0 && (!string(j,t+i,value,sizeof value) || strcmp(value,id)))) goto done;
    strcpy(host->title,id);
    strcpy(host->version,"unspecified");
    i=field(j,t,n,0,"contentVersion");
    if(i==-2 || (i>=0 && !string(j,t+i,host->version,sizeof host->version))) goto done;
    int local=field(j,t,n,0,"localizedParameters");
    if(local==-2) goto done;
    host->name[0]=0;
    if(local>=0 && t[local].type==JSMN_OBJECT) {
        const char *preferred[]={"en-US","en-GB"};
        for(unsigned p=0;p<2 && !host->name[0];p++) {
            i=field(j,t,n,local,preferred[p]);
            if(i==-2) goto done;
            if(i>=0) (void)title(j,t,n,i,host->name,sizeof host->name);
        }
        i=field(j,t,n,local,"defaultLanguage");
        if(i==-2) goto done;
        if(!host->name[0] && i>=0 && string(j,t+i,value,sizeof value)) {
            i=field(j,t,n,local,value);
            if(i==-2) goto done;
            if(i>=0) (void)title(j,t,n,i,host->name,sizeof host->name);
        }
        for(i=local+1;!host->name[0] && i<n && t[i].start<t[local].end;i=next(t,n,i+1))
            if(i+1<n && t[i+1].type==JSMN_OBJECT)
                (void)title(j,t,n,i+1,host->name,sizeof host->name);
    }
    if(!host->name[0]) (void)title(j,t,n,0,host->name,sizeof host->name);
    if(!host->name[0] || !qm_folder_name(host->name,host->folder,sizeof host->folder)) goto done;
    ok=1;
done:
    free(t);return ok;
}
