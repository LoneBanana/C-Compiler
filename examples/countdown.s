@ Hand-written assembly: counts down from the number on the input port.
    .text
    in r0
loop:
    cmp r0, #0
    beq end
    out r0
    sub r0, r0, #1
    b loop
end:
    halt
