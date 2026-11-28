# DNO collision data and mission synchronization

Verified against 259 DNO files from the Windows game. Numbers in this document use zero-based indexing.

| Record | Field | Finding |
| --- | --- | --- |
| Group 6 | u16 at +0x10 | Local name index. 0xFFFF is absent. Some other indices exceed the local name table. |
| Group 6 | u16 at +0x14, byte at +0x1B | Geometry index and kind. Kind 4 selects group 10. Kind 5 selects group 11. |
| Group 10 | Vertex and face lists | Convex hull. The vertex-to-face lists agree with the faces. A separate vertex list differs from edge adjacency in 156 hulls. |
| Group 10 | Face vectors | First three components are unit normals, verified against all 31,073 faces. Fourth word and the role of the 4×4 matrix are unresolved. |
| Group 11 | Polygon words 0–3 | Vertex indices. Triangles often repeat the last index. |
| Group 11 | Polygon word 4 | Six two-bit slots in the four indices above. Bits 0–1, 2–3, 4–5 select min X, Y, Z. Bits 6–7, 8–9, 10–11 select max X, Y, Z. Bits 12–15 are zero in the corpus. |
| Group 11 | Leaf bounds and mixed tree records | Leaf bounds enclose a contiguous polygon range. Node kinds 0–2 split by axis, and kind 3 selects a leaf. Verified in 966 meshes with 71,121 leaves. |
| Group 11 | Per-polygon byte | Index into the mesh's property table. Every entry is used. |
| Group 11 | Property entry | On disk: byte, category byte, big-endian u16, byte. Both outer bytes are zero in all 1,209 entries. Bits 0–5, 10, 11 and 15 occur in the u16. Their behavior remains unresolved. |
| Group 11 | Property category 1 | Associated with named KillTerrain meshes, including all five Null_Kill meshes in Blue Shadow Virus B_TECH. Appears on 2,097 polygons in the corpus. Gameplay behavior still needs a runtime check. |

The six extremum selectors matched exactly on all 495,337 polygons. Of 115 geometry references without a local name, 37 have a byte-identical named mesh elsewhere and 26 have only one candidate name. Resource reuse can produce these matches.

| Blue Shadow Virus B_TECH object slot | Group 11 mesh | Evidence |
| --- | --- | --- |
| 80 | 6 | Name and transform indices are 0xFFFF. |
| 81 | 7 | Name and transform indices are 0xFFFF. Reflecting mesh 6 across X and offsetting Z matches all 12 vertices and 10 polygon incidences within 0.000001. |
| 82 | 8 | Latt_FallKIll_nshack. Category 0, property word 0x0003. |

Neither mirrored mesh matched any of 926 named group 11 meshes by vertex count, polygon arity and pairwise distances. A search of six GSC files for the original float32 coordinate triples in both byte orders also returned no matches.

## Network synchronization

Both peers load the installed collision geometry. For matching game data, leave the vertices, polygon bounds and tree local. For a moving or toggled collider, synchronize the object transform, activation or collision state at the native simulation boundary if the peers disagree.

| Event | Existing handling or evidence | Next check |
| --- | --- | --- |
| Scripted attack | The script dispatch journal already reconciles the shooting visibility decision against the host. | Keep the narrow hook. Exercise the existing script-dispatch regression when it changes. |
| RTS damage contact | In Battle of Geonosis, the host's final HardCell hit follows the type-2 contact path through 0x52C5E0 and 0x846280. The guest kept the final HardCell at 1 HP. A separate run on bd8ec8a captured a guest-only contact through the same path against character 428 in slot 27, at native frame 702. | Compare candidate presence and the admission checks at 0x7B4490 and 0x7B43E0. A fix must handle both directions and let the native damage handler apply the result. |
| Corridor damage | On 84d0a5f, the Blue Shadow Virus B guest lost two B1 droids at frame 12967. Both hits entered 0x96A4C0 with a null attacker, from return addresses 0x96CA0C (slot 23, flags 0x08000000) and 0x885877 (slot 26, flags 0x80000000). The host recorded neither hit in that frame. | Trace the two upstream decisions before changing the shared damage handler. |
| Rex projectile admission | For shot 2642, the host's Rex had no active action and the guest's Rex had action 83. The action table gives action 83 flag 4, which blocks native damage at 0x96A953. Since 956e9d1, Rex in B uses the same source-keyed admission replay as Anakin in C. The next run recorded matching lethal hits from shots 6145 and 6161 on both peers. | Check the full mission and retain the original hit trace for comparison. |
| Mission object activation | B_TECH flow box 288 (Remove_Fall_Kill) is a child of FLYIN_1 and calls SetVisibility on Latt_FallKIll_nshack. The two native command records point to 0x948ED0 and 0xA02620. The first resolves a scene object by name and calls 0x5A3C80. That helper sets or clears mask 0x202 in the object word at +0xB8 and can also toggle a per-object byte. The second handler uses a separate actor path. One hidden loopback run showed the object become hidden and its physics body leave the world on both peers after the turret hatch opened. | Compare the exact execution tick if this event diverges on another run. |
| Boss completion | In a hidden loopback run on 92656a2, both peers played from A through the Vindi fight. Native combat left Vindi at zero HP and set BSVirus_C_Vindi_Dead to 1 on both peers. A separate run on 24495c8 repeated the fight, resumed after the cutscene and loaded D at level 74 on both peers. The new build handles a declined aim probe targeting Jar Jar while post-cutscene motion starts. | Check mission completion and the next playable level on the same pair. |
| SpellIt admission | In D, Padme's lingering action 100 on the guest skipped four manager and eligibility checks that the host made after motion. The replay enables the native checks when the host's recorded sequence matches. A fresh hidden pair on 1e045d5 fought through the garden and opened the bomb-room door on both peers. | Verify the bomb, lift, and results transition in a full mission run. |
| Mission completion | On 873b8a4, one hidden loopback pair played A through D using native controls, defeated Vindi, set BSVirus_D_LevelComplete to 1 on both peers, opened results at level 76 and resumed play in the hub at level 3. The transitions use host-authorized epochs in sync_epoch.zig. | Repeat alongside the corridor damage investigation. |

Native addresses above are specific to the game executable analyzed for this mod.
