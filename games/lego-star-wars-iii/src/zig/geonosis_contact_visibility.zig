const p = @import("protocol.zig");
const s = @import("cadence_state.zig");

pub extern fn geonosis_contact_visibility_thunk() void;
export const geonosis_contact_visibility_resume: usize = 0x436cd9;
pub export var clonewars_geonosis_contact_visibility_debug: [4]u32 = @splat(0);

pub export fn geonosis_contact_visibility(reference: usize, profile: usize, source: u32, native_value: u32) u32 {
    const saved = s.win.GetLastError();
    defer s.win.SetLastError(saved);

    var lease: s.Lease = undefined;
    if (!s.ready(&lease) or s.journal.frame.?.level != 79 or source != 1 or
        s.read(u8, 0xe91949) != 0 or !s.valid(profile, 1) or s.read(u8, profile) != 58 or
        !s.valid(reference, 8) or s.read(u8, reference + 4) & 15 != 2) return native_value;
    const actor = s.read(usize, reference);
    if (!s.valid(actor, 0x1440)) return native_value;
    const character = s.read(i16, actor + 0xdc0);
    if (character != 356 and character != 326) return native_value;
    const component = s.read(usize, actor + 0x142c);
    if (!s.valid(component, 0x70) or s.read(usize, component + 0x6c) == 0) return native_value;

    // The local render pass can change visibility while the native candidate is the same.
    var context = [2]u32{ s.read(u32, 0xfb4b6c), p.SYNC_GEONOSIS_CONTACT_VISIBILITY_SITE };
    const local: c_int = @intFromBool(native_value & 255 != 0);
    const canonical = @import("cadence_gate.zig").apply(actor, p.SYNC_ACTOR_PROJECTILE_BRANCH, p.SYNC_GEONOSIS_CONTACT_VISIBILITY, 0, local, @ptrCast(&context), &clonewars_geonosis_contact_visibility_debug);
    return (native_value & 0xffffff00) | @as(u32, @intFromBool(canonical != 0));
}

comptime {
    asm (
        \\.text
        \\.globl _geonosis_contact_visibility_thunk
        \\_geonosis_contact_visibility_thunk:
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
        \\    cld
        \\    pushl 28(%edx)
        \\    movl 8(%edx),%ecx
        \\    pushl 28(%ecx)
        \\    pushl 16(%ecx)
        \\    pushl 304(%edx)
        \\    call _geonosis_contact_visibility
        \\    addl $16,%esp
        \\    fxrstor (%esp)
        \\    movl 512(%esp),%esp
        \\    movl %eax,28(%esp)
        \\    popal
        \\    popfl
        \\    cmpb $0,0xe91949
        \\    jmp *_geonosis_contact_visibility_resume
        \\
    );
}
