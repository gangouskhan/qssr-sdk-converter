/* Standalone declarations for the unmodified VI.QSSR metadata reader.
 * GPL-3.0-or-later. This tool contains no renderer or process patching. */
#pragma once
#include <stddef.h>
#include <stdint.h>
#define QS_MODULE_NAME "libScePsmlMfsr2b"
enum qs_module_result {
    QS_FILE_OK, QS_FILE_MISSING, QS_FILE_UNREADABLE, QS_FILE_INVALID, QS_FILE_UNTESTED
};
