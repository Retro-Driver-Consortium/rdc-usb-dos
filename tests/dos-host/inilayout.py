"""Check the INIT assembly offsets against the wire layout used in C."""
import pathlib
import subprocess
import sys


def main():
    nasm, dos, output = sys.argv[1:]
    out = pathlib.Path(output)
    source = out.with_suffix(".asm")
    source.write_text(
        '%include "rdcuini2.inc"\n'
        'dd rdcu_ini_result_size, rdcu_ini_result.rows, rdcu_ini_result.path_lin\n'
        'dd rdcu_ini_result.msg_off, rdcu_ini_row_size, rdcu_ini_row.source\n'
        'dd rdcu_ini_row.present, rdcu_ini_msg_size, rdcu_ini_msg.value\n'
        'dd rdcu_ini_result.omitted, rdcu_ini_row.offered, rdcu_ini_msg.offered, rdcu_ini_msg.name\n'
        'dd rdcu_ini_io_size, rdcu_ini_io.line, rdcu_ini_io.text, rdcu_ini_io.size, rdcu_ini_io.console\n',
        encoding="ascii", newline="\r\n")
    subprocess.run([nasm, "-f", "bin", "-I", dos + "/", "-o", str(out), str(source)],
                   check=True)
    import struct
    assert struct.unpack("<18I", out.read_bytes()) == (26, 26, 16, 22, 12, 6, 7, 28, 4, 24, 8, 8, 12, 51, 2, 7, 23, 27)
    print("OK: DOS INI INIT assembly layout")


if __name__ == "__main__":
    main()
