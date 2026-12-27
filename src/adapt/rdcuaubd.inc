/* rdcuaubd.inc - the binding of the audio and MIDI classes to the sound engine
   (design record 0035, section 5, step S2c), included by the DOS host's
   rdcuclb.c and by the sound part of the enhanced mode driver
   (src/win386/rdcuvsnc.c), so that both bind a device the same way.

   The file that includes it has the class contract's headers, those of the
   audio and MIDI bridges, rdcu_audio_open_idle's declaration, and gives:
     static void aud_refused(const char *what, ULONG held, ULONG restart,
                             ULONG refill, ULONG late);   a stream not admitted
     static void aud_row_refused(void);                   no class row
     static int aud_split(RDCU_DEV *d, const RDCU_DEV_INFO *di);
                             a full-speed pipe whose controller splits it
     static int aud_bdf(RDCU_DEV *d, u32 *bdf);   the controller's bus, device
                             and function; 0: not known
     static u32 aud_ticks(void);                  a stream's time, for the log
     static int aud_left_out(const char *line);   sound is left out: the line
                             that says so is written and no device is taken
     void rdcu_audio_restore(int number), rdcu_audio_forget(int number).
   audio_register() answers nonzero where no audio row could be registered. */

/* Record 0035, S2c. A slot owns its bridge until engine shutdown. The
   bridge includes both 64 KB rings. Use the class allocator so the
   heap is tried first, with one contiguous page run as fallback
   (record 0036, questions 1033 and 1170). */
struct audio_identity {
    u16 vid, pid;
    u8 iface, serial_len, depth;
    u8 serial[255];
    u32 bdf, ports[8];
};

static struct audio_slot {
    struct audio_identity key;
    RDCU_DEV *device;
    RDCUCL_HOST *host;
    RDCU_AUBR *bridge;
    UCHAR refused[2]; /* Zero when armed, otherwise the last reason. */
} audio_slots[MAXADEV];

static RDCUCL_CLASS AudioClass;
static void audio_detach(RDCUCL_INST *inst);
/* The allocated plan is the memory admission. The class buffers, all
   adapter slots (including growth) and both controller pipes have already
   been allocated at this point, through their normal heap and DMA paths.
   Refusal here unwinds them before the first submit (class record 0105). */
/* the estimates the admission holds its measured figures to (rdcuclad.c) */
#define AUD_LATE_MS     93UL
#define AUD_REFILL_MS   2UL

