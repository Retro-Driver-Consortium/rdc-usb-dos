"""Guard the shipped sources against accidentally bringing back a log of key data.

The check looks for accidental regressions. It provides no proof against
code written to evade it.
"""

import argparse
from collections import Counter
from fnmatch import fnmatchcase
from hashlib import sha256
from io import BytesIO
import os
from pathlib import Path
import re
import subprocess
import sys
import tarfile
from tempfile import TemporaryDirectory
from unittest.mock import patch


C_TOKEN = re.compile(
    r'//[^\n]*|/\*[\s\S]*?\*/|"(?:\\.|[^"\\])*"|'
    r"'(?:\\.|[^'\\])*'|[A-Za-z_]\w*|\d\w*|[^\s]"
)
ASM_TOKEN = re.compile(r'''"[^"]*"|'[^']*'|`[^`]*`|;[^\n]*''')
ASM_SUFFIXES = {".asm", ".inc", ".s"}
SOURCE_SUFFIXES = ASM_SUFFIXES | {".c", ".h"}
BRIDGE_FOLDER = "src/manufacturer/serial"
CLASS_FOLDERS = ("src/basic/storage", "src/basic/hid", "src/basic/cdrom",
                 "src/include", "src/common", BRIDGE_FOLDER,
                 "src/class/audio", "src/class/midi")
# The remaining units in src/class/serial are Windows front ends or module lists.
SERIAL_FOLDER = "src/class/serial"
SERIAL_UNITS = ("rdcusrac.c", "rdcusrch.c", "rdcusrpt.c", "rdcusrcl.c")
SERIAL_GLUE = "src/common/rdcusrg.c"
INPUT_PATH = re.compile(r"hid|hdco|hdin|hdmw|hdtp|hdsg|kbd|key|kq|input|int09|int16|ps2", re.I)
INPUT_CODE = re.compile(
    r"\b(?:key_in|key_out|OsKbdInput|USB_KEY_EVENT|(?-i:Usage)|ScanCode|KeyCode|kbd_report|key_flags|plat_kbd_leds|int09|int16|kq|kq_head|kq_tail|kq_drain|CB_KQ|CB_KQHEAD|CB_KQTAIL)\b"
    r"|\b(?:(?:in[blpw]|_inp)\s*\(\s*(?:0x0*(?:60|64)|96|100)\b|in\s+\w+\s*,\s*(?:0*(?:60|64)h|0x0*(?:60|64)|96|100)\b)"
    r"|\b0x0?(?:417|418)\b|\b0?(?:417|418)h\b", re.I
)
KEY_FORMAT = re.compile(
    r"\b(?:kbd|keyboard)[\s_-]+report|\btypematic\b|\b(?:scan|key|make)[\s_-]*code"
    r"|\bmodifier|\block state\s+%|\bkey\s+%[-+#0-9.*hl]*[cdioxXu]", re.I
)
CHORD = re.compile(r"\bCtrl\s*\+\s*Alt\s*\+\s*Del(?:ete)?\b", re.I)
CONVERSION = re.compile(r"%%|%[-+#0 '0-9.*hlLjztI]*[aAcCdeEfFgGinopsSuUxX]")
VIDEO = r"(?:0x[bB][08]000[uUlL]*|0[bB][08]000h|0x[bB][08]00[uUlL]*|0[bB][08]00h)"
OUT = re.compile(r"\b(?:out|outb|outw|outl|_?outp)\b", re.I)
PORT = re.compile(r"(?:0x0*e9[uUlL]*|0*e9h|233[uUlL]*|0x0*3f[89a-f][uUlL]*|0*3f[89a-f]h|com_port|com1)", re.I)

# Positions are zero-based. None means every argument is output data.
SINKS = dict.fromkeys(("rdcu_logu", "rdcu_logx", "rdcu_log_keep", "plat_putc", "scr_putc",
                      "putchar", "putc", "fputc", "rdcu_vxd_trace", "TRACE", "fwrite"))
SINKS.update(dict.fromkeys(("UsbLog", "RdcuClUtLog", "rdcu_logf", "fprintf", "sprintf",
                            "vfprintf", "vsprintf"), 1))
SINKS.update(dict.fromkeys(("rdcu_log", "RdcuSvcLogLine", "AdLog", "rdcu_plt_log", "rdcv_log",
                            "printf", "vprintf", "kprintf", "puts", "say"), 0))
SINKS.update(dict.fromkeys(("snprintf", "vsnprintf"), 2))
SINKS.update(fputs=0, _snprintf=2, _vsnprintf=2, _snwprintf=2, _vsnwprintf=2)
SINKS.update(rdchring_log=0)     # the built-in driver's line to its log
for name in ("wprintf", "fwprintf", "swprintf", "snwprintf"):
    SINKS[name] = SINKS[name.replace("wprintf", "printf")]
    SINKS["v" + name] = SINKS[name]
SAFE_NAMES = set("""len length size count total nbytes now time status rc err id index
                    vid pid iface interface sub proto vendor product ms rlen""".split())
CLOCK = re.compile(r"(?:RdcuClClockMs|RdcuSvcClockMs|plat_ms|bios_ticks)\s*\(\s*\)")
LITERAL = re.compile(r"""[-+]?\s*(?:(?:0x[0-9a-f]+|0b[01]+|\d+)[ul]*|(?:\d+\.\d*|\.\d+)(?:e[-+]?\d+)?[fl]?)|"(?:\\.|[^"\\])*"| ' (?:\\.|[^'\\])* ' """, re.I | re.X)

# Writers whose own stores are part of their output implementation.
DIRECT_WRITERS = {
    ("src/win386/rdcuvstub.asm", "say"): "The stub's fixed lines on E9, before the driver is in place.",
    ("src/win386/rdcuvstub.asm", "say_hex"): "The address of the stub's pages on E9.",
    ("src/dos/rdcuplat.c", "scr_putc"): "Text console character, scroll and cursor.",
    ("src/dos/rdcuplat.c", "plat_putc"): "Log character to the serial port or E9.",
    ("src/dos/rdcuplat.c", "plat_log_open"): "Fixed UART setup values.",
    ("src/dos/rdcuos.c", "rdcu_pci_put"): "Fixed test notice at a PCI configuration write.",
    ("src/wintools/rdcucmt.c", "peerlog_text"): "Test program request line to the debug console.",
    ("src/wintools/rdcucmt.c", "peerlog_ready"): "Test program request line to the debug console.",
    ("src/dostools/rdcutrfs.c", "video_close"): "Clear the text screen before restoring its mode.",
    ("src/dostools/rdcutrfs.c", "putc_at"): "Draw a character in the tree display.",
    ("src/dos/rdcuinit.inc", "rp_chr"): "Shell start-up character output.",
    ("src/dos/rdcures.inc", "e9_chr"): "Shell log character output.",
    ("src/dos/rdcures.inc", "e9_str"): "Shell log string output.",
    ("src/dos/rdcures.inc", "e9_hex2"): "Shell diagnostic hex output.",
    ("src/dos/rdcures.inc", "e9_dec"): "Shell diagnostic decimal output.",
    ("src/dos/rdcures.inc", "rdcu_e9msg"): "Write a shell diagnostic string.",
    ("src/dos/rdcudos.asm", "t13_in"): "Test build disk interrupt function and registers.",
    ("src/dos/rdcudos.asm", "t13_out"): "Test build disk interrupt result registers.",
    ("src/dos/rdcudos.asm", "t13_s"): "Test build disk diagnostic string output.",
    ("src/dos/rdcudos.asm", "t13_b"): "Test build disk diagnostic hex output.",
    ("src/win386/rdcuvmm.asm", "_rdcu_vxd_trace"): "Enhanced mode trace marker output.",
}
DIRECT_WRITERS.update({
    ("src/builtin/dos/rdculapd.c", "scr_putc"): "Text console character, scroll and cursor.",
    ("src/builtin/dos/rdculapd.c", "plat_putc"): "Log character to the serial port or E9.",
    ("src/builtin/dos/rdculapd.c", "dos_log_init"): "Fixed UART setup values.",
    ("src/builtin/dos/rdculapu.inc", "int_ser"): "The serial screen's interrupt enable register, no data.",
    ("src/builtin/dos/rdculapu.inc", "ser_quiet"): "The serial screen's interrupts off and its line masked.",
})
for path in ("src/dos/rdcudos.asm", "src/boot/rdcuboot.asm", "src/builtin/dos/rdculap.asm"):
    DIRECT_WRITERS[path, "exc_common"] = "Exception banner on the screen and E9."
    DIRECT_WRITERS[path, "hex32"] = "Exception register hex output."


# Output entry points include wrappers around port and screen writers.
ASM_OUTPUT = {name for (path, name) in DIRECT_WRITERS if Path(path).suffix in ASM_SUFFIXES}
ASM_OUTPUT.update("""
    apm_evlog e9_hex2.n fatal ldr_print print print_dec printz putc rdcu_log_max
    rdcu_mask_screen rtc_log rp_bcd rp_dec rp_eol rp_hex rp_us rp_ver
    s14_curset s14_wransi s14_wrbios show_serial t13_b.n t13_w win_trace_byte
    win_trace_byte.digit win_trace_di win_trace_end win_trace_line win_trace_regs win_trace_stop win_trace_way win_trace_word
""".split())
ASM_INCLUDE = re.compile(r'^\s*%include\s+"([^"]+)"', re.I | re.M)
ASM_BRANCH = re.compile(
    r"(?:(?:o16|o32|a16|a32)\s+)*(?:call|j[a-z]+|loop[a-z]*)\s+"
    r"(?:(?:strict|short|near|far|word|dword|qword)\s+)*([.\w]+)$"
)

