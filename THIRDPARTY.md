# Third-party components

Vendored under `code/thirdparty/` and wired by `cmake/libraries/`.

| Component | Licence |
|---|---|
| SDL2 headers (`SDL2-2.32.8`) | zlib |
| Vulkan headers (`vulkan/`) | Apache-2.0 |
| OpenAL Soft headers (`openal-soft-1.24.3`) | LGPL-2.1 |
| libmad | GPL-2.0 |
| libogg (`1.3.6`), libvorbis (`1.3.7`) | BSD-3-Clause |
| opus (`1.5.2`), opusfile (`0.12`) | BSD-3-Clause |
| libjpeg (`jpeg-9f`) | IJG |
| zlib (`1.3.1`) | zlib |
| curl (`8.15.0`) | curl |
| GameSpy SDK (`code/gamespy/`) | GameSpy SDK licence |

`code/gamespy/`, `code/tools/` and the other vendored directories under
`code/` keep their own upstream notices, restored verbatim; they
are never relabelled with a project licence identifier. `PROVENANCE.tsv` records
each of them as `vendored`.

The Elite Force II SDK-derived and retail-reconstructed parts of the tree are not
third-party libraries and are not covered by this file: their terms, and the
reason no single licence covers the tree, are in `LICENSING.md`. The SDK
Agreement ships verbatim at `docs/EF2-SDK-licenseAgreement.txt`.
