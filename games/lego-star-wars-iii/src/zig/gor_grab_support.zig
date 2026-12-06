const p = @import("protocol.zig");
const s = @import("cadence_state.zig");

pub extern fn gor_grab_support_thunk() void;
export const gor_grab_grounded: usize = 0x44496a;
export const gor_grab_airborne: usize = 0x444b4f;
pub export var clonewars_gor_grab_support_debug: [4]u32 = @splat(0);

pub export fn gor_grab_support(task: usize, body: usize) c_int {
    const saved = s.win.GetLastError();
    defer s.win.SetLastError(saved);

    const grounded: c_int = @intFromBool(s.read(usize, body + 0xec) != 0);
    // The task keeps checking support after its one-shot hit while the victim recovers.
    if (s.read(u8, task + 0x1a) != 0) return grounded;

    var lease: s.Lease = undefined;
    if (!s.ready(&lease) or s.journal.frame.?.level != 36) return grounded;
    const owner = s.read(usize, task + 0x10);
    if (!s.valid(owner, 0x24)) return grounded;
    const gor = s.read(usize, owner + 0x20);
    const victim = s.read(usize, task + 0x14);
    if (!s.valid(gor, 0x1440) or s.read(i16, gor + 0xdc0) != 111 or !s.valid(victim, 0x1440)) return grounded;

    var clock = s.read(u32, 0xfb4b6c);
    return @import("cadence_gate.zig").apply(victim, p.SYNC_ACTOR_GOR_GRAB_SUPPORT, 0, 0, grounded, @ptrCast(&clock), &clonewars_gor_grab_support_debug);
}

comptime {
    asm (
        \\.text
        \\.globl _gor_grab_support_thunk
        \\_gor_grab_support_thunk:
        \\    pushfl
        \\    pushal
        \\    movl %esp,%edx
        \\    subl $544,%esp
        \\    andl $-16,%esp
        \\    movl %edx,512(%esp)
        \\    fxsave (%esp)
        \\    fninit
        \\    movl $0x1f80,516(%esp)
        \\    ldmxcsr 516(%esp)
        \\    subl $8,%esp
        \\    pushl 28(%edx)
        \\    pushl 4(%edx)
        \\    cld
        \\    call _gor_grab_support
        \\    addl $16,%esp
        \\    fxrstor (%esp)
        \\    movl 512(%esp),%esp
        \\    testl %eax,%eax
        \\    jz 1f
        \\    popal
        \\    popfl
        \\    jmp *_gor_grab_grounded
        \\1:  popal
        \\    popfl
        \\    jmp *_gor_grab_airborne
    );
}