# Match the qualified scope, SHA-256 of every statement since its label,
# and the output branch itself.
ASM_OUTPUT_SITES = {
    "src/win386/rdcuvstub.asm": {          # the stub's fixed lines and the pages' address
        ('load.add', '79f6c24a15786f814773c3a7bd0f82574507e01c459b43f6012a6717b2fcb70e', 'call say'),
        ('load.add', 'fdd3eb3fcf41111409854f2f48f26b3d3966d4d6aaaa6b7038c78f38cfa0f571', 'jmp say_hex'),
        ('refuse', '9837fce5a6b853153617aca3e2e6c460a294c7a7681626683e11ee6b3c6f8461', 'call say'),
        ('decline.zero', '9518e050c1dda4cbd3da30cfa9e9aa0ab327a1d47518a24e531a8b8686aa42c1', 'call say'),
    },
    "src/builtin/dos/rdculapu.inc": {
        # The serial screen's port made silent; nothing is sent.
        ('int_ser', '740ab14c4cd476039386ecae0848f873865746cb1aaf22a1912c6cf7fdc9b001', 'call ser_quiet'),
        ('int_ser.storm', 'e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855', 'call ser_quiet'),
        ('ser_restart.quiet', 'e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855', 'call ser_quiet'),
    },
    "src/builtin/dos/rdculapz.inc": {
        # Fixed lines of the start about an I2C keyboard; no key is known yet.
        ('ky_start.other', '71709f5a79491cd0914a1f1a55a6cbb62ed820479541e3114b3d34ccac28a1e7', 'call print'),
        ('ky_start.mark', 'c259610215a264c1a5cd7818694be0087e93f5f36dbcee73ce68aef1ce255c7c', 'call print'),
        ('ky_start.say', 'f6a36e2554a7219d4154e8f35e6897b54d05de5f12344c0826395345f4466f50', 'call print'),
    },
    "src/builtin/dos/rdculap.asm": {
        # Fixed lines about the serial screen, with the port's number.
        ('serial_keep', '52748a5bf02b4094289a02dfd9b9e108b6a0a13111e92e9130366936ae6f16d2', 'call print'),
        ('serial_keep', 'bc1d15d9fa2d0b4a803b82254cb83910405efdb0e7978aaae70dc3b933a76556', 'jmp print'),
        ('serial_keep.wrong', '6f87eb213e8660e13a63b4dfaaae43cb4169b1406b4a814b95295a461a256e2f', 'jmp print'),
        ('serial_keep.taken', '0cc52ed63d61e7e3604b58a380e1dec201250e35c7d9b5cc6995a81eef69620e', 'call print'),
        ('serial_keep.taken', '1e2e7f78fbeee7acccfb203b3fa32b03c1d9cd049ee9d0878fc9d88aa961949f', 'call print'),
        # Fixed notice that the processor is too old.
        ('interrupt.asked', 'a1005187141ff0e1bda394f79d3c2d14ce677d9c23719307ef21d15d41ac5209', 'call print'),
        # Exception stub with a fixed vector number.
        ('%macro excstub', '26c77b7c687edba520d46a8f4d8154cbe5fc727b4faa4ee1cc498e9b49561f03', 'jmp strict near exc_common'),
        # Exception vector, CPU frame words and CR2.
        ('exc_common.td', 'd94a1ee0b70822f642e38b5b60d429c84f6b27580bbf91f9bf11bd6b25ed9a16', 'call hex32'),
        # Exception vector, CPU frame words and CR2.
        ('exc_common.td', 'cc94e63fe69d5d9871a6abe18ce2a02d3dd29aa04f68e3f9d102ed3a748c5183', 'call hex32'),
        # Exception vector, CPU frame words and CR2.
        ('exc_common.td', '2ef6dcaa46124a35b94fb2b209d7d9a80614e549d4766bc8d3829178b9e155fd', 'call hex32'),
        # Exception vector, CPU frame words and CR2.
        ('exc_common.td', 'd7ab66869e68bfedd1c61e1a6e9603fb7ce5f3fb8fdb6845ba48addb41b762c7', 'call hex32'),
        # Exception vector, CPU frame words and CR2.
        ('exc_common.td', 'bda703f07691827858384c44d37a225935076ab6fe7e2a7e82fbee03b36bced8', 'call hex32'),
        # The fixed line for a refused start of the controller.
        ('kb_take', '6828afbf1d1861aabd4a647e15e5e1a2dcc8f663721c434d30d2094732d06f4c', 'call print'),
        # Fixed notices of another pointer driver, and of RDCUDOS.SYS loaded first.
        ('do_init.conflict', 'acf1c5bb107fec01a8dcd5bf8d2b4568baa5ce186d99bf6f45bbcb1ac9263a79', 'call print'),
        ('do_init.order', '516b302f0c043f51edf13446028e8548c218703fc335f7798d577afabf0f1dde', 'call print'),
        # Fixed start-up banner.
        ('do_init.admitted', '50d62d201ab1db400673a7cf819f6da2d7848fa5d7ee8853ccd1a4ec1947821f', 'call print'),
        # Fixed notice of a file of another build, and the file's name.
        ('check_files.say', '57322bfbd3f6378f1a058b7787463878a9fd8c5c42d69147eb5b577b7566ee5f', 'call print'),
        ('check_files.say', 'db8e60145664921f52dc21f7e882a3cd015e343f7e21cfc9a34550601e009728', 'call printz'),
        ('check_files.say', 'b895b2c60399c1cda5eb665f6c2ffc34d5d8b378f6ed19fc5c151817b1e50ce1', 'call print'),
        # Fixed notice of no XMS driver.
        ('do_init.admitted', '72ae6585994cca560e87fac4118c78b47f299aa8538ce8134fcc655337d687e0', 'call print'),
        # Fixed notice of a memory manager without VCPI.
        ('do_init.win30have', 'f64ff78ab707491612b9e68b9b089801f3dab612fbaf71ac25fd20a944c92808', 'call print'),
        # Fixed VCPI notice, /V.
        ('do_init.vcpiok', '746149d95c56acda2d9f13b72936ceac8be7efe3d77fa0e98fff3c264eb54d08', 'call print'),
        # Fixed notice of another pointer driver.
        ('do_init.nobudget', 'cdd471b6ebab804291ba0d9b4809510803fa8cb9e40d7ac0667d9453ec1766fa', 'call print'),
        # Fixed notice that the core did not start.
        ('do_init.untouched', '098691f3d35d3b7fb3d6185ef6d74a853d9590725eaff03b63b675c9abe0ab51', 'call print'),
        # One of two fixed lines about what stays resident.
        ('init_fail.say', 'e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855', 'call print'),
        # Fixed lines and the path of the driver's own core file.
        ('load_core.nofile', 'edc7f5d599dcca0941715cf144a7bb4b08178b88519d366164fd4727d8ab0fe6', 'call print'),
        # Fixed lines and the path of the driver's own core file.
        ('load_core.nofile', '69d3dba36dda25100370dc5582f32a99aefc62db7b72dc10789f7a54ff2c8f14', 'call printz'),
        # Fixed lines and the path of the driver's own core file.
        ('load_core.nofile', 'f9898a4832ad97197e0e4754443d9f03f8c84690cd76e79c1c9683dcfbde9da5', 'call print'),
        # Fixed notice of a damaged core file.
        ('load_core.bad', '643049ae43cc8a13bf848d4abc0940ca6d66e302836f5e6161dfc88174862dc3', 'call print'),
        # Fixed notice of too little extended memory.
        ('load_core.noemb', '1263742dc356e8a677aa2552b2b847c977db814a0f1d057663c31ae75c74cce7', 'call print'),
        # Fixed notice of too little extended memory.
        ('setup_pm.fail', '1263742dc356e8a677aa2552b2b847c977db814a0f1d057663c31ae75c74cce7', 'call print'),
    },
    "src/cdrom/rdcucd.asm": {
        # Fixed CD driver banner.
        ('init', '6d755c300f6f04af5f5716666073e3c896e5723f8816ec9950dd20b001a43266', 'call print'),
        # Fixed driver-aside notice.
        ('init.aside', '28be5f979209ec1a716b4bdfc1902190d94eaa710e144da7de679d18543f6c49', 'call print'),
        # CD drive count from the information reply.
        ('init.count', '05af7de86c8950dce65fd7b9271855a8d8a7359e042c97a03c4f7f0bd295659b', 'call print'),
        # Unit count from the drive count or DEVICE= option.
        ('init.setcnt', '6bf285de15f98300be78d398e72ab84b4e1e1889e390724d280fe3b6c713d287', 'call print'),
        # Fixed missing-driver notice.
        ('init.nodisk', 'b335ffedd594203d2d57b720c80184f1109639877f70aed8a30af08f51dff6fd', 'call print'),
    },
    "src/dos/rdcublki.inc": {
        # Fixed drive-list prefix.
        ('show_units', '4b711ab7e684848a029e74f5efea167423a51f625c6c24c5137141767308c212', 'call print'),
        # Fixed drive-letter separator.
        ('show_units.l', 'b50103a30a87d1941353fb3d37ffc1ccfb1aab8a799ffeaa7c43ffd708fd0f39', 'call print'),
        # Fixed line ending.
        ('show_units.l', 'd1bbadd4947e88be0e27c9ec031a3306e9cefa6c696035643004ef7b0d4ef983', 'call print'),
    },
    "src/dos/rdcuwin.inc": {
        # Fixed return-to-service notice.
        ('rdcu_gate.mode', 'dc5a649ffaae60d85e5653f93bf4c9b7789e4f42a9e71be3172c28bfb1b9b572', 'call e9_str'),
        # V86 gate refusal count.
        ('rdcu_gate.mode', 'c8f4882660357f99046a913903a4d8c9173c78b8ffbff7de87be4a534dd3100b', 'call e9_dec'),
        # Fixed closing text for the refusal count.
        ('rdcu_gate.mode', 'ac731977c0d10241b216013c7a846fc6dca3fae64b7b97dddbf33afb45602117', 'call e9_str'),
        # Fixed return-to-service notice.
        ('rdcu_gate.probe', '4956c0bb32f9e7b55118f0f679990ffe0bf4ec2e19431d9ab29b711edf7a121e', 'call e9_str'),
        # V86 gate refusal count.
        ('rdcu_gate.probe', 'aaa2c5fdb09433eca5ab8e7e0fb97291e79493829502bcdf90ab06a8bcbe87a5', 'call e9_dec'),
        # Fixed closing text for the refusal count.
        ('rdcu_gate.probe', '9b5a0ca98c6a3cfbbe515f133a5c8c91d2b4a744267183e687eb5e8d681e7b91', 'call e9_str'),
        # Fixed VCPI absence or server-change notice.
        ('rdcu_gate.none', '51bb7c681309a078a5d912edee0a9848478c009bed81e81c751cabe4c6ecac54', 'call e9_str'),
        # Bounded lookup of fixed BIOS disk failure notices.
        ('rdcu_ho_give.reserve', '0ec4b0d72ddd46898885da6b74968f8649c6a23a28d562ee19eaf56e9a68a177', 'call e9_str'),
        # Fixed handover notices.
        ('rdcu_ho_give.finish', 'e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855', 'call e9_str'),
        # Fixed notice: /WINVXD:30 on Windows 3.1 or later and no 3.1 image.
        ('rdcu_ho_give.later', 'bbf526bd7ad37a60d97f5205b7bb8552dc13f6d90ba2f036f787f861832ec470', 'call e9_str'),
        # Fixed notice: the 3.1 image offered in its place.
        ('rdcu_ho_give.use31', '4a0b0a20828dcea5166bf6c63c358db04288cfb23d0caff88c5d7cbe4a32f522', 'call e9_str'),
        # Fixed handover failure notices.
        ('rdcu_ho_give.open', 'f1aafc598bf338230eb9c21fb71a6e1876c42dd9ba54d3467e582cd4d331eda2', 'call e9_str'),
        # Fixed media-check refusal notices.
        ('rdcu_ho_media.refuse', 'a16b06cce2133d09b46d825caf2a3dff6c180f2bb0a5fedd1e35972670d7657a', 'call e9_str'),
        # Transfer test: fixed notice before the 1606h restart.
        ('rdcu_ho_take.noser', '58f30fd584832f184f64e7494c5ff04e306cd834a1ca01989df9c50660e8bde4', 'call e9_str'),
        # Fixed restart/start-owed notices.
        ('rdcu_ho_take.ok', 'f1aafc598bf338230eb9c21fb71a6e1876c42dd9ba54d3467e582cd4d331eda2', 'call e9_str'),
        # Transfer test: fixed XMS lock prefix and the physical lock address.
        ('rdcu_ho_dma_reserve', '61cb3c78ca5aad24eebd3839864f6965096899b40cbabc12072e5df7032b785c', 'call e9_str'),
        ('rdcu_ho_dma_reserve', '5f720df2206ba8f124528a3163ef1da41a07b9cd2e7e7d4356d902aefd54aa14', 'call e9_dec'),
        # Transfer test: space and the allocation size in bytes.
        ('rdcu_ho_dma_reserve', 'db693fbc07240d37b5870312769c6eec130a9c8015dec53696951348c40ea06c', 'call e9_chr'),
        ('rdcu_ho_dma_reserve', '44ab93ce857327ea722c295490dcdb9eb0e59901fa8809217d3bc814ef9406cc', 'call e9_dec'),
        # Transfer test: space, the XMS handle and the line ending.
        ('rdcu_ho_dma_reserve', '6d2eac7ea992a10d6a9d6d2c8697acee2d442e31dc0a0e7172013cf7769413d2', 'call e9_chr'),
        ('rdcu_ho_dma_reserve', '934aba99d241313e3b2d958bb4f0d306dab6365d5ef700eb64f4f1ab9dc18f20', 'call e9_dec'),
        ('rdcu_ho_dma_reserve', 'cb9ba5931346cb959e853c064615503a9d34ef40fb9b1c3768ebf97db3f07cd3', 'call e9_str'),
        # Transfer test: fixed XMS free prefix, the freed handle and the line ending.
        ('rdcu_ho_dma_release_inner.free', '6857b3ab45f47e3897e27598df5245b4f4f5eff75e72720d783f1a4e84a0901f', 'call e9_str'),
        ('rdcu_ho_dma_release_inner.free', '182d2f258dfd057b5414a98f5f7285e98ec123a2a760162c47de8fe1be926de6', 'call e9_dec'),
        ('rdcu_ho_dma_release_inner.free', '03d2e94a78781de5c354704a4c511b1fcb47208df862f3146167c559ea018928', 'call e9_str'),
        # Fixed notices selected by saved input-hook installation state.
        ('ho19_input_state.log', 'e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855', 'call e9_str'),
        # Fixed boot disk warning.
        ('rdcu_ho_refuse', '9f0a169d7e1bc028d980d242d881cdb10a2c69cd3cb3394972a75a12ac2082ea', 'call e9_str'),
        # Fixed stopped label and Windows broadcast result and SIS pointer.
        ('win_trace_stop', '67de1704657c9e3411424a545919bc3d28fe4c29aaaafe977301c16941a827d5', 'call win_trace_regs'),
        # Fixed Windows broadcast trace labels.
        ('win_trace_regs', 'fa152ea0da74e2987b354c48c70d22592bf9abe707533ac76a1b2c87487ef129', 'call e9_str'),
        # Fixed CX field label.
        ('win_trace_regs', 'b9b516cfb585a0ceed83cb5b032f7c4c09e4ee49283bb5ec6451c05ebabc2986', 'call e9_str'),
        # Windows broadcast control word.
        ('win_trace_regs', '153eb7f6f03a33451caf2541fb6b934243a85e7a002f1092fe313752da1ea8af', 'call win_trace_word'),
        # Fixed ES:BX field label.
        ('win_trace_regs', 'a5ac8491c02f7b62b87ede12da0c1cc1e882310abd356072f9d0ddbd722fef7f', 'call e9_str'),
        # Segment of the Windows broadcast pointer.
        ('win_trace_regs', '80020af382c7fdd179cbbd3bf066d6da49a0d0feb967273b694f120dc6eb9837', 'call win_trace_word'),
        # Fixed pointer separator.
        ('win_trace_regs', '5ce175e1285abd44c3a2ef3f0a1ee7e0ecaed28f47f737134249c2f73d021bbd', 'call e9_chr'),
        # Offset of the Windows broadcast pointer.
        ('win_trace_regs', 'dc2ea3714909db19429a42b0511e25c3eaf25c37b425fc92053ff4684710410d', 'call win_trace_word'),
        # Trace line ending.
        ('win_trace_regs', '5b90c8625dd17fc220e49b08bf239034c80928c5f226b7c36eb4d5d243473341', 'jmp win_trace_line'),
        # Fixed label of the resident part's way of serving requests.
        ('win_trace_way', 'fa152ea0da74e2987b354c48c70d22592bf9abe707533ac76a1b2c87487ef129', 'call e9_str'),
        # That way: a word of 0 to DOS, 1 closed, more to Windows.
        ('win_trace_way', '9dc93c5f85c8a1f082aee45a4c4b0baea0d0de77808febad1ace94fe224855ae', 'call win_trace_word'),
        # Trace line ending.
        ('win_trace_way', 'dc9e354bc633c9c058ec13f731ee434b390ef33fb50f639b232cd88748eb7541', 'jmp win_trace_line'),
        # Fixed label of the version Windows gave at 1605h.
        ('win_trace_di', 'fa152ea0da74e2987b354c48c70d22592bf9abe707533ac76a1b2c87487ef129', 'call e9_str'),
        # That version, the word Windows passed in DI.
        ('win_trace_di', '069e5c46b4740717e04e7df1737704cfa1f01d6098a3f004481ce115b6fbd232', 'call win_trace_word'),
        # Trace line ending.
        ('win_trace_di', 'd25bd66460942b357d95d6ff96200b863a86a7d6d938b7f80bd6ea623fc736fc', 'jmp win_trace_line'),
        # Fixed 1606h entry label.
        ('win_trace_end', 'fa152ea0da74e2987b354c48c70d22592bf9abe707533ac76a1b2c87487ef129', 'call e9_str'),
        # High word of the handover generation.
        ('win_trace_end', '637d6ad47217b70d962d009b6e3914b82166bc5fb513d54cbcafeb9cb5676296', 'call win_trace_word'),
        # Low word of the handover generation.
        ('win_trace_end', 'f0bd679d4575350ca4608590c26464ffbb5c729eebabbb8a2786e1df1b8b640b', 'call win_trace_word'),
        # Fixed phase field label.
        ('win_trace_end', '2b2b79956c3d56dd8c9709640be1d4f06bec121d0bc61441738866b83f6f3959', 'call e9_str'),
        # Handover result phase.
        ('win_trace_end', '7d7bee17f6f81462df46dc744f892c0a0ddc1764d409b8808f29211497de9afd', 'call win_trace_byte'),
        # Fixed target field label.
        ('win_trace_end', 'b0184aa3250dbcef4f2da0f19cbbe36c931fd7c7ec89d1a2572fb9f909917300', 'call e9_str'),
        # Windows target selector.
        ('win_trace_end', 'f85994e5822ac3c671f94446fcc41660680f0769b535e4f318d0500db519f778', 'call win_trace_byte'),
        # Fixed line ending.
        ('win_trace_line', '2be3799e86bb5b1c99615a8df9d2673d62fde98276d748a6621cbc7b3dcb6ef6', 'call e9_str'),
        # High byte of a traced broadcast or generation word.
        ('win_trace_word', '0ce159fe2c6a9e9c588e1e770da9a74514f6f1c810ff12511406edbdcf31962a', 'call win_trace_byte'),
        # High nibble of a Windows trace operand.
        ('win_trace_byte', '1ba9ebd7f6955c4c7426d0adc0c4907d20f0269c6085df56356d1e5a8f8e6ddd', 'call .digit'),
        # ASCII hex digit of a Windows trace operand.
        ('win_trace_byte.out', 'e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855', 'jmp e9_chr'),
    },
    "src/dos/rdcui13.inc": {
        # Record 0051, section 4.6: the ORIG13 put-back's fixed lines, and each INT 13h entry's
        # count of calls for task 16.2-R2 (numbers of calls, no data of a call).
        ('bh_o13_back.log', 'cf81c3c0ae09c81c551dab2f63a1690afbf28e78ac654bc3d56fd664724008d6', 'call e9_str'),
        ('bh_start', '7320d03a8e75c7870fd1edd336fd43d3f1880951fcf3bdcf943df75a444a4fc3', 'call e9_str'),
        ('bh_o13_log', 'c7ff6e2ea70b2094a184e735e2777c0ffe9f619c017cdce26a9c9523b3f2443a', 'call e9_str'),
        ('bh_o13_log', 'd29c6601cf472bd38b48780d5bc8d48a0e2bf090f6460e5e343f7f80dd602d9b', 'call e9_dec'),
        ('bh_o13_log', 'a5b652eabc784a5c5ed6c4a85dbb6e1a8b2e979fb280a490287284ba37073575', 'call e9_str'),
        ('bh_o13_log', '1e91ef2724c1a51f9d7d14976069b828c2d5538c6848c636544e08b86402dd73', 'call e9_dec'),
        ('bh_o13_log', '80eabe3405794d66e9d029f8496f3800c5c0e6ec8cf458b6e21ac1249fde7fb0', 'call e9_str'),
    },
    "src/dos/rdcuinit.inc": {
        # Record 0051, section 4: whether DOS has the ORIG13 pointer, fixed log lines.
        ('bh_o13_on.none', '9f37822a8d0bc109f0db700707892a6ea95ed5465475832186b287d80034917f', 'call e9_str'),
        ('bh_o13_on.got', '313946cae84d6546c753e2dbb5ada3933089b74976dc3792e01f6bb8b0546168', 'call e9_str'),
        # Record 0051, sections 4.1 and 4.2: the match's failure, and the rollback's fixed lines.
        ('bh_match.bad', '4e24e4c9ea211cec84789e25c1ea8cb9fff23c24acbec152f159114c66d8be5a', 'call print'),
        ('bh_fail.back', '7ef96aedfd11cc5f6ff637d9f1104e8b867d2deea198c28148646957f5c68080', 'call print'),
        ('bh_fail.stay', 'c58f2ac0c11c836587db4fdacaa99910dfc6f8beb91a39c6cab13b18d2cc2308', 'call print'),
        # Fixed INIT notice when settings diagnostics are unavailable (rdcu_ini_late).
        ('%macro rdcu_ini_workspace', 'eb9361e61a24554f1561d3823a7a11df48799f368424d2301e1765a324f62e6e', 'call print'),
        # INIT diagnostics from settings names and numbers (ini_image_call).
        ('%macro rdcu_ini_workspace', '2c8c375547079b4c25b38230e1f1ab612c98546c0a05f764db7c48de84ca5d2a', 'call print'),
        # The fixed USB serial loading message.
        ('show_serial', 'df8105209b0943c6a0c74a4483e4c5839955047920b27b5ff0bb173d21bf37ea', 'call print'),
        # The fixed COM prefix for each configured port.
        ('show_serial.p', '63736885c8343bfb43e275498af64ebb06a4df67235037f326ee90b1930d5ade', 'call print'),
        # The COM number assigned at INIT from the switch and the BIOS port table.
        ('show_serial.p', '5763fc77b91ebb56ca91911ffc671422f6c108ee7593c734bb0ad2546bb313ab', 'call rp_dec'),
        # The line ending after the assigned USB serial ports.
        ('show_serial.p', 'ad338e8272d228633a698e1ad4bdf7a5ef44e1905e07c31a6e889c568122dfb0', 'call rp_eol'),
        # Decimal formatter for numeric startup fields.
        ('rp_dec.o', '903fd21f930c02cd1cc354a119aa800c03c3a492e9940e21271795ec60ed1bbb', 'call rp_chr'),
        # Hexadecimal formatter for numeric startup fields.
        ('rp_hex.p', 'e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855', 'call rp_chr'),
        # INIT's proof lines as the image worded them from the shell's facts (rp_text; record 0002, section 4.50).
        ('rp_text.c', '70629243e9c71d580521cf859b770b40cd53fbc78a288fe7f9a6cbb76239b9a9', 'call rp_chr'),
        # Line ending for startup output.
        ('rp_eol', 'ce6b2dc7fa2e157ace42109f224b50c3f29d7c385194b566938e9ff71efedbd5', 'call print'),
        # Test build PCI BIOS probe marker.
        ('rdcu_params.f2', '9976587a00bed70011b32130f32527ad56220d1acee3e8527a7c3b0bef72b11c', 'call e9_str'),
        # The image boot summary and its line endings.
        ('rdcu_usbboot.settle', '04d1719f814c91dbd1de9b8a52b25b959abcfa5a0218158a306eb78549aa752f', 'call print'),
        ('rdcu_usbboot.settle', '3173e15683de28b5bd14f5baa1c93b9b70374fc553c7bd3a86b0eb484f789ca7', 'call rp_eol'),
        ('rdcu_usbboot.p', '5242bef99445a08382b9a46fd69fcdbc2edfe48735de40d7cc0f80ca26f48000', 'call rp_chr'),
        # The line that the USB disk DOS started from is not served (a loader under /WIN).
        ('rdcu_report.winboot', '2958306f23bbb457e9b4fbb2e00e6e4422c227c3bfbca65edcae217e66b8c1d0', 'call ldr_print'),
        # The loader messages' shared driver name, then the fixed line (ldr_print).
        ('ldr_print', '7472dce45e88850d3f10514dc0375fcf68dfd9455b4ee099216b5e553df3c1f6', 'call print'),
        ('ldr_print', 'b8fcfcfad26447f92b8e5a77e325dd9e527e7158ea49c78adf8295bc154440de', 'jmp print'),
        # Fixed loader hand-over message.
        ('ldr_done', '0537806638f764b7cf9b2bc5b2522629ec64ea9914cf4380b0a35dc0f3b82113', 'call ldr_print'),
        # Fixed message when the loader cannot stop.
        ('ldr_stop', 'c1e18f533452aee525f8617e404ae0446623e7fd00756b75b3726ec195628576', 'call ldr_print'),
        ('ldr_stop.ref', 'ee3da0a05798870f5b52e7614ee86123f6bdb56c22e89d85123f9bda14d78da1', 'call ldr_print'),
        # Fixed message for a failed boot disk hand-over.
        ('ldr_check.not', '3ed9159d2dded2f028dfeeb3fd99d3e20d8fb514f52d1ddcbeef178bcecdf466', 'call ldr_print'),
        ('ldr_check.not', '07a00b16a5d22d21ad86a65bc7c942bb17eafc793de77f7bbdc7f2da265cb129', 'call ldr_print'),
        # Fixed loader restart and failure messages.
        ('ldr_back.not', '4748389e199ee1b780a373df3085a043cd43a5b224995e72a7ea036f3fac75f0', 'call ldr_print'),
        ('ldr_back.ask', '7082ff76cf98adb186a74e156fa7273fdd147003f417e243c36db4f9662f9e93', 'call ldr_print'),
        ('ldr_back.lost', '0c4e66ddde26ff435ae3156c6546cdb5864cb4a7fcdf74ffb1210f5dc26a8862', 'call ldr_print'),
        # Multiplex installation state and the selected ID.
        ('rdcu_mx_find.next', '684890991e01acfe92d52df3bd7f69b8fa5931b7787b7fb8e2d2038992daaa03', 'call e9_str'),
        ('rdcu_mx_find.say', 'e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855', 'call e9_str'),
        ('rdcu_mx_find.say', 'e634b2ab313a9b3d05a09edd0f7d6a50f316adc8ebdd00230b710b21edaebef8', 'call e9_hex2'),
        ('rdcu_mx_find.say', '3f3794945586e08d5abd271e3a1729b0147b4cf3e5fd97cf17a37c090587b55b', 'call e9_str'),
        # Boot disk identity and failure messages.
        # Record 0010, section 19.8: under /WIN the disk may be a USB one, section 4.12's fixed line.
        ('rdcu_bootdisk.nousb', 'd78e774582ba7aff8e8626449e4a5c3e1c6a92a6045cda34e6488a7f619f1807', 'call print'),
        ('rdcu_bootdisk.read', '239008584d46f395a3c7f8cf5860009ba608696271bd418d1eb85f32aa0ddd0a', 'call print'),
        ('rdcu_bootdisk.unread', 'bdc10a41aeb6ecf39338018421d9a01f717bc7bc23f97dff5342bf2caca16dd3', 'call print'),
        ('rdcu_bootdisk.unread', '6c4056635c5607da8d863a7efaf8f205855695ce417a94d7db890e351e841486', 'call print'),
        ('rdcu_bootdisk.hide', 'c0e882138a4220d2bd271cfb98a2ffa78e39389673d2a132acf30722d16383ea', 'call print'),
        # Interrupt mask and fixed INIT failure messages.
        ('rdcu_fail', '40f292fea14a832c1af280ade5705a516eecbc2f0f10cc1b717acfab90552e26', 'call rdcu_mask_screen'),
        ('rdcu_fail.kept', 'adf0d56f3067ee90c9ef76c4854bb44bc27d3da0041b0701f3c81f3d3d93927f', 'call print'),
        ('rdcu_fail.ni', '559bd782d146bfa5c156f8a70949e063fe06e8ddc7382fdfebdb5f53784885df', 'call print'),
        ('rdcu_fail.keep_shell', '5729f6578f55ddc0d0e7f04d26e896ab016cd6e0a3a7639b7e8e817e72ac0940', 'call print'),
        # Image contract, parameter revision and window size diagnostics.
        ('rdcu_hdr_check.ver', '0732e52aeebf8f833c7ad07c664149a27222e3b4f981e10ae6b9619be47b4a4f', 'call print'),
        ('rdcu_hdr_check.ver', '35c21299fa24d0cde795b87f315a3e97c4424d3ec80c077cbce67026528c3f38', 'call rp_ver'),
        ('rdcu_hdr_check.ver', '719e611f4cfabaf5fc970cea8066ece4e88f49438a37fc1eb58f595d589ced0d', 'call print'),
        ('rdcu_hdr_check.ver', '6c7b58f264d6c92946cf660fed1f64879cb06f522f94909ccdf208cd5fba6b74', 'call rp_ver'),
        ('rdcu_hdr_check.ver', '036ad83277469d02ea1502252056ba1254e8a80d6ce4530f1a37de3209572a67', 'call rp_eol'),
        # The parameter mismatch and package mismatch share this fixed-message output.
        ('rdcu_hdr_check.refuse', 'e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855', 'call print'),
        ('rdcu_hdr_check.big', '4eb027e051df611b05b7583078795383edf208873319186bcd3c82d6557da734', 'call print'),
        ('rdcu_hdr_check.kb', '5607f16755e0d03d99b55c28653e992b7aaedfa51a9ec92ade6e243715ff075c', 'call rp_dec'),
        ('rdcu_hdr_check.kb', 'de21340bd50498e6f367e475269bb83287490b07652f890f8a1d75aad8bcc957', 'call print'),
        ('rdcu_hdr_check.kb', '5c81c96a6ea56469d3f34344bfb9a6c61de2e90420c3a00baf52ae4bfd6955f0', 'call rp_eol'),
        # The numeric contract version and its separator.
        ('rp_ver', 'ba6dbd7f9abb01d38471ea15bcd4aa0430e1fe3f70c5c243a57da702230d7f35', 'call rp_dec'),
        ('rp_ver', '5c9c27b361f0ffa1ebc299f603cc4883eee36e216a1b45a52d1236d20275c296', 'call rp_chr'),
        ('rp_ver', '75d045e1be60ef4fd658e6c90c5a877f13bee6a61b912c1f646ed57616b99ef2', 'call rp_dec'),
        # Fixed enhanced-mode configuration messages.
        ('rdcu_ho_config.no_offer', 'e344cdfa80755b33a9a75c0155eff8d734edcb697f7718b3b731966e6ccf6a80', 'call e9_str'),
        ('rdcu_ho_config.bad', 'e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855', 'call print'),
    },
    "src/dos/rdcukbc.inc": {
        # Record 0003, section 5: no keyboard controller, one fixed line.
        ('rdcu_kbc_gate.none', '746b6e66daaccf54b5493578eb2d3bbee6ca58af4afa0a6b3444dbc0c699fd77', 'call print'),
    },
    "src/dos/rdcudos.asm": {
        # Transfer test: the fixed line for a drive request that is refused.
        ('strategy.nready', '6fe53639af06cecc08a6314fb9f773787dd082909688049e5ff328bc2c0578e4', 'call e9_str'),
        # Transfer test: one of two fixed lines that name the buffer INIT reads its files through.
        ('load_core.room', 'e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855', 'call e9_str'),
        # Exception stub with a fixed vector number.
        ('%macro excstub', '26c77b7c687edba520d46a8f4d8154cbe5fc727b4faa4ee1cc498e9b49561f03', 'jmp strict near exc_common'),
        # Exception vector, CPU frame words and CR2.
        ('exc_common.td', 'd94a1ee0b70822f642e38b5b60d429c84f6b27580bbf91f9bf11bd6b25ed9a16', 'call hex32'),
        ('exc_common.td', 'cc94e63fe69d5d9871a6abe18ce2a02d3dd29aa04f68e3f9d102ed3a748c5183', 'call hex32'),
        ('exc_common.td', '2ef6dcaa46124a35b94fb2b209d7d9a80614e549d4766bc8d3829178b9e155fd', 'call hex32'),
        ('exc_common.td', 'd7ab66869e68bfedd1c61e1a6e9603fb7ce5f3fb8fdb6845ba48addb41b762c7', 'call hex32'),
        ('exc_common.td', 'bda703f07691827858384c44d37a225935076ab6fe7e2a7e82fbee03b36bced8', 'call hex32'),
        # Test-build INT 13h entry and result diagnostics.
        ('int13', 'd416ec76a324c714ab6759aebe92ff3e3d8ede08d2a7fce1d3eb98eff707a280', 'call t13_in'),
        ('int13', '19cffacb2448f877314aaf75a61948fcbe140514c34948157033a06efb1dea0f', 'call t13_out'),
        # Test-build INT 13h function, registers, caller address and stack location, with fixed labels.
        ('t13_in', '9334d9b22035cc227e3923974d1f4f1050587268ebf307995b2ccd5e32db1a94', 'call t13_s'),
        ('t13_in', '7c40cabf00bc039f0108016378c39f043478c27207d574da7fd908cadcaedfca', 'call t13_b'),
        ('t13_in', 'a6070fe8c71e73cb1875641758f692f8566a7b3dd5c784c5ba5b4346be5417d9', 'call t13_s'),
        ('t13_in', '722681173db68f7103a5b9937977488f7a7473586a0a1948ee3cdca16303bdb4', 'call t13_w'),
        ('t13_in', '49c8e4f59b28cc7e91c93ffb7c04a741ed2ef311f61d7b115a03084a8fac7b6d', 'call t13_s'),
        ('t13_in', 'd3799a536bfff3de7869a0e06bbad7c83b48bc285db594948797c09221c6753c', 'call t13_w'),
        ('t13_in', 'c0ebba84e573ddc3b71c36ac417e5f0a357f3bd35004d013f270f4154671c6a0', 'call t13_s'),
        ('t13_in', '9cfdc2f0dc9389a68d75ad169a5ee3b5422f72d297a04fe1424c45549841a0e3', 'call t13_w'),
        ('t13_in', 'cb1f3cb40b3587d841ad48b2afc7a8d29e71f4a02bc7a89fa268535bc6d9607c', 'call t13_w'),
        ('t13_in', '6d04bd42faf1af2f967a118ca77019f22dd35a285fda1b4cbdcc9ea65f1e5555', 'call t13_s'),
        ('t13_in', 'e9adf055bdb2ac39569c98c5520125c64e827e53de68a160487778858517f820', 'call t13_w'),
        ('t13_in', 'c465c54308ef80eec8b4b267a8b13de9f6447f5dc33478f40e3853eab9805d36', 'call t13_w'),
        ('t13_out', 'd2ecb3f3e3d3403ff12b9e0b0a11af01cf8f29184642faf637c8549bcf8b9e2e', 'call t13_s'),
        ('t13_out', '929a205054bd8161ad326e9856e5fdab1e88c0d85de56bec814ccfb834199e77', 'call t13_b'),
        ('t13_out', '414ede050d6b0178da4787cd79c78ad59ac92e73a21a58a1b3f8ffd1ef5ba33d', 'call t13_s'),
        ('t13_out', '8f590ec5b82bfc764295167095e4d9feaba24df0c5106dbc452fcb5b96b5741b', 'call t13_w'),
        ('t13_out', 'bf715595d8433647118880e633581d780ed23a71523c7b437acdf51b4c7e7cb6', 'call t13_s'),
        ('t13_out', 'cee4be8ea0d47049f7038968302bbfb0825a89b33684eddb6287a92072556ec6', 'call t13_w'),
        # Disk diagnostic string loop and hex digits.
        ('t13_s', 'c4947d43c6dfb86499df11570a4a875608e457cc1fadadf128dbe9e3c54341d1', 'jmp t13_s'),
        ('t13_w', '0ce159fe2c6a9e9c588e1e770da9a74514f6f1c810ff12511406edbdcf31962a', 'call t13_b'),
        ('t13_b', '7053dbacc714b993fafd01b0b000095e8d4da2bce96d1b78466ae2dec91b1e45', 'call .n'),
        ('t13_b', 'f1cefb658101fe423420eb41fd6987cbb64a9706ab82df372b31570f843c8c19', 'call .n'),
        # Copy the shell startup message to E9.
        ('print', 'e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855', 'call rdcu_e9msg'),
        # Fixed DOS driver startup and load-error messages.
        ('do_init', 'c5405dda88dd1eaafc47da50f74523e42735399eae4d0b730a2ddb5d81fa880e', 'call print'),
        ('do_init.tscdone', '5df80a66c252b4d519416eaa1fb1c083576445998d8612a31f359ee4b6c961f5', 'call print'),
        ('do_init.xms', '4f321e7e2105d2d0150c8fc7e66ee3849317011d8d898b471485ff5332499389', 'call print'),
        ('init_block', '223bb8b5a6becfe02e3d7a39f44dcbda14683d1a264f9c0ce09ce4e94405bc31', 'call print'),
        ('load_core.nofile', 'b9ac3eab29ea0295dea45cd79657152ebc712a5dcf2baf7976201fde82816a05', 'call print'),
        ('load_core.nofile', 'a00107cfa6f9d8f6ab10f184c9eafedb9f7199571d4924173cbbc4dcc43465a9', 'call print'),
        ('load_core.bad', 'd77cb8f4e0e44b0bb761c07753cb5140da9cfca27c944a10160e4296217a4e4a', 'call print'),
        ('load_core.noemb', '1505b1cac675afa59f28e377dccc86ec658faacd348b1e852d319bd8e2e79951', 'call print'),
        ('setup_pm.fail', '1263742dc356e8a677aa2552b2b847c977db814a0f1d057663c31ae75c74cce7', 'call print'),
        # Loading line listing the COM ports assigned by INIT.
        ('init_block.bpb', '4cedce5b7e54e0cc1ca7e1b0851c371463cad30ca6743293a34f20022aeb96ae', 'call show_serial'),
        # Path of the missing core image.
        ('load_core.nofile', '61513a5481221b41ad34372b37bf100c62ac9e32073d8cc43f29e5e059cb5407', 'call printz'),
    },
    "src/dos/rdcures.inc": {
        # Longest service call entry number and elapsed ticks.
        ('rdcu_timed.long', 'e2f857c5afe28833744455fe3a383a70a75d94576027291d10fce0f228bcfd30', 'call rdcu_log_max'),
        # RTC state at startup, restore and resume.
        ('rdcu_rtc_found', '460d8419daf1a4409532dc997dfe07d9cef406183c3dafcfe6206cb52bb96a31', 'call rtc_log'),
        ('rdcu_rtc_stop.i', 'f304aa2a6a9b68c118fb4e6a63d04cff89a6e8653dcc7c078cef6b633a039bbe', 'call rtc_log'),
        ('rdcu_rtc_end', '66eb24d357ba9c1f887fcffbb5edf44ddcb6d9a53576b5c5502f4240bdaaee82', 'call rtc_log'),
        ('rdcu_rtc_auto.ask', '308b00527cc46e51e26d5b2a625ba99159cc7ed983b112a51c1729cab7c18a02', 'call rtc_log'),
        ('rdcu_rtc_auto.owed', '247875a02c6d659faeecca2d4929df93a8410c4147544245db6a3ecb611d65a4', 'call rtc_log'),
        ('rdcu_int2f.retake', '1fcc6eb3d70f9e58c310e284dc713f4cca717fad2b366269878170644ef304d7', 'call rtc_log'),
        # RTC heading, register values, PIC masks and interrupt vector.
        ('rtc_log', '9445bff63c7ee70a41432aa23c6b24c2624e113987f171aaff96cdaa1a0b154a', 'call e9_str'),
        ('rtc_log', '4da45af89e2ea7f29e7af625f1f82b7c873aec600f6039b17c3ca3166c913561', 'call e9_str'),
        ('rtc_log', '6a79d2705309e22b3da6b41d72e318885ff0570828025ae5b9199a5edddb201b', 'call e9_str'),
        ('rtc_log', '5a10d569a8df5d3151288f0bd24ea474129fc122b4336b28a1901b4bdda85912', 'call e9_hex2'),
        ('rtc_log', '4d552934d7fdd732711902ea138b75cc41306425b73714e143b8197f255ada6c', 'call e9_str'),
        ('rtc_log', '91f6735240a7f76ab6d2e6ed29ba24e78a81d8d177797b4c590adf9e533f470b', 'call e9_hex2'),
        ('rtc_log', 'c84559e943d256cf840b691c74a73ca424f9e738da8ae2c89b3df5946433974f', 'call e9_str'),
        ('rtc_log', 'd9b459f7e844c74198d47a18c1fbe6fc8fd81994ac283fe80652969d8fda9ba0', 'call e9_chr'),
        ('rtc_log', 'f00d261c222692b41022af3ee6c1e219f620e14633e00a9f54fd7a9eed054c27', 'call e9_str'),
        ('rtc_log', '586e3ee2f650d496c9cd299ff3b0177ac9663c981693ab07340b055e9d28d13c', 'call e9_chr'),
        ('rtc_log', '9290266bcab22a060ac8ec59fefd0f1227a8464bca20cdf811de9748c9d5b825', 'call e9_str'),
        ('rtc_log', '29d968af1a81058fa18e15d2b67bd060fedf355bbc7d902e6e0edb6033aba912', 'call e9_hex2'),
        ('rtc_log', 'd13f762b27a1530e976995c83684130b22d8c619217f7f3240cb01befce616cd', 'call e9_hex2'),
        ('rtc_log', 'c114366dcac66849d1bb203a1782856be8352dbe2a41115cc7284070036085c6', 'call e9_chr'),
        ('rtc_log', 'daf18646c055660cc97e151930aaf909a5066af95a77f9938bc39ace32968929', 'call e9_hex2'),
        ('rtc_log', '14e7f465b10d16af2b112f042eaabdda0eb417074ed0db458406cb110274d56b', 'call e9_hex2'),
        ('rtc_log', 'aaec743f434c3e86fc3667774e0730d3dba2972f21ccf399dec8c0d1aaf00ff1', 'call e9_str'),
        # Hex formatting of each nibble of the diagnostic byte.
        ('e9_hex2', '7053dbacc714b993fafd01b0b000095e8d4da2bce96d1b78466ae2dec91b1e45', 'call .n'),
        ('e9_hex2', 'f1cefb658101fe423420eb41fd6987cbb64a9706ab82df372b31570f843c8c19', 'call .n'),
        # Restart: the address of a pointer put back and the vector it now holds.
        ('rdcu_rst_unhook.ours', '4b141fa2e0e945d898620b17b916296f15faf2914cc6f57e27e65db3c1cafe76', 'call e9_str'),
        ('rdcu_rst_unhook.ours', 'dde6b404442564492d6db9ac0124319cc1c95eae5564f294b6dc44e6e6a49a23', 'call e9_chr'),
        ('rdcu_rst_unhook.ours', 'a5540906439c8bb12f91c14785f4fdae13783d1a2ec906b9c4672ef3d3e1d71b', 'call e9_str'),
        ('rdcu_rst_unhook.ours', 'd2999df3b8cca35fe527b478c3e5c1862440ac856a7976e3b3697e356923580d', 'call e9_chr'),
        ('rdcu_rst_unhook.ours', '73d3e918e4490045a4b34d6d6ab90a0e59ad8f12925eec02d2595e633c5c3c79', 'call e9_str'),
        ('rdcu_rst_unhook.hex', '41ae3761e31c23b8b0b20a642b4da62230f5f38ca6ab17b2f4122365d7d9cf78', 'call e9_hex2'),
        ('rdcu_rst_unhook.hex', 'd8846671bde6770c5c25f57c54dcb36ce52a0dc1a6b528d61026173b507aac9e', 'jmp e9_hex2'),
        # Fixed restart stop, fence and timeout messages.
        ('rdcu_rst_stop', '4f798c58a7e67629addd4ea5ce5f301eb7b1d30cc53dbb0603e612306f6e1ad5', 'call e9_str'),
        ('rdcu_rst_stop.settled', '4c9be6e40080092f17d98a42abf30d1eefc59d11f39e07180a6acf0220a3b4f0', 'call e9_str'),
        ('rdcu_rst_stop.again', '45feaf9af3941fc6b948be0972e03053e50ec47fa346d6ab8abd789ab70c3aca', 'call e9_str'),
        ('rdcu_rst_fence', '94246079c68fffe890c6047a76fc94b3daf516df5f60a32bd7cc1e09075a961b', 'call e9_str'),
        ('rdcu_rst_gate', 'f07eb1be31e71a8fab78010fc7f3d453ba1502e8d9ef35e96899f5588042c53e', 'call e9_str'),
        # Count of pending BIOS disk calls abandoned by Windows.
        ('rdcu_in13_reset', 'e1e27b400794fb4e74621a7c0f64aa521932f64e929b88dc413370d340365f55', 'call e9_str'),
        ('rdcu_in13_reset', '1b01e8b7840977124992b2fbb0dd167ff7dae893a44e1f6e77c12c2a3e617e17', 'call e9_dec'),
        ('rdcu_in13_reset', '60761c7b55d3f2f2db0628835a0f2661e803b41d5ef09288f6bad5f7a2045412', 'call e9_str'),
        # Service entry number, longest elapsed ticks and calculated microseconds.
        ('rdcu_log_max', '60b82a29542ceb10d48b61a9555db6a221fc94a7e659a4181193dde6884de3bb', 'call e9_str'),
        ('rdcu_log_max', '37679a7044669790be4fd0de58ee1f7db673342730c7b06b2191bfc559278101', 'call e9_dec'),
        ('rdcu_log_max', '4592b0b345dca704ccb6fb4980bf7adc05109ef7c0dd3380198969871875149b', 'call e9_str'),
        ('rdcu_log_max', 'f7d513ff7882aa8154825647d42ee7b057839faab77908d6cd2fad547c348b03', 'call e9_dec'),
        ('rdcu_log_max', 'e9e10814efcdedaf9b7cab1349532222d9c29a0d1d90d688e63932bc3b447e9a', 'call e9_str'),
        ('rdcu_log_max', '130105aa374895b978bcff72a14a972666aa14fa21a4728728f954f1299b5ec7', 'call e9_str'),
        ('rdcu_log_max', '70a197dc338f32e71f5ff2bd655627e7f9dd4ab312157eddf607138c12821e4d', 'call e9_dec'),
        ('rdcu_log_max', '3c678371f7befb15c6e6f06842d222addc486a9312078545c02c32a8b0e8a5f3', 'call e9_str'),
        ('rdcu_log_max.nous', '2be3799e86bb5b1c99615a8df9d2673d62fde98276d748a6621cbc7b3dcb6ef6', 'call e9_str'),
        # APM requested standby or suspend, BIOS return status and refusal message.
        ('rdcu_apm15.set', 'ab4f4dfe5572244e25b0519a9668eb4c3fd92e14973ddca66b23dc13c2c0924e', 'call e9_str'),
        ('rdcu_apm15.set', 'a1ebb04b22dc2daba0d18d4511d3df62e9cd3ac18c3fee7ce7316462cb2b3f7a', 'call e9_hex2'),
        ('rdcu_apm15.set', 'e53786d7684b0198c997495860730003e4dec4d924d36725db24c7253e3657a2', 'call e9_str'),
        ('rdcu_apm15.set', '5fe87ed719716c75d6f5d5f06adc9647d27cd1cb81ddeac518d2ab68b06bc705', 'call e9_str'),
        ('rdcu_apm15.set', 'f2b2bc614940bca2ddaad802eaac0fec1c54f8c7c491c58ada5675a15a7f1c98', 'call e9_chr'),
        ('rdcu_apm15.set', 'c0391dcbe8459cc83edc7f4a5ceafaa01f49c30c9f8f34b3593c74d9e4edf74f', 'call e9_str'),
        ('rdcu_apm15.set', '8020fc0d79ac4da7cc0a09d0f46ff2e244123d05b0b08de4797ed8b0c8b26c1e', 'call e9_hex2'),
        ('rdcu_apm15.set', '423b97e8e2f90268b4b34360d800eb2ea43273a23d4378702aba02eb2303cee4', 'call e9_str'),
        ('rdcu_apm15.refuse', 'e3779367224880c08c6b3104f53de5fe853df93fece62f767f38d71096a43a32', 'call e9_str'),
        # APM resume event number and fixed resume messages.
        ('apm_resume.t', '7bd1264361822d85d126cc76e95b4ad5813cf07fe0083304abc1a057f4dc0ba2', 'call apm_evlog'),
        ('apm_resume.t', '510ea1e6eee2d23b53842a4bc6a09b1224d76cbd90d6428fdd7c281663e9609c', 'call e9_str'),
        ('apm_resume.seen', 'e1d4ce55ad2256c0d2be642e953577f28b4928499af8ec632768e6eff76894c9', 'call apm_evlog'),
        ('apm_resume.seen', '1ffd19b1fd2e8599fcf315ad483708bd080c4a078f4fe29cfeb3941a2ff2a058', 'call e9_str'),
        ('apm_evlog', 'e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855', 'call e9_str'),
        ('apm_evlog', '4eb3b97f1edf22be6ce3ed5070937bd96ce14742008d410445cd748eebdd23b8', 'call e9_hex2'),
        ('apm_evlog', '570fe5c5f1c5592f01df3c4d52cf5339fd93731b0cbaa6e5e0974192e7c5ac46', 'call e9_hex2'),
        # Fixed APM hand-over message.
        ('apm_run', 'c36b81f705647e7877b15e68e461e2269dea136bdb3f18f5d0bd2bcb46289b3e', 'call e9_str'),
        # APM stop status, call count and elapsed ticks.
        ('apm_stop_body.log', 'e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855', 'call e9_str'),
        ('apm_stop_body.log', 'bee32bba9ee14e32f00e49f4544097abbf3657c5c0bbac61422abd93e33fef8d', 'call e9_dec'),
        ('apm_stop_body.log', 'f6ec56f00dcb0260d88a99badedcbb47cf092e0775f165382f21f1a8399b9a09', 'call e9_str'),
        ('apm_stop_body.log', '1158a391cb290c9a4372950497e4095416a8ba016bc9eea1decd86aae4c33363', 'call e9_dec'),
        ('apm_stop_body.log', '49fbc37aad6f62af25643c5c6db91a391280829a7065c9fa84cf275605b0eb12', 'call e9_str'),
        # Show the saved interrupt mask report on the BIOS screen.
        ('apm_suspend_body', '89d84da5a32faa55936c8d2a9f78d6c48136f5d7c3ac029c562cf2e53d7c30a5', 'jmp rdcu_mask_screen'),
        # Fixed restart test and APM start messages.
        ('rst_test', 'b7bff8f8cb560f7eb8a3aca793dddccba08b5eb5a43f99a12bd80a09754ee624', 'call e9_str'),
        ('apm_start_body.ans', 'ec4e43be69a6feb841236550d64a0e1eb27692ad7f18ec7e2c373ffea83cb3b4', 'call e9_str'),
        ('apm_start_body.ans', 'ea7f349a2020c5545c36c04da1e7c2cd254ec237e7a7965c93bcc941c7ca8bfa', 'call e9_str'),
    },
    "src/boot/rdcuboot.asm": {
        # Fixed loader startup, progress and failure messages.
        ('init_entry.whole', 'ae17417c08f5bc266b8505c8ebb0cadf98194b31bb3ceef21e9f5871451f6db2', 'call print'),
        ('init_entry.twice', 'd692f1d15ebb7e563f44daab043064a9d617487519a91fac1d454236a6849710', 'jmp fatal'),
        ('init_entry.nomem', '91416de763ce29edbd021f3f517479442d3b12763738ce40c0696075f70f2c68', 'jmp fatal'),
        ('init_entry.moved', 'b4921252b8b89fc9d8f36afc846e6ecb563b234a0e013392d3a11d2dd81b51af', 'jc fatal'),
        ('init_entry.moved', '3b1324d50bbed71ad56eb368afe9cd1d5f1fd17a06d5bfd7632223ba595bd30a', 'jc fatal'),
        ('init_entry.moved', '5f989f7858025eb1d521fabcd44f1690f71d6293e9add1b03470808a8893f898', 'jc fatal'),
        ('init_entry.moved', '4a59aba189def030415ba0c34e90ef4cebbb8d7dab454628a279a870c5b6e990', 'jc fatal'),
        ('init_entry.moved', '423e07dc8442fca9f855421e4784eae834846fc3a39eadfe384401bc30014b53', 'jc fatal'),
        ('init_entry.moved', '0b4573d1db551d55b3e2afd9a5a03948fd24bd24ffcf48fef380897fd6208db5', 'jc fatal'),
        ('init_entry.moved', '709ce6215dc19a4bb392b565ac6e10447f327c8029d1a64fa191f70e6eede0e1', 'jne fatal'),
        ('init_entry.moved', '3caf8a56b21810a02506edc35c80f2f0df8abd595af574cd7ae2d860708db5fb', 'call print'),
        ('init_entry.moved', '177004b23abc6fd4733757fce9e9d4999fff069c37132da9f1b48c0d1889e746', 'jmp fatal'),
        ('init_entry.hide', '8dd45b1f4ca8804cc9fb58bdb4916c8e3796eb7ad34122d1702aea15f830153c', 'call print'),
        ('init_entry.hide', 'd89ba0a149b44b742158fcec4dd669e16ae9a1d2984b888815c22d1dae5595e6', 'call print'),
        ('init_entry.hide', '50c3ca0099471e956f293bcf0b15e2f8ac6235870d901003c5eeeff9645da30a', 'call print'),
        ('init_entry.nomove', '6ebecda6364d74ee67f3c6d9f2fe0090958d5a591a396175bce80f86f68a2859', 'je fatal'),
        ('init_entry.nomove', '4bccf87015146ed41c429452265cc0df9561659468ef39a59f11b595790b9670', 'jne fatal'),
        ('init_entry.nomove', 'ba1037a1ae53e1d8c0f259319b7b6b7720e59e2529dcdf6210f7f90be18fc95f', 'call print'),
        ('fatal.say', 'e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855', 'call print'),
        ('fatal.say', 'f84d567e6b07ec3ed9ca7c4d668c46e4dc83deb212fa410a434292117b35e236', 'call print'),
        ('load_image', '72ad281c539a173702ea0a88307ab87a09ea6d8469baea8f52abf9ec3ed23a6a', 'call print'),
        ('load_image.copy', '1dc7f3d56c298ce4dd82bd7cb9319908b990c218377c9b545aa170e20f973381', 'call putc'),
        ('load_image.zd', '04909b0e1454b9ff3c8e27782ffd7c315c1db52c89ef96e824c4eba91c9b0373', 'call print'),
        ('usb_boot.w', '5617f4040fd394a8e3937a7fa464fd40677430ffc49ea09ef9340ecbfa9ec3cc', 'call print'),
        ('usb_serve.said', 'e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855', 'call print'),
        # Sizes of the resident allocation and DMA reserve.
        ('init_entry.hide', 'd31c2866ddd90b18cbbacc3c412c9f6b2141c5d2b1371858bfe0be838c75758d', 'call print_dec'),
        ('init_entry.hide', '37e757dd50a08b5cdeabf7346ec7feda8efec598d035e81cd9ff2cded959610b', 'call print_dec'),
        # BIOS teletype formatting of loader messages and decimal digits.
        ('print.l', '3b395cfa45ff0c667b73ab7d8454b5edcc6a523044b8937e8eab9ef46d0f8a8f', 'call putc'),
        ('print.c', 'e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855', 'call putc'),
        ('print_dec.o', '903fd21f930c02cd1cc354a119aa800c03c3a492e9940e21271795ec60ed1bbb', 'call putc'),
        # Display the image's boot summary.
        ('usb_boot.done', 'befe9ab4ccefe76075617c0acaa01b53e7b6f464eea23938d682d5071e97a4f2', 'call print'),
        # Exception stub with a fixed vector number.
        ('%macro excstub', '26c77b7c687edba520d46a8f4d8154cbe5fc727b4faa4ee1cc498e9b49561f03', 'jmp strict near exc_common'),
        # Exception vector, CPU frame words and CR2.
        ('exc_common.td', 'd94a1ee0b70822f642e38b5b60d429c84f6b27580bbf91f9bf11bd6b25ed9a16', 'call hex32'),
        ('exc_common.td', 'cc94e63fe69d5d9871a6abe18ce2a02d3dd29aa04f68e3f9d102ed3a748c5183', 'call hex32'),
        ('exc_common.td', '2ef6dcaa46124a35b94fb2b209d7d9a80614e549d4766bc8d3829178b9e155fd', 'call hex32'),
        ('exc_common.td', 'd7ab66869e68bfedd1c61e1a6e9603fb7ce5f3fb8fdb6845ba48addb41b762c7', 'call hex32'),
        ('exc_common.td', 'bda703f07691827858384c44d37a225935076ab6fe7e2a7e82fbee03b36bced8', 'call hex32'),
    },
    "src/win386/rdcuvmm.asm": {
        # Fixed enhanced-mode control entry marker.
        ('_rdcu_vxd_control', '8d89f46d73991365e3cb143f340cd6dc35a14d7c55d1da7d584ca2362958c6da', 'call _rdcu_vxd_trace'),
    },
    "src/win386/rdcuent.asm": {
        # Fixed enhanced-mode entry and exit markers.
        ('%macro trace', '6b0f4cd2320ad3843df11d788e43fcb8e05f48ee14cafadb0ccf1bb09787462d', 'call _rdcu_vxd_trace'),
    },
}