static RDCUCL_STATUS audio_admit(PVOID ctx, ULONG dir, RDCUAU_ES_PLAN *plan)
{
    struct audio_slot *slot = ctx;
    RDCU_ISO_INFO info;
    ULONG held, late, refill, restart = 0, growth, fits, max_ms;
    static const char *const reasons[] = {
        "data pipe", "queue growth", "timing headroom", "feedback pipe"
    };
    UCHAR reason = 1;

    held = (plan->SpanUs / 1000) * plan->Queue +
           (plan->SpanUs % 1000) * plan->Queue / 1000;
    RdcuClAcIsoTiming(&late, &refill);
    /* A measured figure may refuse no more than the estimates the first start is
       admitted by: the largest is kept for the whole session, and a gap in the
       service between two sounds reads as lateness or a slow refill, which
       refused every later start. A real delay above the estimate costs a gap
       in the sound that meets it; a refusal costs every later sound. */
    if (late > AUD_LATE_MS) late = AUD_LATE_MS;
    if (refill > AUD_REFILL_MS) refill = AUD_REFILL_MS;
    if (RdcuClAcIsoInfo(plan->DataPipe, &info, TRUE) != RDCU_OK)
        goto refused;
    restart = info.Lead;
    if (!(info.Flags & RDCU_ISOF_MOVES)) restart += 6;
    if (!info.IntervalUframes || plan->Packets > info.MaxPackets ||
        plan->Capacity > info.MaxPacketBytes ||
        plan->SpanUs != plan->Packets * info.IntervalUframes * 125UL)
        goto refused;
    /* Core record 0063, section 5. For xHCI each packet takes one
       TRB plus another if it crosses a page in its aligned bounce slot. */
    growth = plan->Packets;
    if (info.Flags & RDCU_ISOF_MOVES)
        growth += (plan->TransferBytes - 1) / RDCU_PAGE_SIZE;
    /* The queue must fit the grant. Its room to grow is cut to what is left. */
    reason = 2;
    fits = info.MaxPackets / growth;
    if (plan->Queue > fits)
        goto refused;
    if (plan->QueueMax > fits) plan->QueueMax = fits;
    max_ms = (plan->SpanUs / 1000) * plan->QueueMax +
             ((plan->SpanUs % 1000) * plan->QueueMax + 999) / 1000;
    if (info.Span && max_ms + restart > info.Span)
        goto refused;
    /* Admit against the kept service and refill bounds (record 0035). */
    reason = 3;
    if (held <= restart || held - restart <= refill || held - restart - refill <= late)
        goto refused;
    reason = 4;
    if (plan->FbPipe != NULL &&
        (RdcuClAcIsoInfo(plan->FbPipe, &info, FALSE) != RDCU_OK ||
         info.MaxPackets < RDCUAU_ES_FB_SLOTS * RDCUAU_ES_FB_PACKETS))
        goto refused;
    slot->refused[dir] = 0;
    return RDCUCL_OK;

refused:
    if (slot->refused[dir] != reason) {
        slot->refused[dir] = reason;
        aud_refused(reasons[reason - 1], held, restart, refill, late);
    }
    return RDCUCL_E_REFUSED;
}

static const RDCU_AUBR_CFG audio_queue = { 150, 10, 0, audio_admit, NULL };

extern void (*rdcu_audio_open_idle)(int dev, int dir);

static void audio_clear_refusal(int dev, int dir)
{
    unsigned i;

    for (i = 0; i < MAXADEV; i++) {
        struct audio_slot *slot = &audio_slots[i];

        if (slot->host != NULL && slot->bridge != NULL && slot->bridge->Glue.Dev.index == dev) {
            slot->refused[dir] = 0;
            return;
        }
    }
}

void rdcu_audio_restore(int number);
void rdcu_audio_forget(int number);

/* A device that arrives keeps the levels it has: the engine gives a new device
   full volume and owes it to the device, which would turn a quiet device up by
   itself. Its volume controls are not written; the engine takes their levels, so
   that the mixer shows what the device has, and a saved record or the user
   decides. */

/* The engine's linear value (1 to 65535) of an attenuation in 1/100 dB, never
   louder than asked: steps of 0.1 and 0.01 dB for what is left of 6.02 dB
   (each step's factor rounded down), then halved for each 6.02 dB. Its own curve: this file is in the base, the
   engine (aeng_att_cdb) in the sound part, which a load without sound leaves
   out. tests/dos-host/audclass.py holds it against the engine's. */
static u32 audio_linear(u32 cdb)
{
    u32 v = 65535, n;

    if (cdb) cdb += 2;          /* the engine's own figure is rounded down */
    for (n = cdb % 602 / 10; n; n--) v = v * 64780UL >> 16;     /* -0.1 dB */
    for (n = cdb % 602 % 10; n; n--) v = v * 65460UL >> 16;     /* -0.01 dB */
    n = cdb / 602;
    v = n < 16 ? v >> n : 0;
    return v ? v : 1;
}

#define AUD_CHANNELS_MOST   8

