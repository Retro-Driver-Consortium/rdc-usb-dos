; rdculapm.inc - the package mark of RDCULAP.SYS, RDCULAP.BIN and RDCULAPI.MOD: 16 bytes of text
; and the 32-byte package ID of scripts/rdcu-package.py. It lies in the last 512 bytes of the
; image and of the module (their end-of-file segment: no code or data of theirs is moved); RDCULAP.SYS compares it at INIT before it touches anything. NASM.
; Written new in rdc-usb-dos.
%include "rdcupkg.inc"
PACKAGE_MARK    equ 48
package_mark:   db 'RDCULAP PACKAGE', 0
                db RDCU_PACKAGE_BYTES