def clean_c(source):
    # Splices precede tokenization, including recognition of line comments.
    source = re.sub(r"\\\r?\n", "", source)
    return C_TOKEN.sub(lambda m: re.sub(r"[^\n]", " ", m[0])
                        if m[0].startswith(("//", "/*")) else m[0], source)


def macro_aliases(source):
    return re.findall(
        r"(?m)^[ \t]*#\s*define[ \t]+(\w+)(?:\([^\n)]*\)[ \t]*|[ \t]+)(\w+)", source
    )


def call_args(tokens, opening):
    args = [[]]
    depth = 0
    for i in range(opening + 1, len(tokens)):
        token = tokens[i]
        if token == ")" and depth == 0:
            return args if args != [[]] else [], i
        if token in ("(", "[", "{"):
            depth += 1
        elif token in (")", "]", "}"):
            depth -= 1
        if token == "," and depth == 0:
            args.append([])
        else:
            args[-1].append(token)
    return [], opening


def without_literals(source):
    return C_TOKEN.sub(lambda m: " " * len(m[0]) if m[0].startswith(('"', "'")) else m[0], source)


def c_direct(body):
    """Find port calls and screen writes, including the local video pointer."""
    code = without_literals(body)
    video_names = {"vram"}
    for m in re.finditer(r"\b(\w+)\s*=\s*[^;\n]*?\b" + VIDEO + r"\b", code, re.I):
        video_names.add(m[1])
    target = r"(?:" + "|".join(sorted(video_names)) + r")"
    store = (r"(?:\b" + target + r"\s*\[[^;\n]*?\]|\*\s*" + target
             + r"\b|\*\s*\([^;\n]*?\)[ \t]*\b" + VIDEO + r"\b)\s*"
             + r"(?:[+|&^-]?=(?!=)|\+\+|--)")
    for m in re.finditer(store, code, re.I):
        yield m.start(), "direct text-screen write"
    ports = {m[1] for m in re.finditer(r"\b(\w+)\s*=\s*(\w+)\s*;", code)
             if PORT.fullmatch(m[2])}
    for m in re.finditer(r"\b(?:outb|outw|outl|_?outp)\s*\(\s*(?:\(\w+\)\s*)*(\w+)\s*,", code):
        if PORT.fullmatch(m[1]) or m[1] in ports:
            yield m.start(), "direct debug or COM1 port write"


