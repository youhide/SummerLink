/* Original resident dispatch, inert until the native boot entry publishes
 * its ready marker. Preserve original arguments and return address. */
.set noreorder
.set noat
.text
.globl sl_retail_input_gate
sl_retail_input_gate:
    lui $at,0x8000
    lw $v1,0x05b4($at)
    lui $at,0x534c
    ori $at,$at,0x5254
    bne $v1,$at,1f
    nop
    j sl_runtime_poll_vector
    nop
1:
    j sl_original_queue_release
    nop
