/* SDK parameter reader from VI.QSSR sdkmatch2, GPL-3.0-or-later. */
#pragma once
#include "vi_qssr/verify.h"
struct qs_sdk_pair { uint32_t abi,sdk; };
struct qs_sdk_param { uint64_t offset; struct qs_sdk_pair words; };
struct qs_sdk_host { struct qs_sdk_pair words; char path[256]; };
_Static_assert(sizeof(struct qs_sdk_pair)==8,"SDK metadata is two u32 words");

static int qs_sdk_read(FILE *f,uint64_t length,uint64_t offset,void *out,size_t n) {
    return offset<=LONG_MAX && qs_in_range(offset,n,length) &&
           !fseek(f,(long)offset,SEEK_SET) && fread(out,1,n,f)==n;
}

/* Resolve a physical file offset through program headers and SELF mappings.
   Compressed or unreadable parameters are left for the normal load path. */
static int qs_sdk_parameters(FILE *f,uint64_t length,uint32_t kind,struct qs_sdk_param *out) {
    struct qs_self_header self;
    struct qs_self_segment segments[64];
    struct qs_elf_header elf;
    struct qs_phdr ph[64];
    uint64_t start=0;
    unsigned mappings=0;
    if (!qs_sdk_read(f,length,0,&self,sizeof self)) return 0;
    if (self.magic!=0x464c457fu) {
        if ((self.magic!=0xeef51454u && self.magic!=0x1d3d154fu) ||
            !self.count || self.count>64 || self.size>length ||
            !qs_sdk_read(f,length,sizeof self,segments,self.count*sizeof *segments)) return 0;
        mappings=self.count;
        start=sizeof self+mappings*sizeof *segments;
    }
    if (!qs_sdk_read(f,length,start,&elf,sizeof elf) ||
        memcmp(elf.ident,"\177ELF\2\1",6) || elf.machine!=62 ||
        elf.phoff<sizeof elf || elf.phsize!=sizeof *ph || !elf.count || elf.count>64 ||
        !qs_in_range(start,elf.phoff,length) ||
        !qs_sdk_read(f,length,start+elf.phoff,ph,elf.count*sizeof *ph)) return 0;
    const struct qs_phdr *parameter=NULL;
    for (unsigned i=0;i<elf.count;i++) if (ph[i].type==kind) {
        if (parameter) return 0;
        parameter=ph+i;
    }
    if (!parameter || parameter->filesz<24) return 0;
    uint64_t offset=parameter->offset;
    if (mappings) {
        unsigned found=0;
        for (unsigned i=0;i<mappings;i++) {
            const struct qs_self_segment *s=segments+i;
            unsigned index=(s->flags>>20)&0xfff;
            if (!(s->flags&0x800) || index>=elf.count) continue;
            const struct qs_phdr *h=ph+index;
            if (h->type!=1 || parameter->va<h->va ||
                !qs_in_range(parameter->va-h->va,24,h->filesz)) continue;
            uint64_t delta=parameter->va-h->va;
            if ((s->flags&2) || s->stored!=s->size || s->size!=h->filesz ||
                !qs_in_range(delta,24,s->stored) || !qs_in_range(s->offset,s->stored,length)) return 0;
            if (found++) return 0;
            offset=s->offset+delta;
        }
        if (!found) return 0;
    }
    struct { uint64_t size; uint32_t magic,version; struct qs_sdk_pair words; } data;
    uint32_t magic=kind==0x61000001u ? 0x4942524fu : 0x3c13f4bfu;
    if (!qs_sdk_read(f,length,offset,&data,sizeof data) || data.magic!=magic ||
        data.size!=parameter->filesz || !data.words.abi || !data.words.sdk) return 0;
    *out=(struct qs_sdk_param){offset+16,data.words};
    return 1;
}

static int qs_sdk_file(const char *path,uint32_t kind,struct qs_sdk_param *out) {
    FILE *f=fopen(path,"rb");
    if (!f) return 0;
    long length=fseek(f,0,SEEK_END) ? -1 : ftell(f);
    int ok=length>=0 && qs_sdk_parameters(f,(uint64_t)length,kind,out);
    fclose(f);
    return ok;
}

static int qs_sdk_same(struct qs_sdk_pair a,struct qs_sdk_pair b) {
    return a.abi==b.abi && a.sdk==b.sdk;
}