def c_functions(source):
    tokens = list(C_TOKEN.finditer(source))
    values = [m[0] for m in tokens]
    depth = 0
    routine = None
    for i, token in enumerate(tokens):
        value = token[0]
        if depth == 0 and value.isidentifier() and i + 1 < len(tokens) and tokens[i + 1][0] == "(":
            _, end = call_args(values, i + 1)
            if end + 1 < len(tokens) and tokens[end + 1][0] == "{":
                routine = value, tokens[end + 1].end()
        if value == "{":
            depth += 1
        elif value == "}":
            depth -= 1
            if depth == 0 and routine:
                yield *routine, token.start()
                routine = None


def keyboard_format(fmt):
    return CHORD.search(fmt) or (
        KEY_FORMAT.search(fmt) and any(m[0] != "%%" for m in CONVERSION.finditer(fmt))
    )


def safe_arg(tokens, parameters):
    arg = " ".join(tokens)
    return (arg in parameters or arg.lower() in SAFE_NAMES or bool(LITERAL.fullmatch(arg) or CLOCK.fullmatch(arg))
            or (tokens[:2] == ["sizeof", "("] and tokens[-1:] == [")"]
                and call_args(tokens, 1)[1] == len(tokens) - 1))


def normalize(call):
    return " ".join(m[0] for m in C_TOKEN.finditer(call))


