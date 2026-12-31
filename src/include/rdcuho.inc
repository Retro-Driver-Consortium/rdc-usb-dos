; Private DOS to Win386 exchange. Design record 0010, sections 19.2 and 19.8.
%ifndef RDCUHO_INC
%define RDCUHO_INC
RDHO_SIGNATURE  equ 4F484452h
RDHO_VERSION    equ 21
RDHO_DMA_KB     equ 1024
RDHO_DMA_DOCK_KB equ 2048
RDHO_PCI_MAX    equ 16
RDHO_UNIT_MAX   equ 16
RDHO_BIOS_MAX   equ 8
RDHO_CD_MAX     equ 8
RDHO_NAMED_MAX  equ 16
RDHO_NVME_MAX   equ 2
RDHO_UNIT_UAS   equ 1
RDHO_BIOS_UAS   equ 2
RDHO_UAS_OFF    equ 1
%ifndef RDHO_CORE_SETTING_COUNT
    %error "Supply the selected core's RDCU_SET_COUNT"
%elif RDHO_CORE_SETTING_COUNT < 8
    %error "The handover requires at least eight core settings"
%endif
%define RDHO_SETTING_MAX RDHO_CORE_SETTING_COUNT
RDHO_PACKAGE_SIZE equ 32
RDHO_MOUSE_SIZE equ 16
RDHO_LOW        equ 500h
RDHO_HIGH       equ 0A0000h
RDHO_SW_WIN     equ 1
RDHO_SW_NOVXD   equ 2

RDHO_REVOKED    equ 0
RDHO_OFFERED    equ 1
RDHO_WIN30      equ 1
RDHO_WIN31      equ 2
RDHO_PENDING    equ 0
RDHO_DECLINED   equ 1
RDHO_PREPARED   equ 2
RDHO_RUNNING    equ 3
RDHO_EXIT       equ 4
RDHO_UNTOUCHED  equ 0
RDHO_CLEAN      equ 3
RDHO_EXIT_SAFE  equ 1
RDHO_IRQ_PROVED equ 100h

struc RDHO_FAR
.offset         resw 1
.segment        resw 1
endstruc

struc RDHO_U64
.low            resd 1
.high           resd 1
endstruc

struc RDHO_HEADER
.signature      resd 1
.size           resw 1
.version        resw 1
.generation     resd 1
.state          resb 1
.target         resb 1
.switches       resb 1
.reserved0      resb 1
.contract       resd 1
.package        resb RDHO_PACKAGE_SIZE
.mouse          resb RDHO_FAR_size
.mouse_size     resw 1
.pci_count      resb 1
.unit_count     resb 1
.bios_count     resb 1
.pci_mechanism  resb 1
.last_bus       resb 1
.reserved1      resb 1
endstruc

struc RDHO_PCI
.bdf            resw 1
.type           resb 1
.disposition    resb 1
.vendor         resw 1
.device         resw 1
.class_code     resb 1
.subclass       resb 1
.interface_code resb 1
.revision       resb 1
.bar            resd 6
.subsystem_vendor resw 1
.subsystem_device resw 1
.irq_line       resb 1
.irq_owner      resb 1
.reserved       resb 6
endstruc

struc RDHO_SETTING
.id             resd 1
.value          resd 1
.state          resd 1
endstruc

struc RDHO_SETTINGS
.opts           resd 1
.opts2          resd 1
.ownership      resd 1
.pointer_speed  resw 1
.log_level      resb 1
.slot_request   resb 1
.version        resw 1
.count          resw 1
.entries        resb RDHO_SETTING_MAX * RDHO_SETTING_size
.bridge         resd 1
.uas_bot_drive  resd 1
.uas_flags      resb 1
.reserved       resb 3
endstruc

struc RDHO_UNIT
.letter         resb 1
.type           resb 1
.state          resb 1
.partition      resb 1
.key            resd 1
.key2           resd 1
.start          resb RDHO_U64_size
.sectors        resd 1
.serial         resd 1
.media_generation resb 1
.transport      resb 1
.reserved       resb 2
.crc            resd 1
.port           resd 1
.route          resd 1
endstruc

struc RDHO_BIOS
.drive          resb 1
.state          resb 1
.cylinders      resw 1
.heads          resw 1
.sectors_per_track resw 1
.key            resd 1
.key2           resd 1
.capacity       resb RDHO_U64_size
.crc            resd 1
.port           resd 1
.route          resd 1
endstruc

struc RDHO_CD
.present        resb 1
.transport      resb 1
.reserved       resb 2
.key            resd 1
.key2           resd 1
.port           resd 1
.route          resd 1
endstruc

RDHO_STOP_MAX   equ 8

struc RDHO_STOP
.port           resd 1
.route          resd 1
.applied        resw 1
.seen           resb 1
.here           resb 1
endstruc

struc RDHO_RESULT
.generation     resd 1
.phase          resb 1
.terminal       resb 1
.reserved0      resb 2
.v86_entry      resb RDHO_FAR_size
.reason         resd 1
.pci            resd RDHO_PCI_MAX
endstruc

struc RDHO_BLOCK
.header         resb RDHO_HEADER_size
.tables_phys    resd 1
.tables_bytes   resd 1
.dma_phys       resd 1
.dma_bytes      resd 1
.resident_segment resw 1
.resident_bytes resw 1
.eligible       resw 1
.reserved       resw 1
.result         resb RDHO_RESULT_size
endstruc

struc RDHO_NAMED
.id             resd 1
.value          resd 1
endstruc

struc RDHO_NVME
.bdf            resw 1
.vendor         resw 1
.device         resw 1
.flags          resw 1
.class_rev      resd 1
.bar0           resd 1
.barlen         resd 1
.generation     resd 1
.pages_pa       resd 1
.bounce_pa      resd 1
endstruc

RDHO_LOST_MAX   equ 8
RDHO_LOST_KNOWN equ 1
struc RDHO_MARK
.key            resd 1
.key2           resd 1
.last           resd 1
.ssize          resd 1
endstruc

struc RDHO_LOST
.word           resb 1
.unnamed        resb 3
.marks          resb RDHO_LOST_MAX * RDHO_MARK_size
endstruc

struc RDHO_TABLES
.signature      resd 1
.size           resw 1
.version        resw 1
.generation     resd 1
.reserved       resd 1
.pci            resb RDHO_PCI_MAX * RDHO_PCI_size
.settings       resb RDHO_SETTINGS_size
.units          resb RDHO_UNIT_MAX * RDHO_UNIT_size
.bios           resb RDHO_BIOS_MAX * RDHO_BIOS_size
.cds            resb RDHO_CD_MAX * RDHO_CD_size
.stops          resb RDHO_STOP_MAX * RDHO_STOP_size
.named          resb RDHO_NAMED_MAX * RDHO_NAMED_size
.lost           resb RDHO_LOST_size
.nvme           resb RDHO_NVME_MAX * RDHO_NVME_size
endstruc
RDHO_SIZE       equ RDHO_BLOCK_size

%endif
