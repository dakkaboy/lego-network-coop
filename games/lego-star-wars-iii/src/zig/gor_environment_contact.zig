const p = @import("protocol.zig");
const s = @import("cadence_state.zig");
const gate = @import("cadence_gate.zig");

pub extern fn gor_environment_query_thunk() void;
pub extern fn gor_environment_actor_end_thunk() void;
pub extern fn gor_crush_hit_thunk() void;
pub extern fn gor_crush_actor_end_thunk() void;
export const gor_environment_damage_site: usize = 0x9ed2cd;
export const gor_environment_actor_end: usize = 0x9ed2ed;
export const gor_environment_actor_loop: usize = 0x9ed2f2;
export const gor_crush_actor_end: usize = 0x442cd2;
export const gor_crush_actor_loop: usize = 0x442cd7;
export const gor_crush_random_direction: usize = 0x442af1;
export const gor_crush_contact_direction: usize = 0x442bbe;
pub export var clonewars_gor_environment_contact_debug: [4]u32 = @splat(0);
pub export var clonewars_gor_crush_contact_debug: [4]u32 = @splat(0);

fn syncContact(actor: usize, native: c_int, flags: u16, debug: *[4]u32) c_int {
    const saved = s.win.GetLastError();
    defer s.win.SetLastError(saved);

    var lease: s.Lease = undefined;
    if (!s.ready(&lease) or s.journal.frame.?.level != 36 or !s.valid(actor, 0x1440)) return native;
    const character = s.read(u16, actor + 0xdc0);
    if (character != 197 and character != 198 and (flags == 0 or (character != 141 and character != 167))) return native;
    const world = s.read(usize, 0xfb4a20);
    if (!s.valid(world, 0x22e8)) return native;
    const region = s.read(usize, world + 0x22e4);
    if (!s.valid(region, 0x450)) return native;
    const gor = s.read(usize, region + 0x44c);
    if (!s.valid(gor, 0x374) or s.read(usize, gor) != 0xad8a1c or s.read(u32, gor + 0x370) != 1) return native;

    const frame = s.journal.frame.?;
    if (s.journal.host != 0) {
        if (native == 0) return 0;
    } else {
        // A guest can skip the contact query or reject its result before reaching the hit.
        if (s.fire_task_cursor >= frame.fire_task_gate_count) return 0;
        const next = &frame.fire_task_gates[s.fire_task_cursor];
        if (next.kind != p.SYNC_ACTOR_GOR_ENVIRONMENT_CONTACT or next.flags != flags or next.character != character) return 0;
        const identity = s.reference(next);
        if (s.entities_resolve_reference(&identity) != actor or !s.live(&lease)) return 0;
    }

    var clock = s.read(u32, 0xfb4b6c);
    return gate.apply(actor, p.SYNC_ACTOR_GOR_ENVIRONMENT_CONTACT, flags, 0, native, @ptrCast(&clock), debug);
}

pub export fn gor_environment_contact(actor: usize, contact: c_int) c_int {
    return syncContact(actor, @intFromBool(contact != -1), 0, &clonewars_gor_environment_contact_debug);
}

pub export fn gor_crush_contact(actor: usize, saved_stack_after_flags: usize) c_int {
    const native: c_int = if (saved_stack_after_flags == 0) 0 else if (s.read(u8, saved_stack_after_flags + 0x1a) == 0) 1 else 2;
    return syncContact(actor, native, p.SYNC_GOR_CRUSH_CONTACT, &clonewars_gor_crush_contact_debug);
}

comptime {
    asm (
        \\.text
        \\.macro gor_contact_check input, entry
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
        \\    pushl \input
        \\    pushl 4(%edx)
        \\    cld
        \\    call \entry
        \\    addl $16,%esp
        \\    fxrstor (%esp)
        \\    movl 512(%esp),%esp
        \\    testl %eax,%eax
        \\.endm
        \\.globl _gor_environment_query_thunk
        \\_gor_environment_query_thunk:
        \\    gor_contact_check 28(%edx), _gor_environment_contact
        \\    jz 1f
        \\    popal
        \\    popfl
        \\    jmp *_gor_environment_damage_site
        \\1:  popal
        \\    popfl
        \\    jmp *_gor_environment_actor_end
        \\.globl _gor_environment_actor_end_thunk
        \\_gor_environment_actor_end_thunk:
        \\    gor_contact_check $-1, _gor_environment_contact
        \\    jz 2f
        \\    popal
        \\    popfl
        \\    jmp *_gor_environment_damage_site
        \\2:  popal
        \\    popfl
        \\    movl 16(%esp),%eax
        \\    incl %eax
        \\    jmp *_gor_environment_actor_loop
        \\.globl _gor_crush_hit_thunk
        \\_gor_crush_hit_thunk:
        \\    gor_contact_check 12(%edx), _gor_crush_contact
        \\    jnz 4f
        \\    popal
        \\    popfl
        \\    jmp *_gor_crush_actor_end
        \\.globl _gor_crush_actor_end_thunk
        \\_gor_crush_actor_end_thunk:
        \\    gor_contact_check $0, _gor_crush_contact
        \\    jnz 4f
        \\    popal
        \\    popfl
        \\    movl 44(%esp),%eax
        \\    incl %eax
        \\    jmp *_gor_crush_actor_loop
        \\4:  cmpl $2,%eax
        \\    je 5f
        \\    popal
        \\    popfl
        \\    jmp *_gor_crush_contact_direction
        \\5:  popal
        \\    popfl
        \\    jmp *_gor_crush_random_direction
    );
}
