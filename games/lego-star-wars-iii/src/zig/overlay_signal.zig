const com = @import("com.zig");
const std = @import("std");

extern "kernel32" fn GetModuleHandleW([*:0]const u16) callconv(.winapi) usize;
extern "kernel32" fn GetProcAddress(usize, [*:0]const u8) callconv(.winapi) usize;

const source = @embedFile("overlay_orbit.hlsl");

pub const Orbit = struct {
    center: [2]f32,
    radius: f32,
    light: f32,
};

const Vertex = extern struct { x: f32, y: f32, z: f32 = 0, rhw: f32 = 1, u: f32, v: f32 };
var bytecode: usize = 0;
var attempted = false;
var shader: usize = 0;
var shader_device: usize = 0;

pub fn releaseDevice() void {
    com.release(shader);
    shader = 0;
    shader_device = 0;
}

fn compileShader() void {
    const library = GetModuleHandleW(std.unicode.utf8ToUtf16LeStringLiteral("d3dx9_41.dll"));
    if (library == 0) return;
    attempted = true;
    const symbol = GetProcAddress(library, "D3DXCompileShader");
    if (symbol == 0) return;
    const Compile = *const fn ([*]const u8, u32, usize, usize, [*:0]const u8, [*:0]const u8, u32, *usize, *usize, ?*usize) callconv(.winapi) i32;
    const run: Compile = @ptrFromInt(symbol);
    var errors: usize = 0;
    defer com.release(errors);
    if (run(source, source.len, 0, 0, "main", "ps_3_0", 0, &bytecode, &errors, null) < 0) {
        com.release(bytecode);
        bytecode = 0;
    }
}

pub fn draw(device: usize, rect: [4]f32, time: u32, opacity: f32, orbit: Orbit) void {
    if (!attempted) compileShader();
    if (bytecode == 0) return;
    if (shader_device != device) {
        releaseDevice();
        shader_device = device;
        const words = com.method(*const fn (usize) callconv(.winapi) [*]const u32, bytecode, 3)(bytecode);
        if (com.method(*const fn (usize, [*]const u32, *usize) callconv(.winapi) i32, device, 106)(device, words, &shader) < 0) {
            com.release(shader);
            shader = 0;
        }
    }
    if (shader == 0) return;
    const fvf = com.method(*const fn (usize, u32) callconv(.winapi) i32, device, 89);
    const bind = com.method(*const fn (usize, usize) callconv(.winapi) i32, device, 107);
    if (fvf(device, 0x104) < 0) return;
    defer _ = fvf(device, 0x44);
    if (bind(device, shader) < 0) return;
    defer _ = bind(device, 0);
    const constants = [8]f32{
        @as(f32, @floatFromInt(time % 24000)) / 24000,
        opacity,
        rect[2] / rect[3],
        0,
        orbit.center[0],
        orbit.center[1],
        orbit.radius,
        orbit.light,
    };
    if (com.method(*const fn (usize, u32, *const [8]f32, u32) callconv(.winapi) i32, device, 109)(device, 0, &constants, 2) < 0) return;    const x, const y, const w, const h = rect;
    const vertices = [4]Vertex{
        .{ .x = x, .y = y, .u = 0, .v = 0 },
        .{ .x = x + w, .y = y, .u = 1, .v = 0 },
        .{ .x = x, .y = y + h, .u = 0, .v = 1 },
        .{ .x = x + w, .y = y + h, .u = 1, .v = 1 },
    };
    _ = com.method(*const fn (usize, u32, u32, *const [4]Vertex, u32) callconv(.winapi) i32, device, 83)(device, 5, 2, &vertices, @sizeOf(Vertex));
}
