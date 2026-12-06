const std = @import("std");
const s = @import("camera_state.zig");
const layout = @import("camera_layout.zig");
const window = @import("camera_window.zig");
const hooks = @import("hook_transaction.zig");
const log = @import("camera_log.zig").line;
extern fn camera_order_hook() void;
extern fn camera_target_end() void;
extern fn background_device_guard() void;
extern fn transition_effect_world_guard() void;
extern fn game_native_section_queue_allowed(usize, i32) c_int;
extern fn game_capture_free_play_queue(usize, i32, i32, usize) u32;
extern fn game_accept_free_play_queue(i32, u32) void;
export const background_device_continue: usize = 0x63b307;
export const background_device_skip: usize = 0x63b310;
export const transition_effect_world: usize = 0x8a1a16;
export const transition_effect_fallback: usize = 0x8a1a20;
export const transition_effect_skip: usize = 0x8a1ab9;
const ReadKeyboard = *const fn (usize) callconv(.{ .x86_thiscall = .{} }) usize;
const QueueSection = *const fn (usize, i32, i32) callconv(.{ .x86_thiscall = .{} }) u8;
var original_read_keyboard: ?ReadKeyboard = null;
var original_queue_section: ?QueueSection = null;
var background_key: u8 = 0;
var background_sampled: u8 = 0;

fn queueSection(manager: usize, destination: i32, mode: i32) callconv(.{ .x86_thiscall = .{} }) u8 {
    if (game_native_section_queue_allowed(manager, destination) == 0) return 0;
    const entry = game_capture_free_play_queue(manager, destination, mode, @returnAddress());
    const queued = original_queue_section.?(manager, destination, mode);
    if (queued != 0 and entry != 0) game_accept_free_play_queue(destination, entry);
    return queued;
}

pub fn queueBackgroundKey(scan: u8) bool {
    if (original_read_keyboard == null) return false;
    background_key = scan;
    return true;
}

