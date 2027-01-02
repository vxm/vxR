# Studio binary scenes · VXB 1

Use `.vxb` for a Studio scene with a typed binary index. Use `.vx` for the renderer, external tools or text diffs. Studio keeps the original scene source in both formats, including comments, saved groups, custom attributes, whitespace, decimal spelling and unresolved references. The two formats use the same document model. Undo history, unsaved lab state, render checkpoints and outputs live outside the scene file.

VXB 1 stores references to external assets. Moving the file alone may break relative paths. Use Studio’s copy workflow when changing directories. The binary index duplicates some source information and can make the file larger. Studio currently verifies it by parsing the source on open. Faster loading and direct renderer access remain future work.

## What comes back on reopen

| Data | Owner and location |
| --- | --- |
| Geometry, transforms, instances, groups, shaders, node connections, camera, lights and authored render settings | The scene. Both formats store the same authored values and references. |
| Meshes, HDR skies, textures, height and stain maps, density data and lens files | External assets. Studio adjusts recognized relative references on **Save a Copy** or conversion to another folder. |
| Particle and crowd snapshots | Baking writes ordinary static instances to the document. Save it to keep them. A snapshot does not contain velocities, decisions or the rest of the simulation. |
| Meeting evidence, timing comparisons and memory | Separate logs and series files. Open the log or memory in Interaction Lab to continue the study. |
| Render overrides, paused films, A/B pins, measurements, sweeps and outputs | The render or comparison run owns its snapshots, recovery records and results. Continue through the Render menu or Wrangler. Converting the scene does not migrate the queue. |
| Current selection, viewport navigation, card positions, unbaked lab controls and undo history | Session state. VXB 1 does not serialize it. |

The [Studio guide](README.md#saving-and-converting-scenes) covers conversion in the app and at the command line. To check a byte-exact round trip across folders, write the final text copy back into the first folder under a fresh name. Asset path rebasing can normalize a path spelling even when it still resolves to the same file.

## Inspect a scene without opening a window

Run `editor/build/vxRStudio.app/Contents/MacOS/vxRStudio --inspect-scene path/to/scene.vxb` or pass a `.vx` file. This exercises Studio’s document reader. It reports file size, node and group counts, read and validation time, and process peak resident memory on macOS. It excludes loading referenced meshes, OpenGL and rendering. The memory figure includes the process and linked libraries.

For the 10,059-node Fallen Venus scene, these were local medians over seven fresh Release processes per format after one warm-up each, alternating formats with a render running. The binary copy used a different directory with adjusted asset paths. These numbers characterize that run only.

| Document | File bytes | Read and validate | Peak process RSS |
| --- | ---: | ---: | ---: |
| VX 1.0 | 4,740,938 | 35.53 ms | 32.75 MiB |
| VXB 1 | 8,666,240 | 68.36 ms | 41.81 MiB |

Returning the validated document directly removed a second parse. Before that change the same VXB test took 99.79 ms and 47.50 MiB. Both readers still validate the source grammar. VXB also verifies two checksums and reproduces the typed index.

## Byte layout

All numbers are little-endian. Lengths count bytes. There is no alignment padding or string terminator. Fields follow the order in each table.

| File header | Encoding | Value |
| --- | --- | --- |
| Magic | 8 bytes | `56 58 52 42 0d 0a 1a 0a` |
| Version | u32 | 1 |
| Chunk count | u32 | 2 |

Two chunks follow, first `TEXT` and then `INDX`. Each has the same header.

| Chunk | Encoding | Meaning |
| --- | --- | --- |
| Tag | 4 bytes | ASCII chunk identifier |
| Checksum | u32 | CRC-32/ISO-HDLC of the payload only, reflected polynomial `0xedb88320`, initial and final XOR `0xffffffff` |
| Length | u64 | Payload size |
| Payload | Length bytes | Chunk data |

`TEXT` holds the complete vxR ASCII 1.0 scene, byte for byte. The source is authoritative for edits and renderer export. The index uses byte offsets even for UTF-8 names.

`INDX` starts with the node count as u64 and one u64 offset per node in source order. Offsets start at the first byte of the `INDX` payload. Each offset points to a u64 field count followed by that many field records in source order. An empty scene has an eight-byte index containing zero.

| Field record | Encoding | Meaning |
| --- | --- | --- |
| Key length | u64 | Key size |
| Key | Key length bytes | ASCII attribute identifier |
| Value offset | u64 | Beginning of the value in the `TEXT` payload |
| Value length | u64 | Size of the raw value, including quotes or matrix brackets |
| Components | u8 | 0 for a quoted string, 1 for a scalar, 2 or 3 for vectors, 16 for a matrix |
| Values | Components × 8 bytes | IEEE 754 binary64 in source order. Strings use the source span directly. |

Node names, types and links use ordinary fields. Numeric entries follow the editor’s decimal conversion, including the sign of zero. Exact source tokens remain available for integer semantics and round trips.

## Validation and evolution

The [codec](SceneFile.cpp) checks the file header, chunk order, lengths, checksums and end of file. It rebuilds the canonical index from parsed source and compares all its bytes. No allocation or seek depends on an unvalidated index entry. An unsupported version, extra chunk or mismatch fails the open, so a later save cannot silently discard unfamiliar data. Checksums detect accidental damage and provide no authentication.

The [tests](test_scenefile.cpp) include an independent empty-file fixture, a precision-sensitive scene, an edit followed by undo, every single-byte truncation, bit flips across both chunks and a source paired with another valid index. Pass additional `.vx` files to `test_scenefile` to exercise real scenes.

For a future version, give optional sections explicit ownership and round-trip rules before adding them. A workspace section could hold graph layout and view preferences. Simulation sections could store recipes, seeds and agent identifiers separately from baked instances. Keep large replay logs and frame data external, with explicit references and portable asset manifests. An index-only loading path needs independent bounds checks and measured startup and memory comparisons on large instance scenes.
