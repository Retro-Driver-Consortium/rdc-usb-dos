# 0065 - A USB keyboard at Windows 3.x' "Press a key to continue"

Status: not built. The driver's limits state it (docs/using/dos-driver-limits.md).

## 1. The case

Windows 3.1 and 3.11 in 386 enhanced mode stop at "Press a key to continue"
where a file named in a device= line of SYSTEM.INI is missing. A keyboard on
USB cannot answer: at INT 2Fh 1605h the driver has stopped its controllers and
offered them to the Windows driver, which runs only later.

Read on an emulator with a UHCI controller: long after 1605h WIN386 waits in
INT 21h AH=08h, whose console driver asks INT 16h AH=11h without a pause, in
real mode. After the key it closes the file, asks for memory and enters
protected mode. No broadcast comes between. With the same line Windows 3.0
went on without a wait.

## 2. What was considered

Starting the controllers again for keyboards alone when INT 16h is asked for
a second with no key, and stopping them before the key is given: the offer
withdrawn meanwhile and made again after the stop, storage not bound.

## 3. Why not

- The start resets every port and configures every device on it, a disk's too.
  The flush at 1605h can fail or be left out; the driver logs that and goes on.
  A disk with data it has not written would be reset once more.
- What the first stop noted would have to pass a second start and stop
  unchanged: the units that hold a disk, the BIOS disks to be given back, the
  marks of lost writes, the drive letters. The code has one stop and one start
  for a run of Windows, and each clears or writes those notes.
- If the second stop does not end, Windows can no longer be refused, as it can
  at 1605h. If another program answers the key without INT 16h, Windows enters
  protected mode with the controllers still running.
- With a memory manager that runs DOS in virtual 8086 mode the wait cannot be
  told from a program's in Windows, so most of those PCs would gain nothing.

Stopping the controllers later than 1605h instead, for every start of Windows,
would put each start at risk for this rare message.
