/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include <stddef.h>
#include <stdint.h>
#define QM_VERSION "1.1.0"
#ifndef QM_ROOT
#define QM_ROOT "/data/qssrconversion"
#endif
#define QM_MODULE "libScePsmlMfsr2b.prx"
#define QM_MODULE_BYTES 927818u
#define QM_ORIGINAL_SHA "3e038374368d196c9bc42cc0167e80a63f29d4413d7110e4233b3bfb3ae25a18"
struct qm_config { const char *root, *sandbox; };
struct qm_host {
    char title[10],name[192],folder[192],version[40];
    char reference[512],parameters[512];
    uint32_t words[2];
    int reference_kind;
};
struct qm_result {
    char path[768],sha256[65];
    int reused,changed_bytes;
};
int qm_title_id(const char *title);
int qm_metadata(const char *json,size_t size,const char *title,struct qm_host *host);
int qm_folder_name(const char *name,char *out,size_t capacity);
int qm_detect(const struct qm_config *,const char *title,struct qm_host *,char *error,size_t);
int qm_convert(const struct qm_config *,const struct qm_host *,struct qm_result *,char *error,size_t);
int qm_directory(const char *path);