TRANSFER_VXD = "src/vxd/rdcuvxfr.c"
POISON_VXD = "src/win386/rdcupsn.c"


# Existing output with verified non-keyboard operands.
EXEMPT_CALLS = {
    # Setup's look over the disks: names made of drive letters and of what DOS lists; the file is
    # read as input code for its question about the keyboard built in.
    **{("src/installer/rdcuscan.c", "scan_dirs", normalize(call)):
       "Setup's folder walk: a path of a drive letter and of names DOS listed."
       for call in (r"""sprintf(d1, "%c:\\", 'A' + drv - 1)""",
                    r"""sprintf(pat, "%c:\\*.*", 'A' + drv - 1)""",
                    r"""sprintf(d1, "%c:\\%s", 'A' + drv - 1, f1.name)""",
                    r"""sprintf(pat, "%s\\*.*", d1)""",
                    r"""sprintf(d2, "%s\\%s", d1, f2.name)""")},
    **{("src/installer/rdcuscan.c", "scan_installed", normalize(call)):
       "Setup's look for an installation: a path of the boot drive and a fixed name."
       for call in (r"""sprintf(dir, "%c:\\RDCUSB", boot)""",
                    r"""sprintf(p, "%c:\\%s", boot, files[freedos ? !k : k])""")},
    ("src/vxd/rdcuvexe.c", "rdcv_log", normalize("outb(0xE9, (u8)*line++)")):
        "Transfer test: the enhanced-mode host's fixed notices and the helpers' own.",
    (TRANSFER_VXD, "trace_value", normalize("outb(0xE9, ' ')")):
        "Transfer test: space before a pool measurement.",
    (TRANSFER_VXD, "trace_value", normalize("outb(0xE9, digits[(value >> (shift - 4)) & 15])")):
        "Transfer test: hex digit of a pool measurement.",
    **{(TRANSFER_VXD, "trace_pool", normalize(f"outb(0xE9, {arg})")):
       "Transfer test: fixed pool record prefix and line ending."
       for arg in ("'R'", "'D'", "'H'", "'O'", "13", "10")},
    **{(POISON_VXD, "poison_prefix", normalize(f"outb(0xE9, {arg})")):
       "Second-start probe: fixed line prefix." for arg in ("'R'", "'D'", "'C'", "'U'", "'V'", "'X'")},
    **{(POISON_VXD, "poison_kind", normalize(f"outb(0xE9, {arg})")):
       "Second-start probe: fixed prefix end, and the line's kind, Z or F, from the two callers."
       for arg in ("'D'", "':'", "' '", "kind")},
    (POISON_VXD, "poison_value", normalize("outb(0xE9, ' ')")):
        "Second-start probe: space before a BSS dword count.",
    (POISON_VXD, "poison_value", normalize("outb(0xE9, digits[(value >> (shift - 4)) & 15])")):
        "Second-start probe: hex digit of a BSS dword count.",
    **{(POISON_VXD, "poison_end", normalize(f"outb(0xE9, {arg})")):
       "Second-start probe: fixed line ending." for arg in ("13", "10")},
    ("src/builtin/dos/rdculapd.c", 'plat_putc', normalize("scr_putc(c)")):
        "The log's own character; no caller passes a key or a byte of the pad.",
    ("src/builtin/dos/rdculapd.c", 'rdcu_log', normalize("plat_putc(*s++)")):
        "The clock's fixed lines and numbers (rdcu_logu).",
    ("src/builtin/dos/rdculapd.c", 'rdcu_logu', normalize("rdcu_log(d + n)")):
        "A clock reading of the timer chip.",
    ("src/builtin/dos/rdculapd.c", 'rdchring_log', normalize('''kprintf("%s", message)''')):
        "The driver's fixed lines; rdchring_log is itself a checked output.",
    ("src/dos/rdcuapid.c", 'aud_log_pass', normalize(r"""rdcu_logf(0,
              "dos: USB audio %s. Engine pass %lu ticks, maximum %lu ticks. "
              "Service lateness %lu ms, maximum %lu ms.\n",
              event, aud_pass.ticks, aud_pass.max_ticks, aud_pass.late, aud_pass.max_late)""")):
        "Fixed close or over-budget notice and USB audio timing counters.",
    (SERIAL_GLUE, "ser_log_refusal", normalize(r"""rdcu_logf(2, "dos: serial: settings refused: step %s result %ld baud %lu bits %lu parity %lu stop %lu modem %02lx flow %02lx\n",
              steps[stage - 1], result, (unsigned long)v->dcb.BaudRate,
              (unsigned long)v->dcb.ByteSize, (unsigned long)v->dcb.Parity,
              (unsigned long)v->dcb.StopBits, (unsigned long)v->modem, (unsigned long)v->flow)""")):
        "Fixed settings stage and result, and numeric line, modem and flow settings.",
    (SERIAL_GLUE, 'ser_attach', normalize(r"""rdcu_logf(2, "dos: serial: CDC ACM %04x:%04x port %u\n",
              info.Vendor, info.Product, info.Interface)""")):
        "USB descriptor identifiers for an interface declined for lack of a DOS port.",
    (SERIAL_GLUE, 'ser_attach', normalize(r"""rdcu_logf(2, "dos: serial: CDC ACM %04x:%04x port %u (COM%u)\n",
              info.Vendor, info.Product, info.Interface, (unsigned)area->ports[slot].com)""")):
        "USB descriptor identifiers and the assigned DOS COM port.",
    (SERIAL_GLUE, 'ser_bridge_attach', normalize(r"""rdcu_logf(2, "dos: serial: %s %04x:%04x port %u\n",
              names[family], info.Vendor, info.Product, info.Interface)""")):
        "A fixed family name and USB descriptor identifiers for a declined port.",
    (SERIAL_GLUE, 'ser_bridge_attach', normalize(r"""rdcu_logf(2, "dos: serial: %s %04x:%04x port %u attach failed\n",
              names[family], info.Vendor, info.Product, info.Interface)""")):
        "A fixed family name and USB descriptor identifiers for a failed attach.",
    (SERIAL_GLUE, 'ser_bridge_attach', normalize(r"""rdcu_logf(2, "dos: serial: %s %04x:%04x port %u (COM%u)\n",
              names[family], info.Vendor, info.Product, info.Interface, (unsigned)area->ports[slot].com)""")):
        "A fixed family name, USB descriptor identifiers and the assigned DOS COM port.",
    (SERIAL_GLUE, 'rdcu_ser_register', normalize(r"""rdcu_log("dos: serial: the class was not registered\n")""")):
        "Fixed notice that serial class registration failed.",
    ("class/src/basic/hid/rdcuhdco.c", 'KbdReport', normalize(r"""RdcuClUtLog(RDCUCL_UT_TRACE, "kbd report of %u bytes at %u ms\n", Len, RdcuClClockMs())""")):
        "The report's length and time.",
    ("class/src/basic/hid/rdcuhdco.c", 'HidRepeat', normalize(r"""RdcuClUtLog(RDCUCL_UT_TRACE, "typematic at %u ms\n", Now)""")):
        "The time of a repeat.",
    ("src/dos/rdcuapid.c", 'cam_log', normalize("rdcu_log(RDCU_CAM_LOG_IDLE)")):
        "Fixed camera inactivity notice.",
    ("src/dos/rdcuapid.c", 'cam_log', normalize("rdcu_logf(0, RDCU_CAM_LOG_TIME, value, granted_ms)")):
        "Required and granted camera queue durations.",
    ("src/dos/rdcuapid.c", 'cam_log', normalize("rdcu_log(RDCU_CAM_LOG_TIMING)")):
        "Fixed camera timing refusal.",
    ("src/dos/rdcuapid.c", 'cam_log', normalize("rdcu_logf(0, RDCU_CAM_LOG_POOL, value)")):
        "Maximum pool size fixed by the build.",
    ("src/dos/rdcuapid.c", 'rdcu_ho_notice', normalize("rdcu_log(notice.text)")):
        "What DOS says after Windows: one of the fixed texts of this file.",
    ("src/dos/rdcuapid.c", 'cam_log', normalize("rdcu_log(RDCU_CAM_LOG_POOL_MOST)")):
        "Fixed notice that the largest pool holds no camera mode.",
    ("src/dos/rdcuapid.c", 'rdcu_api_init', normalize("rdcu_logu(n)")):
        "Mixer settings record count.",
    ("src/dos/rdcuapid.c", 'rdcu_api_volset', normalize("rdcu_logu(n)")):
        "Mixer settings record count.",
    ("src/dos/rdcuapid.c", 'rdcu_api_init', normalize(r"""rdcu_log(*path ? path : RDCU_INI_NAME)""")):
        "Mixer settings file path.",
    ("src/dos/rdcuapid.c", 'handover_log', normalize(r"""rdcu_logf(0, "HO19 COUNTS %02lX %02lX %02lX %02lX %02lX\n",
              (u32)offer->header.pci_count, (u32)offer->header.unit_count,
              (u32)offer->header.bios_count, (u32)offer->header.pci_mechanism, (u32)offer->header.last_bus)""")):
        "Boot hand-over table sizes and PCI metadata.",
    ("src/dos/rdcuapid.c", 'handover_log', normalize(r"""rdcu_logf(0, "HO19 PCI %04lX %02lX %02lX %04lX %04lX %02lX%02lX%02lX%02lX "
                     "%08lX %08lX %08lX %08lX %08lX %08lX %04lX %04lX\n",
                  (u32)p->bdf, (u32)p->type, (u32)p->disposition, (u32)p->vendor, (u32)p->device,
                  (u32)p->class_code, (u32)p->subclass, (u32)p->interface_code, (u32)p->revision,
                  p->bar[0], p->bar[1], p->bar[2], p->bar[3], p->bar[4], p->bar[5],
                  (u32)p->subsystem_vendor, (u32)p->subsystem_device)""")):
        "Boot hand-over PCI identifiers, BARs and disposition.",
    ("src/dos/rdcuapid.c", 'handover_log', normalize(r"""rdcu_logf(0, "HO19 SETTINGS %08lX %08lX %08lX %04lX %02lX %02lX %04lX %04lX\n",
              s->opts, s->opts2, s->ownership, (u32)s->pointer_speed, (u32)s->log_level,
              (u32)s->slot_request, (u32)s->version, (u32)s->count)""")):
        "Boot hand-over settings and record counts.",
    ("src/dos/rdcuapid.c", 'handover_log', normalize(r"""rdcu_logf(0, "HO19 SET %08lX %08lX %08lX\n",
                  s->entries[i].id, s->entries[i].value, s->entries[i].state)""")):
        "Boot hand-over settings entry metadata.",
    ("src/dos/rdcuapid.c", 'memory_for_windows', normalize(r"""rdcu_logf(0, "dos: memory for Windows: free XMS %lu KB, largest block %lu KB; needed %lu KB: Windows %lu, "
                 "its USB driver %lu, margin %lu: ", total, largest, need, windows, driver, RDHO_NEED_MARGIN_KB)""")):
        "Free extended memory and what Windows needs, in KB.",
    ("src/dos/rdcuapid.c", 'rdcu_api_setopt', normalize(r"""rdcu_logu((u32)v)""")):
        "Requested log level or pointer speed.",
    ("src/dos/rdcuapid.c", 'rdcu_api_flush', normalize(r"""rdcu_logu((u32)*done)""")):
        "Successful disk flush count.",
    ("src/dos/rdcuapid.c", 'rdcu_api_flush', normalize(r"""rdcu_logu((u32)*failed)""")):
        "Failed disk flush count.",
    ("src/dos/rdcuapid.c", 'rdcu_api_figures', normalize(r"""UsbLog(LOG_INFO, "dos: figures %s: interface: calls %u, of them RDCU_FN_CDREQ %u, answered without the worker %u\n",
           when, calls, cdreqs, direct)""")):
        "Aggregate service and CD request counts.",
    ("src/dos/rdcuhid.c", 'rdcu_hid_register', normalize(r"""UsbLog(LOG_INFO, "dos: hid: /SPEED: pointer speed %u percent\n", (u32)rdcu_mspeed * 2)""")):
        "Configured pointer speed.",
    ("src/dos/rdcuhid.c", 'rdcu_hid_timer', normalize(r"""UsbLog(LOG_INFO, "dos: hid: typematic BX=%04x from INT 16h 0305h: delay %u ms, %u a second, given to the core\n",
                   bx, delay, rate)""")):
        "Accepted program-supplied repeat delay and rate.",
    ("src/dos/rdcuhid.c", 'rdcu_hid_timer', normalize(r"""UsbLog(LOG_INFO, "dos: hid: typematic BX=%04x from INT 16h 0305h out of range: not changed\n", bx)""")):
        "Rejected program-supplied repeat setting.",
    ("src/dos/rdcuhid.c", 'rdcu_hid_figures', normalize(r"""UsbLog(LOG_INFO, "dos: figures %s: hid: %u keyboard(s), %u pointer(s); key events %u down, %u up; "
           "lock state given %u time(s); pointer events %u, absolute %u, the shell's mouse flags %04x, "
           "packets for the pointing device's handler %u\n",
           when, HidKeyboardCount(), HidMouseCount(), h.makes, h.breaks, h.led_sets, h.mouse, h.mouse_abs,
           rdcu_kq_flags(), rdcu_kqst.c2)""")):
        "Aggregate device, event and LED update counts and pointer flags.",
    ("src/dos/rdcuhid.c", 'rdcu_hid_figures', normalize(r"""UsbLog(LOG_INFO, "dos: figures %s: hid: bytes queued for the keyboard controller %u, most held %u, "
           "queue full %u; key events that waited for the %u ms gap %u, most at once %u, ring full %u\n",
           when, rdcu_kqst.bytes, rdcu_kqst.peak, rdcu_kqst.full, KEY_GAP_MS, h.waited, h.wait_max, h.overrun)""")):
        "Aggregate queue occupancy and overflow counts.",
    ("class/src/basic/hid/rdcuhdco.c", 'HidClAttach', normalize(r"""RdcuClUtLog(RDCUCL_UT_DBG, "hid %04x:%04x interface %u: SET_PROTOCOL failed (%d)\n", vid, pid, iface, r)""")):
        "SET_PROTOCOL completion status.",
    ("class/src/basic/hid/rdcuhdco.c", 'HidClPassAttach', normalize(r"""RdcuClUtLog(RDCUCL_UT_DBG, "hid %04x:%04x interface %u: SET_PROTOCOL failed (%d)\n", vid, pid, iface, r)""")):
        "SET_PROTOCOL completion status.",
    ("class/src/basic/hid/rdcuhdco.c", 'HidClAttach', normalize(r"""RdcuClUtLog(RDCUCL_UT_INFO, "hid %04x:%04x interface %u: PenPartner tablet mode not set (%d)\n",
                        vid, pid, iface, r)""")):
        "Tablet mode setup status.",
    ("class/src/basic/hid/rdcuhdco.c", 'HidClAttach', normalize(r"""RdcuClUtLog(RDCUCL_UT_INFO, "hid %04x:%04x interface %u: %s, %u buttons%s%s\n", vid, pid, iface,
                    h->Layout.X.Relative ? "mouse" : "absolute pointer",
                    HidButtonCount(&h->Layout),
                    h->Layout.Wheel.Valid ? ", wheel" : "", h->Layout.Pan.Valid ? ", pan" : "")""")):
        "Pointer report descriptor metadata.",
    ("class/src/basic/hid/rdcuhdco.c", 'RdcuHidRpOpen', normalize(r"""RdcuClUtLog(RDCUCL_UT_INFO, "hid %04x:%04x: reports of a %s%s\n", Vendor, Product,
                h->Kind == HID_KBD ? "keyboard" : h->Kind == HID_TOUCHPAD ? "touchpad" : "pointer",
                h->KbdToo ? " and a keyboard" : "")""")):
        "Parsed device kinds.",
    ("class/src/basic/hid/rdcuhdco.c", 'HidClPassAttach', normalize(r"""RdcuClUtLog(RDCUCL_UT_ERR, "hid %04x:%04x interface %u: its report descriptor not read whole (%d)\n",
                    vid, pid, iface, r)""")):
        "Report descriptor read status.",
    ("class/src/basic/hid/rdcuhdmw.c", 'HmBind', normalize(r"""RdcuClUtLog(RDCUCL_UT_ERR, "rdcuhdmw: the HID core was not bound, status %d\n", (int)s)""")):
        "Class binding status.",
    ("class/src/basic/hid/rdcuhdtp.c", 'ptp_new', normalize(r"""RdcuClUtLog(RDCUCL_UT_INFO, "ptp: touchpad, %d contact slot(s), %lu x %lu mm, report %u%s\n", p->nslot, p->xum / 1000,
           p->yum / 1000, p->repid, p->mode.off >= 0 ? "" : ", no input mode feature")""")):
        "Touchpad report descriptor metadata.",
    ("class/src/basic/hid/rdcuhdtp.c", 'frame', normalize(r"""RdcuClUtLog(RDCUCL_UT_TRACE, "ptp: three-finger swipe, button %d\n", p->tapbtn)""")):
        "Precision touchpad gesture.",
    ("class/src/basic/hid/rdcuhdtp.c", 'frame', normalize(r"""RdcuClUtLog(RDCUCL_UT_TRACE, "ptp: buttons %d\n", p->curbtn)""")):
        "Precision touchpad button state.",
    ("class/src/basic/hid/rdcuhdtp.c", 'frame', normalize(r"""RdcuClUtLog(RDCUCL_UT_TRACE, "ptp: pad button, button %d\n", p->btnheld)""")):
        "Precision touchpad button state.",
    ("class/src/basic/hid/rdcuhdtp.c", 'frame', normalize(r"""RdcuClUtLog(RDCUCL_UT_TRACE, "ptp: pad button up, %d contact(s)\n", n)""")):
        "Precision touchpad contact count.",
    ("class/src/basic/hid/rdcuhdtp.c", 'frame', normalize(r"""RdcuClUtLog(RDCUCL_UT_TRACE, "ptp: tap, button %d\n", p->tapbtn)""")):
        "Precision touchpad tap.",
    ("class/src/basic/hid/rdcuhdtp.c", 'frame', normalize(r"""RdcuClUtLog(RDCUCL_UT_TRACE, "ptp: wheel %d %d\n", dz, dw)""")):
        "Precision touchpad wheel motion.",
    ("class/src/basic/hid/rdcuhdtp.c", 'frame', normalize(r"""RdcuClUtLog(RDCUCL_UT_TRACE, "ptp: touch ends, %d finger(s), pointer %ld %ld\n", p->maxn, p->tdx, p->tdy)""")):
        "Precision touchpad contact count and pointer motion.",
}