static void audio_level_keep(struct audio_slot *slot, int number)
{
    struct adev *a = adev_get(number);
    UAC_VOL_RANGE range;
    LONG level, one, channel;
    ULONG dir;
    u32 value, att;
    BOOLEAN failed;

    if (a == NULL) return;
    for (dir = 0; dir < 2; dir++) {
        slot->bridge->VolumeOwed[dir] = FALSE;
        level = 0;
        failed = FALSE;
        /* one value for all channels: the quietest, so that no later write of it
           makes a channel louder (the call for all channels answers the loudest) */
        for (channel = 0; channel < AUD_CHANNELS_MOST; channel++) {
            RDCUCL_STATUS st;

            one = 0;
            st = RdcuAuClMixer(slot->bridge->Audio, dir, RDCUAU_CL_VOLUME, channel, 0, &one, &range);
            if (st != RDCUCL_OK) {
                /* no more channels, or no volume control at all; anything
                   else is a level that exists and could not be read */
                failed = (BOOLEAN)(st != RDCUCL_E_PARAM && st != RDCUCL_E_NOT_SUPPLIED);
                break;
            }
            if (!channel || one < level) level = one;
        }
        if (failed) {
            /* it may be the quietest: hold the least value the mixer has, so
               that no later write of it raises the device */
            a->vol[dir ? MX_INGAIN : MX_MASTER] = 0x00010001UL;
            continue;
        }
        if (!channel) continue;
        /* KS units are 1/65536 dB; rounded to the quieter side */
        att = level >= 0 ? 0 : ((u32)(-level) * 25UL + 16383UL) / 16384UL;
        value = audio_linear(att);
        value |= value << 16;
        a->vol[dir ? MX_INGAIN : MX_MASTER] = value;
    }
}

/* A device may start with its own playback mute on and would play silence: it is
   switched off, every channel that has the control (record 0035, section 5),
   after the levels are settled and unless a saved record left the device muted.
   A device without the control answers so, and a refusal stops nothing. */
static void audio_unmute(struct audio_slot *slot, int number)
{
    struct adev *a = adev_get(number);
    LONG off = 0;

    if (a != NULL && !a->mute)
        (void)RdcuAuClMixer(slot->bridge->Audio, 0, RDCUAU_CL_MUTE, -1, 1, &off, NULL);
    /* a capture unit may start muted too and would record silence; a record
       keeps no capture mute, so it is switched off at every arrival */
    off = 0;
    (void)RdcuAuClMixer(slot->bridge->Audio, 1, RDCUAU_CL_MUTE, -1, 1, &off, NULL);
}

/* The device's own mute control follows a mute the user set or saved; the
   level code writes it on the work pass (rdcuaulv.c). A device without one
   keeps the engine's mute in the mix alone. */
void rdcu_audio_mute(int dev, int mute)
{
    unsigned i;

    for (i = 0; i < MAXADEV; i++) {
        struct audio_slot *slot = &audio_slots[i];
        LONG value = mute ? 1 : 0;

        if (slot->host == NULL || slot->bridge == NULL || slot->bridge->Audio == NULL ||
            slot->bridge->Glue.Dev.index != dev) continue;
        if (!RdcuClChHold(slot->host)) return;
        (void)RdcuAuClMixer(slot->bridge->Audio, 0, RDCUAU_CL_MUTE, -1, 1, &value, NULL);
        RdcuClChRelease(slot->host);
        return;
    }
}

static int audio_identity(struct audio_identity *key, RDCU_DEV *device, const RDCU_DEV_INFO *di, u8 iface)
{
    RDCU_DEV_INFO parent;
    u32 bdf;

    key->vid = RdcuClUtGet16(di->Device + 8);
    key->pid = RdcuClUtGet16(di->Device + 10);
    key->iface = iface;
    if (di->Serial && di->SerialLength > 2 && di->SerialLength <= sizeof(key->serial)) {
        key->serial_len = (u8)di->SerialLength;
        RdcuClUtCopy(key->serial, di->Serial, key->serial_len);
        return 1;
    }
    if (!aud_bdf(device, &bdf)) return 0;
    key->bdf = bdf;
    for (;;) {
        key->ports[key->depth++] = di->Port;
        if (di->Parent == NULL) return 1;
        if (key->depth == sizeof(key->ports) / sizeof(key->ports[0]) ||
            RdcuDevInfo(di->Parent, &parent) != RDCU_OK) return 0;
        di = &parent;
    }
}

