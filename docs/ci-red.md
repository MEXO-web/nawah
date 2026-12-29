# Why the runtime check is red (2026-12-29)

The `runtime` job of the web preview workflow fails at `Build and draw`, right after
`--- drawing the packed corner ---`. That failure is known, explained, and deliberate.

## What happened

The 55 files reconciled on 2026-12-29 took their production bytes. Production's copies
of the 17 packed models name four texture files that the repository does not carry:

| file | size on production |
| --- | --- |
| `scenes/packed/textures/nawah_plaster_nawah_plaster_diff_4k.jpg` | 25,255 |
| `scenes/packed/textures/nawah_plaster_nawah_plaster_ao_4k.jpg` | 25,302 |
| `scenes/packed/textures/nawah_plaster_nawah_plaster_nor_gl_4k.png` | 96,265 |
| `scenes/packed/textures/tex_wall-grime.png` | 98,235 |

The scene `scenes/packed/corner.nawah` loads 70 models. The engine refuses a model whose
image cannot be read (`engine/asset/Gltf.cpp`: `refers to '<file>', which could not be read`),
so it skips those models and the check fails.

The repository's previous copies of the models referred only to textures that are present,
which is why this check passed before the reconciliation.

## Why the files are not added yet

They belong to the set of files that exist in production and have no source in the
repository. Adding them, or deciding they do not belong, is a product-scope question that
is still open: is the live site the product the repository must reproduce, or a showcase of
the engine while the product is the game? Until that is answered, this repository does not
grow by production-only files.

So the check stays red **on purpose**. It is not an oversight, and it is not to be silenced
with a skip in `tools/smoke-test.sh`: a skip would make a broken build look green.

## What the failure says now

`tools/smoke-test.sh` no longer dies silently. On a failed draw it prints the engine's log
and calls `tools/explain-missing.sh`, which names the missing files and the reason. A
missing dependency exits **3** instead of 1, so the run can be told apart from an ordinary
failure by its exit code alone.

## What closes it

One of two documented decisions:

1. these four files belong in the repository - then add them, and the check goes green by
   itself; or
2. they do not - then the models that name them need a source that does not depend on
   production-only files, and that is a change to the models, not to the check.

Either way the check is the thing that tells the truth; it is not the thing to adjust.