fn readBackgroundKeyboard(keyboard: usize) callconv(.{ .x86_thiscall = .{} }) usize {
    const index: usize = 0xf91ef8;
    const buffers: usize = 0xf91098;
    const previous = s.load(u8, index);
    const result = original_read_keyboard.?(keyboard);
    if (background_key == 0 and background_sampled == 0) return result;
    // The native inactive path clears the buffer without advancing its index.
    const current = previous ^ 1;
    const buffer = buffers + @as(usize, current) * 256;
    if (s.load(u8, index) == previous) {
        s.store(u8, index, current);
        s.store([256]u8, buffer, s.load([256]u8, result));
        if (background_sampled != 0) s.store(u8, result + background_sampled, 0x80);
    }
    if (background_sampled != 0) s.store(u8, buffer + background_sampled, 0);
    if (background_key != 0) s.store(u8, buffer + background_key, 0x80);
    background_sampled = background_key;
    background_key = 0;
    return buffer;
}
pub fn callAt(site: usize, native: usize, target: usize, allowed: bool, prefix: []const u8) c_int {
    if (!allowed or site == 0 or native == 0 or target == 0 or !s.readable(native, prefix.len) or !s.readable(site, 5) or !std.mem.eql(u8, @as([*]const u8, @ptrFromInt(native))[0..prefix.len], prefix) or s.load(u8, site) != 0xe8) return 0;
    const destination = site +% 5 +% s.load(u32, site + 1);
    if (destination == target) return 1;
    if (destination != native) return 0;
    var expected: [5]u8 = undefined;
    expected[0] = 0xe8;
    std.mem.writeInt(u32, expected[1..5], @truncate(native -% site -% 5), .little);
    const patches = [_]hooks.Patch{.{ .address = site, .expected = &expected, .target = target, .opcode = 0xe8 }};
    return @intFromBool(hooks.apply(&patches));
}
fn replace(comptime Function: type, at: usize, expected: usize, replacement: usize, original: *?Function) void {
    if (s.load(usize, at) != expected) return;
    var protection: u32 = 0;
    if (s.win.VirtualProtect(at, 4, 4, &protection) == 0) return;
    original.* = @ptrFromInt(expected);
    s.store(usize, at, replacement);
    var unused: u32 = 0;
    _ = s.win.VirtualProtect(at, 4, protection, &unused);
}
pub fn trampoline(comptime Function: type, at: usize, prefix: []const u8, target: usize, original: *?Function) bool {
    if (!s.readable(at, prefix.len) or !std.mem.eql(u8, @as([*]const u8, @ptrFromInt(at))[0..prefix.len], prefix)) return false;
    const bridge = s.win.VirtualAlloc(0, prefix.len + 5, 0x3000, 0x40);
    if (bridge == 0) return false;
    const bytes: [*]u8 = @ptrFromInt(bridge);
    @memcpy(bytes[0..prefix.len], prefix);
    s.store(u8, bridge + prefix.len, 0xe9);
    s.store(u32, bridge + prefix.len + 1, @truncate(at +% prefix.len -% bridge -% prefix.len -% 5));
    if (s.win.FlushInstructionCache(s.win.GetCurrentProcess(), bridge, prefix.len + 5) == 0) {
        _ = s.win.VirtualFree(bridge, 0, 0x8000);
        return false;
    }
    const previous = original.*;
    original.* = @ptrFromInt(bridge);
    const patches = [_]hooks.Patch{.{ .address = at, .expected = prefix, .target = target }};
    if (!hooks.apply(&patches)) {
        original.* = previous;
        _ = s.win.VirtualFree(bridge, 0, 0x8000);
        return false;
    }
    return true;
}
pub fn mainInstall(module: usize) bool {
    s.diagnostics_install(module);
    if (comptime @hasDecl(@import("root"), "native_title")) @import("root").native_title.install();
    if (s.background_capture) {
        // A background device reset can leave a surface without its native interface.
        const patches = [_]hooks.Patch{.{ .address = 0x63b302, .expected = "\x8b\x08\x8d\x56\x10", .target = @intFromPtr(&background_device_guard) }};
        if (hooks.apply(&patches)) log("background device reset guard installed");
        if (trampoline(ReadKeyboard, 0x6348a0, "\x56\x8b\xf1\x8b\x46\x24", @intFromPtr(&readBackgroundKeyboard), &original_read_keyboard)) log("background keyboard hook installed");
    }
    for (s.tables, &s.originals) |table, *original| {
        const target = table + 8;
        var protection: u32 = 0;
        if (s.win.VirtualProtect(target, 4, 4, &protection) == 0) {
            log("VirtualProtect failed");
            return false;
        }
        original.* = @ptrFromInt(s.load(usize, target));
        _ = @atomicRmw(usize, @as(*usize, @ptrFromInt(target)), .Xchg, @intFromPtr(&layout.update), .seq_cst);
        var unused: u32 = 0;
        _ = s.win.VirtualProtect(target, 4, protection, &unused);
    }
    s.previous_proc = @bitCast(s.platform.GetWindowLongW(s.game_window, -4));
    s.win.SetLastError(0);
    const replaced = s.platform.SetWindowLongW(s.game_window, -4, @bitCast(@as(usize, @intFromPtr(&window.procedure))));
    if (replaced == 0 and s.win.GetLastError() != 0) s.previous_proc = 0;
    log(if (s.previous_proc != 0) "F10/F12 menu installed; camera override off" else "window hook failed");
    if (s.previous_proc == 0) return false;
    s.network_window_configure(s.game_window);
    const loading = s.loading_install() != 0;
    log(if (loading) "loading completion and intro synchronization installed" else "loading hook validation failed");
    const effect_guard = hooks.Patch{ .address = 0x8a1a0c, .expected = "\x80\x7d\x3c\x00\x74\x04\x85\xf6\x74\x0a", .target = @intFromPtr(&transition_effect_world_guard) };
    if (!hooks.apply(&.{effect_guard})) log("transition effect guard validation failed");
    if (!trampoline(QueueSection, 0x9097e0, "\x8b\x41\x04\x56\x8b\x74\x24\x08", @intFromPtr(&queueSection), &original_queue_section)) log("native results continuation hook validation failed");
    replace(s.Centers, s.tables[2] + 0x48, 0x775360, @intFromPtr(&layout.centers), &s.original_layout_centers);
    replace(s.Clip, s.tables[0] + 0x24, 0x775020, @intFromPtr(&layout.clip), &s.original_clip);
    _ = trampoline(s.Views, 0x7815f0, "\x55\x8b\xec\x83\xe4\xf0", @intFromPtr(&layout.renderViews), &s.original_render_views);
    s.personal_hooks_ready = s.original_layout_centers != null and s.original_clip != null and s.original_render_views != null;
    if (s.clonewars_camera_native_order_installed == 0) {
        const result = callAt(0x7834ed, 0x77fe40, @intFromPtr(&camera_order_hook), s.win.GetCurrentThreadId() == s.platform.GetWindowThreadProcessId(s.game_window, null), "\x83\xec\x0c\x53\x55\x33\xd2");
        s.clonewars_camera_native_order_installed = if (result == 1) 1 else -1;
    }
    _ = callAt(0x732bd9, 0x731d00, @intFromPtr(&layout.modelRender), s.clonewars_camera_native_order_installed == 1, "\x55\x8b\xec\x83\xe4\xf0\x6a\xff");
    log(if (s.personal_hooks_ready) "native fullscreen camera hooks installed" else "native fullscreen camera hooks incomplete");
    @import("camera_saber.zig").install();
    var finish: ?*const fn (usize) callconv(.c) void = null;
    if (trampoline(*const fn (usize) callconv(.c) void, 0x756080, "\x8b\x4c\x24\x04\xa1\x14\x0b\xfb\x00", @intFromPtr(&@import("camera_observe.zig").finishView), &finish)) {
        s.original_view_finish = finish.?;
        log("native view finish capture hook installed");
    }
    const end_site: usize = 0x781659;
    if (s.readable(end_site, 5) and s.load(u8, end_site) == 0xe8 and end_site +% 5 +% s.load(u32, end_site + 1) == 0x77afa0) {
        var prefix: [5]u8 = undefined;
        prefix[0] = 0xe8;
        std.mem.writeInt(u32, prefix[1..5], 0x77afa0 -% end_site -% 5, .little);
        const patches = [_]hooks.Patch{.{ .address = end_site, .expected = &prefix, .target = @intFromPtr(&camera_target_end), .opcode = 0xe8 }};
        if (hooks.apply(&patches)) log("native camera surface tap installed");
    }
    return s.personal_hooks_ready and loading;
}
pub export fn camera_install_qualified_main() c_int {
    if (s.game_window == 0 or s.win.GetCurrentThreadId() != s.platform.GetWindowThreadProcessId(s.game_window, null) or s.main_install_state < 0) return 0;
    if (s.main_install_state == 0) {
        s.main_install_state = -1;
        if (!mainInstall(s.camera_module)) return 0;
        s.main_install_state = 1;
    }
    @import("camera_present.zig").install();
    return 1;
}
comptime {
    _ = @import("camera_resume.zig");
    _ = @import("camera_bridges.zig");
}