static int audio_same(const struct audio_identity *a, const struct audio_identity *b)
{
    unsigned i;

    if (a->vid != b->vid || a->pid != b->pid || a->iface != b->iface ||
        a->serial_len != b->serial_len) return 0;
    if (a->serial_len) {
        for (i = 0; i < a->serial_len; i++)
            if (a->serial[i] != b->serial[i]) return 0;
        return 1;
    }
    if (a->bdf != b->bdf || a->depth != b->depth) return 0;
    for (i = 0; i < a->depth; i++)
        if (a->ports[i] != b->ports[i]) return 0;
    return 1;
}

static unsigned audio_string(RDCUCL_DEV *dev, u8 index, u16 lang, u8 *buf, u16 size)
{
    /* USB 2.0 sections 9.4.3 and 9.6.7. */
    u8 setup[8] = { 0x80, 6, 0, 3, 0, 0, 0, 0 };
    ULONG read;

    setup[2] = index;
    setup[4] = (u8)lang;
    setup[5] = (u8)(lang >> 8);
    setup[6] = (u8)size;
    setup[7] = (u8)(size >> 8);
    if (RdcuClDevControl(dev, setup, buf, size, 0, &read) != RDCUCL_OK ||
        read < 4 || buf[1] != 3 || buf[0] < 4) return 0;
    return read < buf[0] ? (unsigned)read : buf[0];
}

static void audio_name(RDCUCL_DEV *dev, u8 product, char *name, const char *fallback)
{
    u8 buf[96];
    unsigned i, n = 0;

    if (product && audio_string(dev, 0, 0, buf, sizeof(buf)))
        n = audio_string(dev, product, RdcuClUtGet16(buf + 2), buf, sizeof(buf));
    if (n < 4) {
        while ((*name++ = *fallback++) != 0) {
        }
        return;
    }
    for (i = 2; i + 1 < n; i += 2)
        *name++ = buf[i + 1] || buf[i] < 32 || buf[i] >= 127 ? '?' : (char)buf[i];
    *name = 0;
}

static RDCUCL_STATUS audio_claim(RDCUCL_DEV *dev, const RDCU_DEV_INFO *di, unsigned iface)
{
    const UCHAR *cfg = di->Config, *end, *d = cfg;
    ULONG mask[8] = { 0 };
    unsigned version;
    unsigned control = iface, count = 0, i, number;
    int parsed;

    if (cfg == NULL || di->ConfigLength < 9) return RDCUCL_E_NOT_SUPPLIED;
    end = cfg + di->ConfigLength;
    version = RdcuUacVersion(cfg, di->ConfigLength, iface);
    if (version == 1) {
        UAC1_DESC *uac = RdcuClMemAlloc(sizeof(*uac));
        if (uac == NULL) return RDCUCL_E_NOMEM;
        parsed = RdcuUac1Parse(cfg, di->ConfigLength, iface, di->Speed >= RDCU_SPEED_HIGH, uac);
        if (parsed == UAC1_OK) {
            for (i = 0; i < uac->AltCount; i++) {
                number = uac->Alt[i].Interface;
                mask[number >> 5] |= 1UL << (number & 31);
            }
        }
        RdcuClMemFree(uac);
        if (parsed != UAC1_OK) return RDCUCL_E_NOT_SUPPLIED;
    } else {
        if (version == 2)
            parsed = RdcuUacFunction(cfg, di->ConfigLength, iface, &control, &count);
        else if (version == 3)
            parsed = RdcuUac3Function(cfg, di->ConfigLength, iface, &count);
        else
            return RDCUCL_E_NOT_SUPPLIED;
        if (parsed != UAC_OK || control != iface || count > 256 - iface)
            return RDCUCL_E_NOT_SUPPLIED;
        /* UAC 2.0 and 3.0 give the function's interface range. Claim
           AudioStreaming interfaces only, leaving MIDIStreaming to its row. */
        while ((d = RdcuClUtNextDesc(d, end)) != NULL)
            if (d[1] == 4 && d[0] >= 9 && d[3] == 0 && d[5] == 1 && d[6] == 2) {
                number = d[2];
                if (number >= iface && number < iface + count)
                    mask[number >> 5] |= 1UL << (number & 31);
            }
    }
    return RdcuClAcClaimInterfaces(dev, mask);
}

