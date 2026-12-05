comptime {
    asm (
        \\.text
        \\.globl _rts_attack_visibility_input_bridge
        \\_rts_attack_visibility_input_bridge:
        \\pushfl
        \\    pushal
        \\    movl %esp,%eax
        \\    subl $544,%esp
        \\    andl $-16,%esp
        \\    movl %eax,512(%esp)
        \\    fxsave (%esp)
        \\    fninit
        \\    movl $0x1f80,516(%esp)
        \\    ldmxcsr 516(%esp)
        \\    cld
        \\    subl $12,%esp
        \\    pushl 16(%eax)
        \\    call _rts_attack_visibility_input
        \\    addl $16,%esp
        \\    movl 512(%esp),%edx
        \\    fxrstor (%esp)
        \\    movl %edx,%esp
        \\    popal
        \\    popfl
        \\    movl 0x24(%ebx),%eax
        \\    cmpb $0,0x27d(%eax)
        \\    jmp *_attack_visibility_resume
        \\.globl _rts_destruction_visibility_input_bridge
        \\_rts_destruction_visibility_input_bridge:
        \\    pushfl
        \\    pushal
        \\    movl %esp,%eax
        \\    subl $544,%esp
        \\    andl $-16,%esp
        \\    movl %eax,512(%esp)
        \\    fxsave (%esp)
        \\    fninit
        \\    movl $0x1f80,516(%esp)
        \\    ldmxcsr 516(%esp)
        \\    cld
        \\    subl $8,%esp
        \\    movzbl 51(%eax),%edx
        \\    pushl %edx
        \\    pushl 4(%eax)
        \\    call _rts_destruction_visibility_input
        \\    addl $16,%esp
        \\    movl 512(%esp),%edx
        \\    movb %al,51(%edx)
        \\    fxrstor (%esp)
        \\    movl %edx,%esp
        \\    popal
        \\    popfl
        \\    testl %ebx,%ebx
        \\    je 1f
        \\    jmp *_destruction_visibility_resume
        \\1:
        \\    jmp *_destruction_visibility_missing
    );
}
