/* rdcurpt.c - RDCUCORE.BIN: the lines RDCUDOS.SYS prints at INIT of what it found and of
   the self-test (the XMS driver and block, the counter, the switch, the self-test, the
   XMS driver's view of the block, the stack and the calls, the segment), worded here from
   the shell's facts (design record 0002, section 4.50) so that their text and code leave
   the shell's 64 KB segment, which keeps record 0050's room floors with design record
   0051's DOS part in it.

   Written new in rdc-usb-dos; not from WINUSB. Included by rdcutest.c, whose init entry
   calls rp_report when its parameters carry RDCU_REPORT_MAGIC; built alone by
   tests/dos-host/rptmodel.c. The lines, their words and their order are those the shell
   printed before; an error line starts with 01h, which the shell does not print and which
   turns its quiet mode off (rdcuinit.inc, rp_text). */
int RdcuClUtFormat(char *buf, int size, const char *fmt, ...);
int RdcuClUtFormatV(char *buf, int size, const char *fmt, va_list ap);

static char *rp_b;
static int rp_n, rp_size;

static void rp_put(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    rp_n += RdcuClUtFormatV(rp_b + rp_n, rp_size - rp_n, fmt, ap);
    va_end(ap);
}

/* a BCD version, as d.dd */
static void rp_bcd(u32 v)
{
    rp_put("%X.%02X", (v >> 8) & 15, v & 255);
}

/* the ticks of a call as microseconds where the counter's rate is known and the
   quotient fits in 32 bits, else as ticks */
static void rp_us(u32 t, u32 khz)
{
    u32 hi = ((t >> 16) * 1000UL + (((t & 0xFFFFUL) * 1000UL) >> 16)) >> 16;
    if (khz == 0 || hi >= khz) rp_put("%lu ticks", t);
    else rp_put("%lu us", rdcu_muldiv(t, 1000UL, khz));
}

/* 0: the self-test and the XMS view as expected; 1: not, or the init entry failed */
static u32 rp_report(const struct rdcu_report_io *r, const struct rdcu_params *p)
{
    const struct rdcu_test *t = (const struct rdcu_test *)r->test_lin;
    const struct rdcu_shell *sh = (const struct rdcu_shell *)p->shell_lin;
    rp_b = (char *)r->text_lin;
    rp_size = (int)r->text_size;
    rp_n = 0;
    rp_put("RDCUDOS: XMS driver version ");
    rp_bcd(r->xms_ver);
    rp_put(", revision ");
    rp_bcd(r->xms_rev);
    rp_put("\r\nRDCUDOS: XMS block of %lu KB locked at physical %08lXh; page directory at %08lXh; "
           "image %lu bytes with BSS and stack\r\n", r->emb_kb, r->emb_phys, r->pd_phys, r->img);
    if (p->flags & RDCU_PF_TSC) rp_put("RDCUDOS: time stamp counter, %lu kHz\r\n", sh->khz);
    else rp_put("RDCUDOS: no time stamp counter: the PIT clock; the shell counts its calls and does not "
                "time them\r\n");
    if (r->init_ret != 0) {
        rp_put("\1RDCUDOS: the init entry failed: %08lX\r\n", r->init_ret);
        return 1;
    }
    if (r->vcpi) {
        rp_put("RDCUDOS: V86 mode, VCPI version ");
        rp_bcd(r->vcpi_ver);
        rp_put(": the VCPI switch\r\n");
    } else {
        rp_put("RDCUDOS: real mode: the raw switch, A20 %s\r\n", r->a20 == 0 ? "was on" :
               r->a20 == 1 ? "turned on by XMS local enable and put back" : "turned on by port 92h and put back");
    }
    if (r->test_ret == 0 && t->failed == 0)
        rp_put("RDCUDOS: self-test passed: stack, data, BSS, %lu bytes of locked memory written and read back, "
               "a second mapping, the clock, the shell's data\r\n", t->pool_bytes);
    else
        rp_put("\1RDCUDOS: self-test FAILED: checks failed %02lXh of %02lX\r\n", t->failed & 255, t->run & 255);
    rp_put(r->xview ? "RDCUDOS: the XMS driver's view of the block holds the pattern\r\n" :
           "\1RDCUDOS: the XMS driver's view of the block does NOT hold the pattern\r\n");
    rp_put("RDCUDOS: core stack used %lu of %lu bytes; calls: init ", t->stack_used, t->stack_hi - t->stack_lo);
    rp_us(sh->last[0], sh->khz);
    rp_put(", self-test ");
    rp_us(sh->last[1], sh->khz);
    rp_put("\r\nRDCUDOS: at segment %04lXh, resident %lu bytes\r\n", (u32)r->seg, (u32)r->res);
    return r->test_ret != 0 || t->failed != 0 || !r->xview;
}