def strings(tokens):
    return "".join(t[1:-1] for t in tokens if t.startswith('"'))


def physical_lines(source):
    """Map each logical line to its first source line."""
    previous_splice = False
    for line, text in enumerate(source.splitlines(), 1):
        if not previous_splice:
            yield line
        previous_splice = text.endswith("\\")


COMM_TRACE = ("src/comm/rdcucomm.c", "comm_trace")
# Pin the bounds and numeric encoding of every 0E9h write in this routine.
# An unpinned writer uses the regular direct-write checks.
COMM_TRACE_BODY = "374c162f07d1646a6f49bf7e3a050470343c5d4b00d278770edb00095f44e908"


def c_findings(path, source, sinks, functions, lines):
    strict = (path == SERIAL_GLUE or f"/{SERIAL_FOLDER}/" in path or f"/{BRIDGE_FOLDER}/" in path or
              INPUT_PATH.search(path) or INPUT_CODE.search(without_literals(source)))
    direct_ports = {}
    start = 0
    for name, body_start, end in functions:
        for offset, why in c_direct(source[start:body_start]):
            yield lines[source.count("\n", 0, start + offset)], why, "outside output routine"
        if (path, name) not in DIRECT_WRITERS:
            body = source[body_start:end]
            trace_pinned = ((path, name) == COMM_TRACE and
                            sha256(normalize(body).encode("ascii")).hexdigest() == COMM_TRACE_BODY)
            for offset, why in c_direct(body):
                if trace_pinned and re.match(r"outp\s*\(\s*0xe9\s*,", body[offset:]):
                    continue
                if why == "direct debug or COM1 port write":
                    direct_ports[body_start + offset] = name
                else:
                    yield lines[source.count("\n", 0, body_start + offset)], why, name
        start = end
    for offset, why in c_direct(source[start:]):
        yield lines[source.count("\n", 0, start + offset)], why, "outside output routine"

    # Definitions and prototypes are not calls. Keep macro replacement calls in
    # the scan so an alias with a hard-coded unsafe operand is still checked.
    pin_path = path.replace("class-working/", "class/", 1)
    exemptions = {key for key in EXEMPT_CALLS if key[0] == pin_path}
    exempt_texts = {key[-1] for key in exemptions}
    uses = Counter()
    tokens = list(C_TOKEN.finditer(source))
    values = [m[0] for m in tokens]
    for i, token in enumerate(tokens[:-1]):
        name = token[0]
        direct = token.start() in direct_ports
        if (name not in sinks and not direct) or tokens[i + 1][0] != "(":
            continue
        args, end = call_args(values, i + 1)
        if end == i + 1 or (end + 1 < len(tokens) and tokens[end + 1][0] == "{"):
            continue
        if i and tokens[i - 1][0] in ("void", "int", "char", "u32", "ULONG", "__cdecl", "#"):
            continue
        line_start = source.rfind("\n", 0, token.start()) + 1
        directive = source[line_start:token.start()]
        if re.fullmatch(r"\s*#\s*define\s*", directive):
            continue
        call = " ".join(m[0] for m in tokens[i:end + 1])
        line = lines[source.count("\n", 0, token.start())]
        if call in exempt_texts:
            routine = next((name for name, start, end in functions
                            if start <= token.start() < end), "")
            key = (pin_path, routine, call)
            if direct:
                del direct_ports[token.start()]
            if key not in exemptions:
                yield line, "C exemption belongs to another function", call
            else:
                uses[key] += 1
                if uses[key] > 1:
                    yield line, "C exemption matches multiple calls", call
            continue
        if name not in sinks:
            continue
        pos = sinks[name]
        fmt = strings(args[pos]) if pos is not None and pos < len(args) else ""
        if pos is None:
            fmt = " ".join(strings(arg) for arg in args)
        if keyboard_format(fmt):
            yield line, "keyboard data in the format", call
        elif strict:
            macro = re.match(r"\s*#\s*define\s+\w+\(([^)]*)\)", directive)
            parameters = set(re.findall(r"\w+", macro[1])) if macro else set()
            if macro and "..." in macro[1]:
                parameters.add("__VA_ARGS__")
            # Format expressions can themselves print data (for example puts).
            # Permit string literals and check each remaining argument.
            operands = args if pos is None else args[pos:]
            unsafe = [arg for arg in operands
                      if not (arg and all(t.startswith('"') for t in arg)) and not safe_arg(arg, parameters)]
            if unsafe:
                yield line, "output operand needs an exemption", call

    for offset, routine in direct_ports.items():
        yield lines[source.count("\n", 0, offset)], "direct debug or COM1 port write", routine
    for _, routine, call in sorted(exemptions - uses.keys()):
        yield 1, "C exemption matches no site", f"{routine}: {call}"


