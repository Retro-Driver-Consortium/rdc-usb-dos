/* DOS INIT results shared with the image (design record 0050). */
#ifndef RDCUINI2_H
#define RDCUINI2_H

#include "rdcucpu.h"
#include "rdcuikey.h"

#define RDCU_INI_MAGIC 0x49434452UL
#define RDCU_INI_VERSION 2
#define RDCU_INI_MAX_BLOCK 65536UL
#define RDCU_INI_UNAVAILABLE 1UL       /* zero-length result after a failed stream entry */

enum { RDCU_INI_SKIPPED, RDCU_INI_MISSING, RDCU_INI_READ, RDCU_INI_FAILED };
#define RDCU_INI_TOO_LONG 1
enum { RDCU_INI_DEFAULT, RDCU_INI_FILE, RDCU_INI_SWITCH, RDCU_INI_HOST, RDCU_INI_DROPPED, RDCU_INI_UNSUPPORTED };
enum {
    RDCU_INI_UNKNOWN = 1, RDCU_INI_RANGE, RDCU_INI_NUMBER, RDCU_INI_EMPTY,
    RDCU_INI_FLAG_ZERO, RDCU_INI_NO_SECTION, RDCU_INI_LINE_LONG,
    RDCU_INI_FILE_LONG, RDCU_INI_ANSWERED, RDCU_INI_REFUSES, RDCU_INI_DUPLICATE,
    RDCU_INI_TEST_ONLY, RDCU_INI_POOL_DEFAULT, RDCU_INI_CHANGED, RDCU_INI_NOT_SUPPORTED
};
#define RDCU_INI_NO_KEY 255
#define RDCU_INI_NAME_BYTES 16
#define RDCU_INI_MSG_MAX 64
#define RDCU_INI_DIAG_SIZE 320
#define RDCU_INI_CONSOLE_SIZE 480

#define RDCU_INI_STREAM_MAGIC 0x53494452UL
enum {
    RDCU_INI_STREAM_BEGIN, RDCU_INI_STREAM_LINE, RDCU_INI_STREAM_LONG,
    RDCU_INI_STREAM_EMIT, RDCU_INI_STREAM_END
};

#pragma pack(push, 1)
struct rdcu_ini_io {
    u8 event;
    u8 section;
    u16 line;
    u16 status;
    u8 long_file;
    u32 text;
    u32 path;
    u32 rows;
    u32 output;
    u32 size;
    u32 console;
    u32 bytes, hash, first_bytes, first_hash;
    u16 first_status;
    u8 first_long, reserved;
};

struct rdcu_ini_row {
    u32 value;
    u16 line;
    u8 source;
    u8 present;
    u32 offered;
};

struct rdcu_ini_result {
    u32 magic;
    u16 version;
    u16 key_count;
    u16 file_status;
    u16 flags;
    u16 settings;
    u16 errors;
    u32 path_lin;
    u16 msg_count;
    u16 msg_off;
    u16 omitted;
    struct rdcu_ini_row rows[RDCU_INI_KEY_COUNT];
};

struct rdcu_ini_msg {
    u16 line;
    u8 code;
    u8 key_index;
    u32 value;
    u32 offered;
    char name[RDCU_INI_NAME_BYTES];
};
#pragma pack(pop)

u32 rdcu_ini_stream(struct rdcu_ini_io *io);
void rdcu_ini_init(const struct rdcu_ini_result *in, u32 len, void *work, u32 work_len);
const struct rdcu_ini_row *rdcu_ini_key(unsigned key);
const struct rdcu_ini_row *rdcu_ini_contract(unsigned id);
void rdcu_ini_xhci_switch(u32 timeout);
struct rdcu_hcsw;
void rdcu_ini_xhci_rules(const struct rdcu_hcsw *in);
void rdcu_ini_log_value(const struct rdcu_ini_row *row, u32 value, unsigned source);

#endif