static RDCUCL_STATUS audio_attach(RDCUCL_HOST *host, RDCUCL_DEV *dev, ULONG iface, RDCUCL_INST **inst)
{
    RDCU_DEV *device = RdcuClChDev(host);
    RDCU_DEV_INFO info;
    struct audio_identity key = { 0 };
    struct audio_slot *slot = NULL, *free_slot = NULL;
    RDCU_AUBR *bridge;
    RDCUCL_STATUS status;
    char name[48];
    unsigned i;
    int number;

    if (RdcuDevInfo(device, &info) != RDCU_OK || !audio_identity(&key, device, &info, (u8)iface))
        return RDCUCL_E_GONE;
    for (i = 0; i < MAXADEV; i++) {
        if (audio_slots[i].bridge == NULL) {
            if (audio_slots[i].host == NULL && free_slot == NULL) free_slot = &audio_slots[i];
        } else if (audio_same(&audio_slots[i].key, &key)) {
            slot = &audio_slots[i];
            break;
        }
    }
    if (slot == NULL) slot = free_slot;
    if (slot == NULL || slot->host != NULL) return RDCUCL_E_BUSY;
    status = audio_claim(dev, &info, (unsigned)iface);
    if (status != RDCUCL_OK) return status;
    bridge = slot->bridge;
    if (bridge == NULL) {
        bridge = RdcuClMemAlloc(sizeof(*bridge));
        if (bridge == NULL) return RDCUCL_E_NOMEM;
        aeng_set(bridge, 0, sizeof(*bridge));
    }
    /* The twin defers an absence while its Attach entry is on the stack. */
    slot->host = host;
    if (slot->bridge != NULL)
        RdcuClUtCopy(name, bridge->Glue.Dev.name, sizeof(name));
    else
        audio_name(dev, info.Device[15], name, "USB Audio");
    status = RdcuAuClass.Attach(host, dev, iface, inst);
    if (status == RDCUCL_OK) {
        RDCU_AUBR_CFG queue = audio_queue;

        queue.AdmitContext = slot;
        slot->refused[0] = slot->refused[1] = 0;
        /* EHCI's full-speed isochronous pipe is split. Its 128 descriptors
           at one packet per frame cap the queue, including growth. Recheck
           the opened pipe in audio_admit before allowing a submit. */
        if (info.Speed == RDCU_SPEED_FULL && aud_split(device, &info))
            queue.LimitMs = 128;
        status = RdcuAuBrAttach(bridge, *inst, &queue, name, key.vid, key.pid, &number);
        if (status == RDCUCL_OK) {
            struct adev *a = adev_get(number);

            slot->key = key;
            slot->device = device;
            slot->bridge = bridge;
            audio_level_keep(slot, number);
            if (a != NULL) a->mute = 0;
            rdcu_audio_restore(number);
            audio_unmute(slot, number);
            return status;
        }
        audio_detach(*inst);
    }
    slot->host = NULL;
    if (slot->bridge == NULL) RdcuClMemFree(bridge);
    return status;
}

static void audio_detach(RDCUCL_INST *inst)
{
    unsigned i;

    for (i = 0; i < MAXADEV; i++) {
        struct audio_slot *slot = &audio_slots[i];

        if (slot->bridge == NULL || slot->bridge->Audio != inst) continue;
        RdcuAuBrDetach(slot->bridge);
        rdcu_audio_forget(slot->bridge->Glue.Dev.index);
        slot->refused[0] = slot->refused[1] = 0;
        slot->host = NULL;
        slot->device = NULL;
        break;
    }
    RdcuAuClass.Detach(inst);
}

