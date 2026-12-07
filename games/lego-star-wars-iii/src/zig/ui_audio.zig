const std = @import("std");
const win = @import("win32.zig");
extern "winmm" fn PlaySoundW(usize, usize, u32) callconv(.winapi) i32;
extern "kernel32" fn GetTickCount() callconv(.winapi) u32;
pub const Kind = enum(u8) { hover, click, back, player1, player2, automatic, err };
const clips = [_][]const u8{
    @embedFile("assets/audio/hover.wav"),   @embedFile("assets/audio/click.wav"),   @embedFile("assets/audio/back.wav"),
    @embedFile("assets/audio/player1.wav"), @embedFile("assets/audio/player2.wav"), @embedFile("assets/audio/automatic.wav"),
    @embedFile("assets/audio/error.wav"),
};
pub var enabled = true;
pub var diagnostics: struct { played: [7]u32 = @splat(0), failures: u32 = 0 } = .{};
var last_hover: u32 = 0;
var connected = false;
var pending_connection: u8 = 0;
var native_installed = false;
pub export var clonewars_connection_audio: [3]u32 = @splat(0);

pub fn connectionStatus(active: bool) void {
    if (active == connected) return;
    connected = active;
    const pending = active and enabled and native_installed;
    @atomicStore(u8, &pending_connection, @intFromBool(pending), .release);
    if (pending) clonewars_connection_audio[0] +%= 1;
}

fn nativeMenuSounds(context: usize) callconv(.c) void {
    // The GUI can still dispatch a queued sound after the mixer is detached.
    if (context == 0) return;
    const update: *const fn (usize) callconv(.c) void = @ptrFromInt(0x6a47b0);
    update(context);
    if (@atomicLoad(u8, &pending_connection, .acquire) == 0 or !win.accessible(context, 0x100, false)) return;
    if (@atomicRmw(u8, &pending_connection, .Xchg, 0, .acq_rel) == 0) return;

    const lookup: *const fn ([*:0]const u8) callconv(.c) i16 = @ptrFromInt(0x6c5050);
    const cue = lookup("MenuSelect");
    if (cue < 0) {
        clonewars_connection_audio[2] +%= 1;
        return;
    }
    const play_native: *const fn (usize, i16, usize, usize, f32, f32, usize, usize) callconv(.{ .x86_thiscall = .{} }) void = @ptrFromInt(0x6c8a50);
    play_native(context, cue, 0, 0, 1, 1, 0, 0);
    clonewars_connection_audio[1] +%= 1;
}

pub fn installNative() void {
    // The game's GUI sound dispatcher supplies a live mixer for this tick.
    native_installed = @import("hook_transaction.zig").apply(&.{.{
        .address = 0x6b9510,
        .expected = "\xe8\x9b\xb2\xfe\xff",
        .target = @intFromPtr(&nativeMenuSounds),
        .opcode = 0xe8,
    }});
}
pub fn play(kind: Kind) void {
    if (!enabled) return;
    const now = GetTickCount();
    if (kind == .hover) {
        if (now -% last_hover < 75) return;
        last_hover = now;
    }
    const index = @backingInt(kind);
    const result = PlaySoundW(@intFromPtr(clips[index].ptr), 0, 7 | (if (kind == .hover) @as(u32, 0x10) else 0));
    if (result != 0) diagnostics.played[index] +%= 1 else if (kind != .hover) diagnostics.failures +%= 1;
}
pub fn player(value: i32) void {
    play(switch (value) {
        0 => .player1,
        1 => .player2,
        else => .automatic,
    });
}
pub fn toggle() void {
    if (enabled) {
        play(.back);
        enabled = false;
        @atomicStore(u8, &pending_connection, 0, .release);
    } else {
        enabled = true;
        play(.click);
    }
}
