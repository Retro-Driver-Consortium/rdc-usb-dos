/* rdcuvsnc.h - what the two halves of the enhanced mode sound and MIDI part
   ask of each other. No interface header: rdcuapi.h's status names are the
   core contract's too, so the class side cannot include both. */
#ifndef RDCUVSNC_H
#define RDCUVSNC_H

/* the class side. bind registers the class rows as its last step: nonzero,
   nothing is registered. */
/* The part's block of zeroed pages: its size, and the buffers put in it. Bound before anything
   else of the engine or the binding is called. */
/* What the sound part takes as pages at its start and not as part of the image (record
   0010, section 22.7): build-win386.py adds it to the image's size for what DOS counts
   (RDHO_NEED_VXD_KB). Of it, SLOTS_BYTES are the class side's records (rdcuvsnc.c). */
#define RDCU_VSND_PAGED_KB 24UL
#define RDCU_VSND_SLOTS_BYTES 5248
unsigned long rdcu_vsnd_mem_bytes(void);
void rdcu_vsnd_mem_bind(void *mem);
int rdcu_vsnd_bind(void);
void rdcu_vsnd_unbind(void);
void rdcu_vsnd_release(void);
/* a stream opens on a direction nobody used: a refused queue may be tried again */
void rdcu_vsnd_open_idle(int dev, int dir);

/* the core's log, for the class side */
void rdcu_vsnd_log(const char *line);

#endif