def asm_number(value, aliases):
    seen = set()
    while value in aliases and value not in seen:
        seen.add(value)
        value = aliases[value]
    if re.fullmatch(r"[0-9a-f]+h", value):
        return int(value[:-1], 16)
    if re.fullmatch(r"0x[0-9a-f]+|\d+", value):
        return int(value, 16 if value.startswith("0x") else 10)
    return None


def asm_without_comments(source):
    return ASM_TOKEN.sub(lambda m: "" if m[0].startswith(";") else m[0], source)


def asm_anchor(scope, statements, branch):
    digest = sha256("\n".join(statements).encode("ascii")).hexdigest()
    return scope, digest, branch


# Macros that only place code elsewhere in the image and are invoked once: their sites keep the
# scope of their own labels.
PLACING_MACROS = {"%macro rdcu_ho_early"}


def asm_findings(path, source, strict):
    lines = asm_without_comments(source).splitlines()
    code = [ASM_TOKEN.sub('""', line).lower() for line in lines]
    aliases = dict(m.groups() for line in code
                   if (m := re.match(r"\s*(\w+):?\s+equ\s+(\w+)\s*$", line)))
    sites = ASM_OUTPUT_SITES.get(path, set())
    previous = []
    seen = set()
    routine = scope = macro = ""
    video = set()
    dx = None
    for number, (line, instruction) in enumerate(zip(lines, code), 1):
        fmt = "".join(t[0][1:-1] for t in ASM_TOKEN.finditer(line))
        if keyboard_format(fmt):
            yield number, "keyboard data in assembly text", fmt
        label = re.match(r"\s*([.\w]+):\s*", instruction)
        statement = line
        if label:
            previous.clear()
            instruction = instruction[label.end():]
            statement = line[label.end():]
            if not label[1].startswith("."):
                routine = label[1]
            scope = routine + label[1] if label[1].startswith(".") else routine
        instruction = instruction.strip()
        if match := re.match(r"%macro\s+(\w+)\s", instruction):
            macro = f"%macro {match[1]}"
            previous.clear()
        elif instruction == "%endmacro":
            macro = ""
            previous.clear()
        if re.match(r"bits\s", instruction):
            video.clear()
            dx = None
        load = re.match(r"mov\s+(\w+)\s*,\s*(\w+)\s*$", instruction)
        if load:
            dest, value = load.groups()
            address = asm_number(value, aliases)
            if address in (0xb000, 0xb800, 0xb0000, 0xb8000) or value in video:
                video.add(dest)
            else:
                video.discard(dest)
            if dest in ("dx", "edx"):
                dx = address
        # Calls inside output routines need their own inventory entries too.
        is_output = False
        if branch := ASM_BRANCH.fullmatch(instruction):
            target = aliases.get(branch[1], branch[1])
            if target.startswith("."):
                target = routine + target
            is_output = target in ASM_OUTPUT
        if is_output:
            site = asm_anchor(scope if macro in PLACING_MACROS else macro or scope, previous, " ".join(instruction.split()))
            if site not in sites:
                yield number, "assembly output call needs an exemption", line.strip()
            elif site in seen:
                yield number, "assembly exemption matches multiple calls", line.strip()
            else:
                seen.add(site)
        if statement.strip():
            previous.append(statement.strip())
        if (path, routine) in DIRECT_WRITERS:
            continue
        out = re.match(r"out\s+(\w+)\s*,", instruction)
        if out:
            port = dx if out[1] == "dx" else asm_number(out[1], aliases)
            if port == 0xe9 or (port is not None and 0x3f8 <= port <= 0x3ff):
                yield number, "direct debug or COM1 port write", line.strip()
            elif strict and port is None:
                yield number, "unresolved output port", line.strip()
        store = re.match(r"(?:mov|xchg|add|or|and|xor|inc|dec)\s+(?:\w+\s+)?\[([^]]+)\]", instruction)
        if store and (re.search(r"\b" + VIDEO + r"\b", store[1], re.I)
                      or any(word in video or asm_number(word, aliases) in (0xb0000, 0xb8000)
                             for word in re.findall(r"\w+", store[1]))):
            yield number, "direct text-screen write", line.strip()
        if (re.match(r"(?:rep\s+)?stos[bwd]\b", instruction) and
                video.intersection({"es", "di", "edi"})):
            yield number, "direct text-screen write", line.strip()

    for scope, digest, branch in sorted(sites - seen):
        yield 1, "assembly exemption matches no site", f"{scope}: {branch} ({digest})"


def strict_assembly(assembly):
    strict = {path for path, source in assembly.items()
              if INPUT_PATH.search(path) or INPUT_CODE.search(
                  ASM_TOKEN.sub('""', asm_without_comments(source)))}
    by_name = {}
    for path in assembly:
        by_name.setdefault(Path(path).name.lower(), []).append(path)
    pending = list(strict)
    while pending:
        path = pending.pop()
        for include in ASM_INCLUDE.findall(asm_without_comments(assembly[path])):
            local = (Path(path).parent / include).as_posix()
            # NASM also finds includes through build-supplied search paths.
            targets = [local] if local in assembly else by_name.get(Path(include).name.lower(), ())
            for target in targets:
                if target not in strict:
                    strict.add(target)
                    pending.append(target)
    return strict


def scan(sources, *, whole_tree=False):
    assembly = {}
    c_files = {}
    sinks = SINKS.copy()
    aliases = []
    for path, source in sources.items():
        if Path(path).suffix.lower() in ASM_SUFFIXES:
            assembly[path] = source
            continue
        cleaned = clean_c(source)
        functions = list(c_functions(cleaned))
        c_files[path] = cleaned, functions, list(physical_lines(source))
        for name, start, end in functions:
            body = cleaned[start:end]
            if OUT.search(body) and re.search(r"\b_?outp\s*\(", body) or any(c_direct(body)):
                if (path, name) != ("src/dos/rdcuplat.c", "plat_log_open"):
                    sinks.setdefault(name, None)
        aliases.extend(macro_aliases(cleaned))
    while True:
        before = len(sinks)
        for name, replacement in aliases:
            if replacement in sinks and name not in sinks:
                sinks[name] = None
        if len(sinks) == before:
            break
    for path, (source, functions, lines) in c_files.items():
        for line, why, detail in c_findings(path, source, sinks, functions, lines):
            yield f"{path}:{line}: {why}: {detail}"
    strict = strict_assembly(assembly)
    for path, source in assembly.items():
        for line, why, detail in asm_findings(path, source, path in strict):
            yield f"{path}:{line}: {why}: {detail}"
    if whole_tree:
        for path in sorted(ASM_OUTPUT_SITES.keys() - assembly.keys()):
            for scope, digest, branch in sorted(ASM_OUTPUT_SITES[path]):
                yield f"{path}:1: assembly exemption matches no site: {scope}: {branch} ({digest})"


