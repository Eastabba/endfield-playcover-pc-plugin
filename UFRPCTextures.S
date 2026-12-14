// Workspace-owned decoded PC texture pack.  ld64 cannot link the complete
// 1.9 GiB stream as one Mach-O section, so the pack is split only at exact
// texture payload boundaries.  UFRPCTexturePack.OpenParts presents these
// adjacent sections as one logical read-only stream at runtime.
.section __UFRP00,__data,regular,no_dead_strip
.p2align 6
.globl _ufr_pc_texture_blob_part_0
.globl _ufr_pc_texture_blob_part_0_end
.private_extern _ufr_pc_texture_blob_part_0
.private_extern _ufr_pc_texture_blob_part_0_end
_ufr_pc_texture_blob_part_0:
.incbin "UFRPCTextures.part00.bin"
_ufr_pc_texture_blob_part_0_end:

.section __UFRP01,__data,regular,no_dead_strip
.p2align 6
.globl _ufr_pc_texture_blob_part_1
.globl _ufr_pc_texture_blob_part_1_end
.private_extern _ufr_pc_texture_blob_part_1
.private_extern _ufr_pc_texture_blob_part_1_end
_ufr_pc_texture_blob_part_1:
.incbin "UFRPCTextures.part01.bin"
_ufr_pc_texture_blob_part_1_end:

.section __UFRP02,__data,regular,no_dead_strip
.p2align 6
.globl _ufr_pc_texture_blob_part_2
.globl _ufr_pc_texture_blob_part_2_end
.private_extern _ufr_pc_texture_blob_part_2
.private_extern _ufr_pc_texture_blob_part_2_end
_ufr_pc_texture_blob_part_2:
.incbin "UFRPCTextures.part02.bin"
_ufr_pc_texture_blob_part_2_end:

.section __UFRP03,__data,regular,no_dead_strip
.p2align 6
.globl _ufr_pc_texture_blob_part_3
.globl _ufr_pc_texture_blob_part_3_end
.private_extern _ufr_pc_texture_blob_part_3
.private_extern _ufr_pc_texture_blob_part_3_end
_ufr_pc_texture_blob_part_3:
.incbin "UFRPCTextures.part03.bin"
_ufr_pc_texture_blob_part_3_end:

.section __UFRP04,__data,regular,no_dead_strip
.p2align 6
.globl _ufr_pc_texture_blob_part_4
.globl _ufr_pc_texture_blob_part_4_end
.private_extern _ufr_pc_texture_blob_part_4
.private_extern _ufr_pc_texture_blob_part_4_end
_ufr_pc_texture_blob_part_4:
.incbin "UFRPCTextures.part04.bin"
_ufr_pc_texture_blob_part_4_end:

.section __UFRP05,__data,regular,no_dead_strip
.p2align 6
.globl _ufr_pc_texture_blob_part_5
.globl _ufr_pc_texture_blob_part_5_end
.private_extern _ufr_pc_texture_blob_part_5
.private_extern _ufr_pc_texture_blob_part_5_end
_ufr_pc_texture_blob_part_5:
.incbin "UFRPCTextures.part05.bin"
_ufr_pc_texture_blob_part_5_end:

.section __UFRP06,__data,regular,no_dead_strip
.p2align 6
.globl _ufr_pc_texture_blob_part_6
.globl _ufr_pc_texture_blob_part_6_end
.private_extern _ufr_pc_texture_blob_part_6
.private_extern _ufr_pc_texture_blob_part_6_end
_ufr_pc_texture_blob_part_6:
.incbin "UFRPCTextures.part06.bin"
_ufr_pc_texture_blob_part_6_end:

.section __UFRP07,__data,regular,no_dead_strip
.p2align 6
.globl _ufr_pc_texture_blob_part_7
.globl _ufr_pc_texture_blob_part_7_end
.private_extern _ufr_pc_texture_blob_part_7
.private_extern _ufr_pc_texture_blob_part_7_end
_ufr_pc_texture_blob_part_7:
.incbin "UFRPCTextures.part07.bin"
_ufr_pc_texture_blob_part_7_end:
