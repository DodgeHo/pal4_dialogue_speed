# PAL4 Dialogue Speed

[中文](README.md) | **English**

A native MOD for [PAL4Plus](https://gitee.com/betesla/pal4_inject) hosts that speeds up
dialogue typing in *Chinese Paladin 4* (PAL4). One switch, on or off — no slider.

- **On** — dialogue types at roughly 4x the original speed, for both Chinese and English text.
- **Off** — original pacing, restored byte-for-byte.

Nothing on disk is modified. The patch is applied to `OIRAMLOOK.dll` in memory at runtime and
undone when the switch is turned off.

## Why this exists

The English translation pack ships a permanently patched `OIRAMLOOK.dll` that types dialogue at
4x. That is fine if you only ever play the translated build. This MOD applies the same change at
runtime to **any** build, Chinese included, and lets you toggle it.

## How PAL4 reveals dialogue

PAL4 advances dialogue one character at a time inside `OIRAMLOOK.dll`. Two things gate it:

1. a **per-frame counter** — how many characters to add each frame, and
2. a **time gate** — a `0.1f` seconds-per-character delay plus a float comparison that decides
   whether enough time has passed to advance at all.

The translation pack disables both. So does this MOD.

## Patch sites

All offsets are RVAs into `OIRAMLOOK.dll` (image base `0x10000000`). In this DLL `.text` has
`VA == file offset`, so the same numbers work as file offsets.

### 1. Counter, main path — RVA `0xB127`, 13 bytes

```
original  8b 86 08 01 00 00 40 89 86 08 01 00 00
          mov  eax, [esi+0x108]
          inc  eax
          mov  [esi+0x108], eax

patched   83 86 08 01 00 00 04 90 90 90 90 90 90
          add  dword ptr [esi+0x108], 4
          nop x6
```

### 2. Counter, branch path — RVA `0xB154`, 7 bytes

```
original  40 89 86 08 01 00 00
          inc eax
          mov [esi+0x108], eax

patched   83 86 08 01 00 00 04
          add dword ptr [esi+0x108], 4
```

### 3. Per-character delay — RVA `0xB8902`, 4 bytes

```
original  cd cc cc 3d     float 0.1f    ; 100 ms per character
patched   00 00 00 00     float 0.0f
```

### 4. Time gate — RVA `0xB8ACE`, 15 bytes

```
original  d8 9e 78 08 00 00   fcomp dword ptr [esi+0x878]
          df e0               fnstsw ax
          25 00 41 00 00      and eax, 0x4100
          75 21               jnz +0x21           ; not enough time yet, skip

patched   dd d8               fstp st(0)          ; drop the comparison result
          90 x13              nop
```

## The part that is easy to get wrong

**Patching only sites 1 and 2 has no visible effect on Chinese text.**

The counter says "add 4 characters per frame", but the time gate at `0xB8ACE` still decides
whether this frame advances at all, and `0xB8902` still enforces a 100 ms gap per character. The
result is that Chinese dialogue keeps its original crawl while the counter change does nothing.

Sites 3 and 4 are what actually lift the cap. Both are needed. Sites 1 and 2 then set the pace.

A useful way to confirm this: diff the translation pack's `OIRAMLOOK.dll` against the original.
It differs in exactly these four regions (six byte runs, since the unchanged `08 01 00 00` in the
middle of sites 1 and 2 splits each into two runs).

## Safety

The MOD refuses to write anything it does not recognise.

- Before patching, every site is compared against the **original bytes** above. It also accepts
  the **already-patched form**, so running on top of the translation pack does not double-apply.
- On a mismatch the MOD skips that build entirely and writes a diagnostic line to `mod_host.log`
  with the bytes it actually found. It does not guess.
- After writing, each site is read back and compared; a failed verification is reported instead of
  being treated as success.
- Turning the switch **off** writes back the exact bytes that were present before patching, so you
  return to the original pacing without restarting.

## Build

Requires MSVC with the x86 toolchain.

```bat
build.bat
```

Output: `build\bin\dialogue_speed.dll`. The script locates Visual Studio with `vswhere`, or reuses
an existing Developer Command Prompt.

`include/pal4mods/host.h` is vendored from the PAL4Plus author SDK (MIT) so the repository builds
on its own.

## Package

The MOD must be signed, since it is a native MOD.

```powershell
python p4mod.py pack mod.json --files payload --private-key author.p4key --output dialogue_speed.p4mod.zip
python p4mod.py inspect dialogue_speed.p4mod.zip
```

`payload` must contain `bin\dialogue_speed.dll`. Keep the private key outside the repository and
reuse it for every release — changing it forces players to re-trust the author key.

## Install and test

```
PAL4Mods → MOD Management → Import ZIP
```

Confirm the author public key on first import, enable the MOD, and start the game through its
normal entry point. Open any dialogue scene and toggle **Enable faster dialogue** in the MOD
panel; the change applies immediately, no restart.

Check `mods\mod_host.log` for `dialogue_speed: patched OIRAMLOOK.dll (4 sites)` to confirm the
patch landed.

## Compatibility

| Item | Value |
| --- | --- |
| Game build | PAL4 RW 1.1 (`pal4_rw_11`) |
| Host ABI | `pal4_mod_register_v1`, ABI v1 |
| Conflicts | none declared |

Only the RW 1.1 `OIRAMLOOK.dll` layout is verified. Other builds are detected and skipped rather
than patched blindly.

## License

MIT. See [LICENSE](LICENSE).

`include/pal4mods/host.h` is from the PAL4Plus author SDK, also MIT.