static RDCUCL_STATUS audio_offer(RDCU_HOST *host, RDCU_DEV *dev, const UCHAR *iface, const UCHAR *end)
{
    if (aud_left_out("dos: audio: device not used: sound and MIDI are left out (RdcUsbDosNoSound)\n"))
        return RDCUCL_CB_DECLINED;
    return RdcuClChAttach(&AudioClass, 0, host, dev, iface, end, NULL);
}

u32 rdcu_audio_stream_ticks;

static void audio_service(void)
{
    unsigned i;
    u32 start = aud_ticks();

    RdcuClChService(&AudioClass);
    for (i = 0; i < MAXADEV; i++) {
        struct audio_slot *slot = &audio_slots[i];

        if (slot->host == NULL || slot->bridge == NULL || slot->bridge->Audio == NULL ||
            !RdcuClChHold(slot->host)) continue;
        /* A bridge call can deliver absence before returning. The twin
           owes the detach until the hold is released. */
        (void)RdcuAuBrWork(slot->bridge);
        RdcuClChRelease(slot->host);
    }
    rdcu_audio_stream_ticks += aud_ticks() - start;
}

static void audio_tick(void)
{
    RdcuClChTick(&AudioClass);
}

/* USB Audio class 01h, AudioControl subclass 01h. Each control interface
   describes one function. */
static const RDCUCL_CB_ROW AudioRow = {
    "audio", 1, 1, audio_offer, NULL, NULL, audio_service, audio_tick, FALSE
};

/* MIDIStreaming functions have their own rows and retained bridges. The
   engine keeps each registered port's device pointer until shutdown. */
static struct midi_slot {
    struct audio_identity key;
    RDCU_AUMB *bridge;
    RDCUCL_HOST *host;
    RDCUCL_INST *inst;
    RDCU_DEV *device;
} midi_slots[MAXADEV];

static RDCUCL_CLASS MidiClass;

static RDCUCL_STATUS midi_attach(RDCUCL_HOST *host, RDCUCL_DEV *dev, ULONG iface, RDCUCL_INST **inst)
{
    RDCU_DEV *device = RdcuClChDev(host);
    RDCU_DEV_INFO info;
    struct audio_identity key = { 0 };
    struct midi_slot *slot = NULL, *free_slot = NULL;
    RDCU_AUMB *bridge;
    RDCUCL_STATUS status;
    char name[48];
    unsigned i;
    int first, count;

    if (RdcuDevInfo(device, &info) != RDCU_OK || !audio_identity(&key, device, &info, (u8)iface))
        return RDCUCL_E_GONE;
    for (i = 0; i < MAXADEV; i++) {
        if (midi_slots[i].bridge == NULL) {
            if (free_slot == NULL) free_slot = &midi_slots[i];
        } else if (audio_same(&midi_slots[i].key, &key)) {
            slot = &midi_slots[i];
            break;
        }
    }
    if (slot == NULL) slot = free_slot;
    if (slot == NULL || slot->host != NULL) return RDCUCL_E_BUSY;
    bridge = slot->bridge;
    if (bridge == NULL) {
        bridge = RdcuClMemAlloc(sizeof(RDCU_AUMB));
        if (bridge == NULL) return RDCUCL_E_NOMEM;
        aeng_set(bridge, 0, sizeof(*bridge));
    }
    /* The port names come from the MIDI core. Use a USB product
       descriptor if it has no name for a port. */
    audio_name(dev, info.Device[15], name, "");
    status = RdcuMdClass.Attach(host, dev, iface, inst);
    if (status == RDCUCL_OK) {
        status = RdcuAuMbAttach(bridge, *inst, name, key.vid, key.pid, &first, &count);
        if (status == RDCUCL_OK) {
            slot->key = key;
            slot->bridge = bridge;
            slot->host = host;
            slot->inst = *inst;
            slot->device = device;
            return RDCUCL_OK;
        }
        RdcuMdClass.Detach(*inst);
        *inst = NULL;
    }
    if (slot->bridge == NULL) {
        /* A later port's RUN can fail after an earlier port registered.
           The bridge rolls back its bindings, leaving gone engine entries. */
        for (i = 0; i < RDCU_AUMB_PORTS; i++) {
            struct adev *a = &bridge->Port[i].Dev;

            if (adev_get(a->index) != a) continue;
            slot->key = key;
            slot->bridge = bridge;
            return status;
        }
        RdcuClMemFree(bridge);
    }
    return status;
}

