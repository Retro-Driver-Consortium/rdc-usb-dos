; DOS INIT results shared with the image (design record 0050).
%ifndef RDCUINI2_INC
%define RDCUINI2_INC

RDCU_INI_MAGIC equ 49434452h
RDCU_INI_VERSION equ 2
RDCU_INI_MAX_BLOCK equ 65536
RDCU_INI_UNAVAILABLE equ 1
RDCU_INI_SKIPPED equ 0
RDCU_INI_MISSING equ 1
RDCU_INI_READ equ 2
RDCU_INI_FAILED equ 3
RDCU_INI_TOO_LONG equ 1
RDCU_INI_DEFAULT equ 0
RDCU_INI_FILE equ 1
RDCU_INI_SWITCH equ 2
RDCU_INI_HOST equ 3
RDCU_INI_DROPPED equ 4
RDCU_INI_UNSUPPORTED equ 5
RDCU_INI_UNKNOWN equ 1
RDCU_INI_RANGE equ 2
RDCU_INI_NUMBER equ 3
RDCU_INI_EMPTY equ 4
RDCU_INI_FLAG_ZERO equ 5
RDCU_INI_NO_SECTION equ 6
RDCU_INI_LINE_LONG equ 7
RDCU_INI_FILE_LONG equ 8
RDCU_INI_ANSWERED equ 9
RDCU_INI_REFUSES equ 10
RDCU_INI_DUPLICATE equ 11
RDCU_INI_TEST_ONLY equ 12
RDCU_INI_POOL_DEFAULT equ 13
RDCU_INI_NO_KEY equ 255
RDCU_INI_NAME_BYTES equ 16

struc rdcu_ini_result
    .magic resd 1
    .version resw 1
    .key_count resw 1
    .file_status resw 1
    .flags resw 1
    .settings resw 1
    .errors resw 1
    .path_lin resd 1
    .msg_count resw 1
    .msg_off resw 1
    .omitted resw 1
    .rows:
endstruc

struc rdcu_ini_row
    .value resd 1
    .line resw 1
    .source resb 1
    .present resb 1
    .offered resd 1
endstruc

struc rdcu_ini_msg
    .line resw 1
    .code resb 1
    .key_index resb 1
    .value resd 1
    .offered resd 1
    .name resb RDCU_INI_NAME_BYTES
endstruc

RDCU_INI_STREAM_MAGIC equ 53494452h
RDCU_INI_STREAM_BEGIN equ 0
RDCU_INI_STREAM_LINE equ 1
RDCU_INI_STREAM_LONG equ 2
RDCU_INI_STREAM_EMIT equ 3
RDCU_INI_STREAM_END equ 4
RDCU_INI_CONSOLE_SIZE equ 480

struc rdcu_ini_io
    .event resb 1
    .section resb 1
    .line resw 1
    .status resw 1
    .long_file resb 1
    .text resd 1
    .path resd 1
    .rows resd 1
    .output resd 1
    .size resd 1
    .console resd 1
    .bytes resd 1
    .hash resd 1
    .first_bytes resd 1
    .first_hash resd 1
    .first_status resw 1
    .first_long resb 1
    .reserved resb 1
endstruc

%endif
