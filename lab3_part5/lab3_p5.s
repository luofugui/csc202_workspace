.global my_asm_bitset
.global my_asm_bitclr
.global my_asm_bitcheck


.text
    .align 2

// R0 = reg_value, R1 = bit_mask
my_asm_bitset:
    orrs r0, r0, r1
    bx   lr

// R0 = reg_value, R1 = bit_mask
my_asm_bitclr:
    bics r0, r0, r1
    bx   lr

// R0 = reg_value, R1 = bit_mask
my_asm_bitcheck:
    ands r0, r0, r1
    bx   lr

    .end