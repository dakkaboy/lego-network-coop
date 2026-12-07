const options = @import("game_options");
pub const panic = @import("safety.zig").panic;
pub const DllMain = @import("camera_runtime.zig").DllMain;
pub const hit_entry_enabled = options.hit_entry;
pub const constructor_query_enabled = options.constructor_query;
pub const tracy_enabled = options.tracy;
pub const lan_port: u16 = 32510;
pub const background_loopback = @import("background_loopback.zig");
pub const native_title = @import("native_title.zig");
comptime {
    _ = @import("dll_root.zig");
    _ = @import("engine_root.zig");
    _ = @import("network_root.zig");
}

const ModDescriptor = extern struct {
    magic: u32 = 0x4f47454c,
    size: u32 = @sizeOf(ModDescriptor),
    layout: u32 = 1,
    api: u32 = 1,
    kind: u32 = 1,
    flags: u32 = 0,
    priority: i32 = 0,
    id: [64]u8 = "multiplayer".* ++ @as([53]u8, @splat(0)),
    version: [32]u8 = "1.0.0".* ++ @as([27]u8, @splat(0)),
    requires: [256]u8 = @splat(0),
    conflicts: [256]u8 = @splat(0),
    exclusive_hooks: [256]u8 = @splat(0),
};

export const clonewars_mod_descriptor: ModDescriptor linksection(".legomod") = .{};
