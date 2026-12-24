// expect: fault: jump to a missing state
// A jump past the last instruction must stop the hardware with a fault.
// It used to look exactly like a normal finish.
    .text
    mov r0, #1
    b end
    halt
end:
