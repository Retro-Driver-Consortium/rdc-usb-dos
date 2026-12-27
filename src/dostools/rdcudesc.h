/*
 * rdcudesc.h - a USB device's descriptors decoded field by field, with their bytes,
 * for the DOS tool's /D (design record 0012, section 2.2, question 186 (b)). From
 * rdc-usb-windows' src/tree/rdcu_tr_core.h (commit 40662f9), which is xHCI98 3.6.0.0's
 * xhcitr/tr_core.h (commit 044021d), its lines placed by scripts/arrival/tree-ranges.json.
 * C89; 16-bit in RDCUTRDO.EXE (large model: every pointer far), 32-bit in the host test.
 */
#ifndef RDCUDESC_H
#define RDCUDESC_H

#include <stddef.h>

typedef unsigned long TR_U32;

/* A bounded text buffer. Every '\n' written becomes CR LF, the form the
 * details pane's edit control and the report file both take. */
typedef struct _TR_TEXT {
    char *Buf;
    size_t Cap;
    size_t Len;
    int Overflow;
    /* Record 0012, D1: where set, the text so far is handed to Sink (at its last line
     * break where it has one) when the next character would not fit, and the buffer
     * starts again: nothing is cut and Overflow stays clear. NULL by tr_text_init. */
    void (*Sink)(void *ctx, const char *s, size_t n);
    void *SinkCtx;
} TR_TEXT;

void tr_text_init(TR_TEXT *t, char *buf, size_t cap);
void tr_put(TR_TEXT *t, const char *s);
/* The text still held handed to the sink, and the buffer emptied; nothing where no
 * sink is set (record 0012, D1). */
void tr_text_flush(TR_TEXT *t);

/* What a cut text ends with (tr_text_mark_cut), CR LF included. */
#define TR_CUT_MARK             "\r\n[cut: the text did not fit]\r\n"

/* When t overflowed: its end given up, at a line break where one is near,
 * so that TR_CUT_MARK fits whole, and the mark written there. Overflow
 * stays set. Nothing when it did not, or Cap cannot hold the mark. */
void tr_text_mark_cut(TR_TEXT *t);

/* A small printf: %s %c %d %u %x %X, each with an optional '-' or '0' flag,
 * a width and an 'l' size; %% a percent sign. Nothing else. */
void tr_printf(TR_TEXT *t, const char *fmt, ...);

/* Hex bytes, 16 to a line, each line indented by `indent` spaces. */
void tr_hex(TR_TEXT *t, const unsigned char *b, size_t n, int indent);

/* ---- descriptors (USB 2.0 chapter 9, USB 3.2 chapter 9) ------------------- */

const char *tr_class_name(unsigned int cls);

/* Each decodes field by field, then lists the bytes; anything short or
 * malformed is said so and the bytes still listed. */
void tr_dec_device(TR_TEXT *t, const unsigned char *d, size_t n);
void tr_dec_config(TR_TEXT *t, const unsigned char *d, size_t n);
void tr_dec_bos(TR_TEXT *t, const unsigned char *d, size_t n);
void tr_dec_hub(TR_TEXT *t, const unsigned char *d, size_t n);

#endif