static void midi_detach(RDCUCL_INST *inst)
{
    unsigned i;

    for (i = 0; i < MAXADEV; i++) {
        struct midi_slot *slot = &midi_slots[i];

        if (slot->inst != inst) continue;
        RdcuAuMbDetach(slot->bridge);
        slot->host = NULL;
        slot->inst = NULL;
        slot->device = NULL;
        break;
    }
    RdcuMdClass.Detach(inst);
}

static RDCUCL_STATUS midi_offer(RDCU_HOST *host, RDCU_DEV *dev, const UCHAR *iface, const UCHAR *end)
{
    if (aud_left_out("dos: midi: device not used: sound and MIDI are left out (RdcUsbDosNoSound)\n"))
        return RDCUCL_CB_DECLINED;
    return RdcuClChAttach(&MidiClass, 0, host, dev, iface, end, NULL);
}

static void midi_service(void)
{
    unsigned i;

    RdcuClChService(&MidiClass);
    for (i = 0; i < MAXADEV; i++) {
        struct midi_slot *slot = &midi_slots[i];
        ULONG delay;

        if (slot->host == NULL || !RdcuClChHold(slot->host)) continue;
        delay = RdcuAuMbWork(slot->bridge);
        if (delay == 0)
            RdcuClWakeWork(slot->host);
        else if (delay != 0xFFFFFFFFUL)
            RdcuClTimerAt(slot->host, delay);
        RdcuClChRelease(slot->host);
    }
}

static void midi_tick(void)
{
    RdcuClChTick(&MidiClass);
}

static const RDCUCL_CB_ROW MidiRow = {
    "midi", 1, 3, midi_offer, NULL, NULL, midi_service, midi_tick, FALSE
};

static int audio_register(void)
{
    int failed = 0;

    AudioClass = RdcuAuClass;
    rdcu_audio_open_idle = audio_clear_refusal;
    AudioClass.Attach = audio_attach;
    AudioClass.Detach = audio_detach;
    if (RdcuClCbRegister(&AudioRow) != RDCUCL_OK) {
        aud_row_refused();
        failed = 1;
    }
    MidiClass = RdcuMdClass;
    MidiClass.Attach = midi_attach;
    MidiClass.Detach = midi_detach;
    (void)RdcuClCbRegister(&MidiRow);
    return failed;
}

void rdcu_audio_unbind(void)
{
    unsigned i;

    for (i = 0; i < MAXADEV; i++)
        if (audio_slots[i].device != NULL)
            RdcuClChDetach(&AudioClass, audio_slots[i].device);
    for (i = 0; i < MAXADEV; i++)
        if (midi_slots[i].device != NULL)
            RdcuClChDetach(&MidiClass, midi_slots[i].device);
}

void rdcu_audio_release(void)
{
    unsigned i;

    for (i = 0; i < MAXADEV; i++)
        if (audio_slots[i].host == NULL && audio_slots[i].bridge != NULL) {
            RdcuClMemFree(audio_slots[i].bridge);
            audio_slots[i].bridge = NULL;
        }
    for (i = 0; i < MAXADEV; i++)
        if (midi_slots[i].host == NULL && midi_slots[i].bridge != NULL) {
            RdcuClMemFree(midi_slots[i].bridge);
            midi_slots[i].bridge = NULL;
        }
}
