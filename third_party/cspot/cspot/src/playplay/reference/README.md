# PlayPlay response mixing (2026 lineage)

The deobfuscation the license endpoint's `obfuscated_key` needs today, in
C++: `playplay::DeriveKey(obfuscated16) -> aes16`.

Ported mechanically from the Kotlin in this folder (Natune/ArchiveTune's
port of echo-spotify-extension's pure-Kotlin pipeline, itself reverse
engineered from the 2026 desktop/mobile clients). The earlier attempt in
`../unplayplay/` (re-unplayplay, 2024) is kept for reference but no longer
matches the server: its keys do not decrypt the CDN stream anymore.

Regenerate after editing the Kotlin (needs Python 3):

    cd third_party/cspot/cspot/src/playplay
    python3 reference/generate.py reference/PlayPlayLeaves.kt \
        reference/PlayPlayPipeline.kt .

The generator (`reference/transpile.py`) keeps Kotlin Long semantics
(int64_t everywhere, arithmetic shifts except `ushr`) and parenthesises
every infix operation, because C++ shift/and/xor/or precedence differs from
Kotlin's single-level infix rule. The leaf table and the 194 leaf functions
are data + straight-line arithmetic; the pipeline's hash-map plumbing is
reproduced with `LMap`, `R`/`S`/`G` mirroring the Kotlin `e`/`g` maps.