#pragma once
#include <stddef.h>
enum { CTL_KERN=1,KERN_PROC=14,KERN_PROC_PROC=8 };
int sysctl(const int *,unsigned,void *,size_t *,const void *,size_t);
