/*
 * GTA San Andreas (Xbox recomp) for the PlayStation 5 - the title folder the
 * bundle payload carries (ps5/tools/make_bundle.py's archive), included whole.
 * BUNDLE_FILE is its path, as a string.
 *
 * SPDX-License-Identifier: MIT
 */
    .section .rodata.bundle, "a"
    .balign 16
    .globl bundle_data
bundle_data:
    .incbin BUNDLE_FILE
    .globl bundle_data_end
bundle_data_end:
#if defined(__linux__)
    .section .note.GNU-stack, "", @progbits
#endif
