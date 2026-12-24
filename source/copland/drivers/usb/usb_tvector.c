/*
 * usb_tvector.c: USBCallTVector (usb_plugin.h): call a routine of another code fragment through its
 * transition vector {code, table of contents}, with four argument words. 64-byte frame: linkage 0..23,
 * parameter area 24..55, the link register at 56.
 */
#include "usb_plugin.h"

__asm__(
    "    .text\n"
    "    .align 2\n"
    "    .globl USBCallTVector\n"
    "    .type USBCallTVector,@function\n"
    "USBCallTVector:\n"
    "    mflr  0\n"
    "    stwu  1,-64(1)\n"
    "    stw   0,56(1)\n"
    "    stw   2,20(1)\n"
    "    mr    12,3\n"
    "    mr    3,4\n"
    "    mr    4,5\n"
    "    mr    5,6\n"
    "    mr    6,7\n"
    "    lwz   0,0(12)\n"
    "    lwz   2,4(12)\n"
    "    mtctr 0\n"
    "    bctrl\n"
    "    lwz   2,20(1)\n"
    "    lwz   0,56(1)\n"
    "    addi  1,1,64\n"
    "    mtlr  0\n"
    "    blr\n"
    "    .size USBCallTVector,.-USBCallTVector\n");