def self_test(root):
    rtc_statements = ['mov al, 0Ah', 'call rtc_rd']
    rtc_sample = "rtc_log:\nmov al, 0Ah\ncall rtc_rd\ncall e9_hex2"
    exc_stub = "%macro EXCSTUB 1\nexc%1:  push strict dword %1\njmp strict near exc_common"
    descriptor = 'printf("descriptor usage %u", descriptor.Usage)'
    asm_sites = {
        "src/dos/rdcures.inc": {asm_anchor("rtc_log", rtc_statements, "call e9_hex2")},
        "src/dos/rdcudos.asm": {
            asm_anchor("%macro excstub", exc_stub.splitlines()[:-1], "jmp strict near exc_common")
        },
    }
    c_sites = {("hid.c", "probe", normalize(descriptor)): "Descriptor metadata."}
    cases = [
        (SERIAL_GLUE, 'rdcu_logf(2, "received %02x", rx[0]);', True),
        ("hid.c", 'UsbLog(LOG_INFO, "dos: hid: key %02x %s", Events[i].Usage, brk);', True),
        ("hid.c", 'UsbLog(LOG_INFO, "dos: hid: lock state %x given to the core", l);', True),
        ("other.c", 'int value = Events[i].Usage; printf("data %x", value);', True),
        ("hid.c", '#define A B\n#define B(v) printf("data %x", v)\nA(value);', True),
        ("hid.c", '#define A(v)printf("data %x", v)\nA(value);', True),
        ("hid.c", '#define A(v) printf("data %x", v)\nA(1);', False),
        ("hid.c", '#define A(v) printf("data %x", value)\nA(1);', True),
        ("hid.c", '#define SEND(v) outb(0xe9, v)\nSEND(value);', True),
        ("hid.c", 'void emit(int v) { int port = 0xe9; outb((u16)port, v); }', True),
        ("hid.c", 'print' + chr(92) + '\nf("data %x", value);', True),
        ("hid.c", 'void emit(int v) { _outp(0x64, v); }\nvoid log(void) { emit(value); }', True),
        ("hid.c", 'void emit(int v) { outb(0xe9, v); }', True),
        ("hid.c", 'void emit(int v) { *(volatile int *)0xb8000 = v; }', True),
        ("kbd.asm", "in al,60h\nnew_label:\nout 0E9h, al", True),
        ("kbd.asm", "PRINTPORT equ 0E9h\nin al,60h\nnew_label:\nout PRINTPORT, al", True),
        ("kbd.asm", "in al,60h\nxor eax,eax\nout 0E9h, al", True),
        ("kbd.asm", "mov edi, 0B8000h\nagain:\nmov [edi], ax", True),
        ("kbd.asm", "mov word [0B8000h], ax", True),
        ("src/dos/rdcudos.asm", "in al, 60h\ncall e9_hex2\nout 60h, al", True),
        ("kbd.asm", "route: jnz short E9_STR", True),
        ("src/dos/rdcures.inc", "e9_str: call e9_chr", True),
        ("src/dos/rdcures.inc", rtc_sample, False),
        ("src/dos/rdcudos.asm", exc_stub, False),
        ("src/dos/rdcudos.asm", exc_stub.replace("jmp strict near exc_common", "call e9_hex2"), True),
        ("src/dos/rdcudos.asm", exc_stub + "\njmp strict near exc_common", True),
        ("src/dos/rdcures.inc", "; unrelated text\n\n" + rtc_sample, False),
        ("src/dos/rdcures.inc", rtc_sample + "\nin al, 60h\ncall e9_hex2", True),
        ("src/dos/rdcures.inc", rtc_sample + "\nmov al, 0Ah\ncall rtc_rd\ncall e9_hex2", True),
        ("src/dos/rdcures.inc", rtc_sample.replace("mov al, 0Ah", "in al, 60h"), True),
        ("src/dos/rdcures.inc", rtc_sample.replace("call e9_hex2", "call e9_chr"), True),
        ("rdcures.inc", "e9_rs1 db 'shell: restart: Ctrl+Alt+Del in the keyboard intercept: stopping the controllers', 0", True),
        ("rdcures.inc", "e9_rst db 'shell: test: a Ctrl+Alt+Del in the keyboard intercept made in the resume event', 0", True),
        ("rdcures.inc", "e9_rs1 db 'shell: restart: stopping for a restart', 0", False),
        ("hid.c", 'UsbLog(LOG_INFO, "dos: hid: lock state given to the core");', False),
        ("hid.c", 'UsbLog(LOG_INFO, "dos: hid: a key event arrived from a keyboard");', False),
        # Settings text in C passes here. Assembly output calls require site anchors.
        ("settings.c", 'printf("configuration key %s", setting);', False),
        ("settings.c", 'printf("host registry key %s%s", path, suffix);', False),
        ("hid.c", f"void probe(void) {{ {descriptor}; }}", False),
        ("hid.c", 'printf("descriptor length %u", sizeof(Events[i].Usage));', False),
        ("hid.c", 'printf("descriptor length %u", sizeof(desc) + value);', True),
    ]
    for path, source, expected in cases:
        with patch.dict(ASM_OUTPUT_SITES, asm_sites, clear=True):
            # The descriptor fixture alone carries a C exemption.
            with patch.dict(EXEMPT_CALLS, c_sites if descriptor in source else {}, clear=True):
                problems = list(scan({path: source}))
        if bool(problems) != expected:
            raise ValueError(f"self-test failed for {source!r}: {problems}")
    shell_path = "src/dos/rdcudos.asm"
    shell = (root / shell_path).read_text(encoding="ascii")
    dequeue = "        mov ax, [cs:cb+CB_KQ+bx]"
    if shell.count(dequeue) != 1:
        raise ValueError("keyboard log self-test cannot locate the shell dequeue")
    # AH holds the 8042 command and AL holds its payload. D2h is the
    # keyboard queue entry, so the inserted hex output would print its scan code.
    altered = shell.replace(dequeue, dequeue + "\n"
                            "        cmp ah, 0D2h\n"
                            "        jne .keylog_done\n"
                            "        call e9_hex2\n"
                            ".keylog_done:")
    dequeue_index = shell.count("\n", 0, shell.index(dequeue))
    line = altered.splitlines().index("        call e9_hex2", dequeue_index) + 1
    after = list(scan({shell_path: altered}))
    expected = f"{shell_path}:{line}: assembly output call needs an exemption: call e9_hex2"
    if expected not in after:
        raise ValueError(f"shell keyboard log self-test did not find {expected}")
    handover_path = "src/dos/rdcuwin.inc"
    handover = (root / handover_path).read_text(encoding="ascii")
    lookup = "        mov si, [cs:e9_hbios + bx]\n        call e9_str"
    if handover.count(lookup) != 1:
        raise ValueError("handover self-test cannot locate the BIOS notice lookup")
    before = list(asm_findings(handover_path, handover, False))
    if before:
        raise ValueError(f"handover self-test found unexpected findings: {before}")
    # Reorder the address terms to change the anchor without changing the lookup.
    altered = handover.replace(lookup, lookup.replace("e9_hbios + bx", "bx + e9_hbios"))
    line = handover.count("\n", 0, handover.index(lookup)) + 2
    after = list(asm_findings(handover_path, altered, False))
    if (line, "assembly output call needs an exemption", "call e9_str") not in after:
        raise ValueError(f"handover self-test did not reject the changed anchor: {after}")
    restart = "%ifdef RDCU_TEST_TRANSFER\n        mov si, ho_dma_restart_log\n        call e9_str\n"
    if handover.count(restart) != 1:
        raise ValueError("handover self-test cannot locate the transfer restart notice")
    # The listed call stays valid, but the same guard must not exempt another call.
    extra = handover.replace(restart, restart + "        call e9_str\n")
    line = handover.count("\n", 0, handover.index(restart)) + 4
    after = list(asm_findings(handover_path, extra, False))
    if after != [(line, "assembly output call needs an exemption", "call e9_str")]:
        raise ValueError(f"handover self-test did not isolate the unlisted transfer call: {after}")
    transfer = (root / TRANSFER_VXD).read_text(encoding="ascii")
    before = list(scan({TRANSFER_VXD: transfer}))
    if before:
        raise ValueError(f"transfer VxD self-test found unexpected findings: {before}")
    extra = transfer.replace("    outb(0xE9, 13);", "    outb(0xE9, 0);\n    outb(0xE9, 13);", 1)
    after = list(scan({TRANSFER_VXD: extra}))
    if len(after) != 1 or not after[0].endswith("direct debug or COM1 port write: trace_pool"):
        raise ValueError(f"transfer VxD self-test did not isolate the unlisted port write: {after}")
    trace_path = "src/comm/rdcucomm.c"
    trace = (root / trace_path).read_text(encoding="ascii")
    start = trace.index("static void comm_trace(")
    start = trace.index("{", start) + 1
    for write in ("outp(0x3f8, value);", "*(volatile int *)0xb8000 = value;",
                  "outp(0xe9, value);"):
        altered = trace[:start] + "\n    " + write + trace[start:]
        line = altered.count("\n", 0, start) + 2
        expected = f"{trace_path}:{line}: direct "
        if not any(problem.startswith(expected) for problem in scan({trace_path: altered})):
            raise ValueError(f"COMM trace self-test did not find {write}")
    # Relaxing a trace operand check also invalidates the port exemptions.
    if list(scan({trace_path: trace})):
        raise ValueError("COMM trace self-test rejected the pinned writer")
    for bound in ("value < 1 || value > 4", "value < 'A' || value > 'Z'",
                  "value < 'a' || value > 'z'",
                  "value > 0x0f && value != 0x10 && value != 0x20",
                  "sent->baud100 > 99999UL", "sent->bits > 9", "sent->parity > 9",
                  "sent->stop > 9", "sent->flow > 0x7f", "sent->modem > 0xff"):
        weakened = trace.replace(bound, "0")
        if weakened == trace or not any(
                "direct debug or COM1 port write: comm_trace" in problem
                for problem in scan({trace_path: weakened})):
            raise ValueError(f"COMM trace self-test allowed a changed value bound: {bound}")
    return len(cases) + 19 + exemption_test() + serial_scope_test()


def exemption_test():
    asm_path = "resident.inc"
    c_path = "hid.c"
    # Each baseline contains the full context that precedes the output.
    # Keep the three inserted loads above the previously exempted suffixes.
    log_max = ["div ecx", "mov si, e9_max4", "call e9_str", "call e9_dec"]
    apm = ["int 15h", "mov si, e9_apm3", "call e9_str", "mov al, ah", "call e9_hex2"]
    unhook = ["call e9_str", "pop si", "mov al, [si]", "call e9_hex2"]
    reports = {"rdcu_log_max": log_max, "rdcu_apm15.set": apm, "rdcu_rst_unhook.ours": unhook}
    asm_sites = {asm_path: {
        asm_anchor(scope, statements[:i], stmt)
        for scope, statements in reports.items()
        for i, stmt in enumerate(statements) if stmt.startswith("call e9_")
    }}
    baseline = "\n".join(scope.replace(".", ":\n.", 1) + ":\n" + "\n".join(statements)
                         for scope, statements in reports.items())
    c_call = 'UsbLog(LOG_INFO, "repeat setting %04x", bx)'
    c_source = f"void set_repeat(void) {{ {c_call}; }}"
    c_sites = {(c_path, "set_repeat", normalize(c_call)): "Repeat setting."}
    cases = [
        ({asm_path: baseline, c_path: c_source}, None),
        ({asm_path: baseline.replace("div ecx", "div ecx\nmovzx eax, word [cs:kq]")},
         "assembly output call needs an exemption"),
        ({asm_path: baseline.replace("mov si, e9_apm3", "mov ah, [cs:kq]\nmov si, e9_apm3")},
         "assembly output call needs an exemption"),
        ({asm_path: baseline.replace("pop si", "pop si\nmov al, [si]\nmov si, kq")},
         "assembly output call needs an exemption"),
        ({asm_path: baseline.replace("call e9_dec", "")}, "assembly exemption matches no site"),
        ({c_path: "void set_repeat(void) {}"}, "C exemption matches no site"),
        ({c_path: c_source.replace(";", f"; {c_call};")}, "C exemption matches multiple calls"),
        ({c_path: c_source + f"void key_out(void) {{ {c_call}; }}"},
         "C exemption belongs to another function"),
        ({"entry.asm": '%include "relay.inc"\nmov ax, [CB_KQ]',
          "relay.inc": '%include "leaf.inc"', "leaf.inc": "out dx, al"},
         "leaf.inc:1: unresolved output port"),
        ({"plain.asm": "call e9_hex2"}, "assembly output call needs an exemption"),
    ]
    with patch.dict(ASM_OUTPUT_SITES, asm_sites, clear=True), patch.dict(EXEMPT_CALLS, c_sites, clear=True):
        for sources, expected in cases:
            findings = list(scan(sources))
            if (expected is None and findings) or (expected and not any(expected in f for f in findings)):
                raise ValueError(f"exemption self-test expected {expected!r}, found {findings}")
    return len(cases)


def read_sources(directory, prefix):
    return {
        prefix + path.relative_to(directory).as_posix(): path.read_text(encoding="ascii")
        for path in sorted(directory.rglob("*"))
        if path.is_file() and path.suffix.lower() in SOURCE_SUFFIXES
    }


def working_class_sources(folder):
    sources = {}
    for name in CLASS_FOLDERS:
        sources.update(read_sources(folder / name, f"class/{name}/"))
    serial = folder / SERIAL_FOLDER
    units = [serial / name for name in SERIAL_UNITS]
    # The pin's "*.h" takes headers at any depth, so the working tree does too.
    for path in sorted([*units, *serial.rglob("*.h")]):
        if path.is_file():
            name = path.relative_to(serial).as_posix()
            sources[f"class/{SERIAL_FOLDER}/{name}"] = path.read_text(encoding="ascii")
    return sources


def class_sources(root, class_dir):
    env = class_dir or os.environ.get("RDCU_CLASS")
    folders = [Path(env)] if env else [
        root / "tools/rdc-usb-function-drivers", root.parent / "rdc-usb-function-drivers"
    ]
    folder = next((p for p in folders if (p / "src/basic/hid").is_dir()), None)
    if folder is None:
        # DRAFT diagnostic wording for the maintainers.
        print("class source not present: not scanned")
        return {}
    pin_file = root / "src/dos/class.commit"
    pins = re.findall(r"(?m)^([0-9a-f]{40})\s*$", pin_file.read_text(encoding="ascii"))
    if len(pins) != 1:
        raise ValueError("class.commit must hold one commit")
    pin = pins[0]

    # Use the pin's tree even when the checkout is at another commit. Also
    # check any different working files, since a local build can use those.
    if (folder / ".git").exists():
        archive = subprocess.check_output(
            ["git", "-C", str(folder), "archive", "--format=tar", pin, *CLASS_FOLDERS,
             *(f"{SERIAL_FOLDER}/{name}" for name in (*SERIAL_UNITS, "*.h"))]
        )
        with tarfile.open(fileobj=BytesIO(archive)) as tree:
            pinned = {"class/" + entry.name: tree.extractfile(entry).read().decode("ascii")
                      for entry in tree if entry.isfile() and Path(entry.name).suffix.lower() in SOURCE_SUFFIXES}
        if not any(name.startswith("class/src/basic/hid/") for name in pinned):
            raise ValueError("pinned class HID source not found")
        working = working_class_sources(folder)
        pinned.update({"class-working/" + name[len("class/"):]: source
                       for name, source in working.items()
                       if source != pinned.get(name, "").replace("\r\n", "\n")})
        return pinned

    # An exported pin folder has the build's source layout and no git metadata.
    # DRAFT diagnostic wording for the maintainers.
    print("class source export: commit identity unavailable")
    return working_class_sources(folder)


def serial_scope_test():
    """A serial leak must be found both at the pin and in changed build inputs."""
    serial = f"{SERIAL_FOLDER}/rdcusrpt.c"
    nested = f"{SERIAL_FOLDER}/inner/rdcusrx.h"
    unlinked = f"{SERIAL_FOLDER}/rdcusrnt.c"
    bridge = f"{BRIDGE_FOLDER}/ftdi/rdcusrft.c"
    hid = "src/basic/hid/rdcuhid.c"
    leak = b'RdcuClUtLog(RDCUCL_UT_INFO, "received %02x", rx[0]);'
    pin = "1" * 40

    def archive(command):
        if command[3:6] != ["archive", "--format=tar", pin]:
            raise ValueError("serial scope self-test did not read the pin")
        stream = BytesIO()
        with tarfile.open(fileobj=stream, mode="w") as tree:
            for name, data in ((hid, b"/* HID */"), (serial, leak), (nested, leak), (bridge, leak),
                               (unlinked, leak)):
                if (any(name == spec or name.startswith(spec + "/") for spec in command[6:]) or
                        any("*" in spec and fnmatchcase(name, spec) for spec in command[6:])):
                    entry = tarfile.TarInfo(name)
                    entry.size = len(data)
                    tree.addfile(entry, BytesIO(data))
        return stream.getvalue()

    with TemporaryDirectory() as work:
        root = Path(work)
        folder = root / "class"
        (folder / ".git").mkdir(parents=True)
        (folder / hid).parent.mkdir(parents=True)
        working = folder / serial
        working.parent.mkdir(parents=True)
        changed = leak.replace(b"received", b"sent").replace(b"rx", b"tx")
        working.write_bytes(changed)
        (folder / nested).parent.mkdir()
        (folder / nested).write_bytes(changed)
        (folder / bridge).parent.mkdir(parents=True)
        (folder / bridge).write_bytes(changed)
        (folder / unlinked).write_bytes(b"\xff")  # Fails decoding if read.
        pin_file = root / "src/dos/class.commit"
        pin_file.parent.mkdir(parents=True)
        pin_file.write_text(pin + "\n", encoding="ascii")
        with patch.object(subprocess, "check_output", side_effect=archive):
            problems = list(scan(class_sources(root, folder)))

    found = {problem.split(":", 1)[0] for problem in problems}
    if len(problems) != 6 or found != {tree + name for tree in ("class/", "class-working/")
                                       for name in (serial, nested, bridge)}:
        raise ValueError(f"serial scope self-test failed: {problems}")
    return len(found)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--root", type=Path, default=Path(__file__).resolve().parents[1])
    scope = parser.add_mutually_exclusive_group()
    scope.add_argument("--class-dir", type=Path)
    scope.add_argument("--src-only", action="store_true")
    parser.add_argument("--self-test", action="store_true")
    args = parser.parse_args()
    try:
        root = args.root.resolve()
        cases = self_test(root)
        if args.self_test:
            print(f"OK: key log check self-test: {cases} cases")
            return 0
        if not (root / "src").is_dir():
            raise ValueError("no src directory")
        sources = read_sources(root / "src", "src/")
        if not args.src_only:
            sources.update(class_sources(root, args.class_dir))
        problems = list(scan(sources, whole_tree=True))
    except (OSError, ValueError, subprocess.CalledProcessError) as exc:
        print(f"ERROR: key log check: {exc}")
        return 1
    if problems:
        print("ERROR: key log check:")
        for problem in problems:
            print("  " + problem)
        return 1
    print(f"OK: key log check: {len(sources)} source files ({cases} self-test cases)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
