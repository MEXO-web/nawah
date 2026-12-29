# The runtime check and the four texture dependencies (2026-12-29)

## Resolved: the four files are in the repository

The `runtime` job failed at `Build and draw` on 2026-12-29 because the 17 building models
reconciled that day name four textures the repository did not carry. The decision was to
add them as runtime dependencies of those models - not as a widening of the product scope,
and not as a decision about the separate set of production-only files.

| file | bytes | sha256 |
| --- | --- | --- |
| `scenes/packed/textures/nawah_plaster_nawah_plaster_diff_4k.jpg` | 25,255 | `61a4cbdebf59b2d22f70d3b315e08605480740cda73e5cf23233af5282adacb8` |
| `scenes/packed/textures/nawah_plaster_nawah_plaster_ao_4k.jpg` | 25,302 | `09c38578beae510ae6214c55d2b7ca2a2aea4211a471acb729b2df3042483a53` |
| `scenes/packed/textures/nawah_plaster_nawah_plaster_nor_gl_4k.png` | 96,265 | `c8adbbad09cf41991e7c74b198c4a58b4c667054bfe502020a6f874928b75c2a` |
| `scenes/packed/textures/tex_wall-grime.png` | 98,235 | `00cb8057159ebe9f5f8b8f85d110ac52e848186e8a12bd9a3f65c06796d64037` |

Total 245,057 bytes, copied from production byte for byte, no re-encoding.

Where they are referenced, read out of the models themselves (a uri resolves beside the
model, so `../textures/<name>` is `scenes/packed/textures/<name>`):

- `tex_wall-grime.png` - all 17 reconciled models
- `nawah_plaster_..._diff_4k.jpg`, `..._ao_4k.jpg`, `..._nor_gl_4k.png` - six of them:
  `b01-plaster`, `b01-plaster-far`, `b04-plaster`, `b04-plaster-far`, `b07-plaster-far`,
  `b10-plaster-far`

## What the failure says if it ever comes back

`tools/smoke-test.sh` no longer dies silently. On a failed draw it prints the engine's log
and calls `tools/explain-missing.sh`, which names the files the models ask for and this
repository does not carry, quotes the engine's own count line, and says plainly that this
is a missing dependency rather than a broken build. Such a failure exits **3** instead of 1,
so it can be told apart from an ordinary failure by the exit code alone.

There is no skip in the check and none was added: a skip would make a broken build look
green. The check asks one question - are the files the models name present - and it answers
it either way.

## Scope

This settled the dependencies of the 17 models accepted on 2026-12-29. It did not decide
what to do about the rest of the files that exist in production and have no source here;
that question is still open and is not changed by this one.
