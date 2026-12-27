; Last _BSS contribution. The build verifies the two markers after linking.
        bits 32
segment _BSS public class=BSS use32 align=4
group DGROUP _BSS
global RDCU_BSS_END
RDCU_BSS_END:
        resd 1
