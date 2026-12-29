# Where the engine and the launcher come from

`engine/` and `recomp-ui/` are **modified copies** of the projects below. They were taken at these revisions and then changed for this port (netplay with rollback and encryption, performance, sound, the bilingual launcher, ROM and BIOS checks, the game compiled on the player's PC, builds without fixed paths). They are kept here as plain folders so that one clone is enough to build.

| Folder | Upstream | Revision |
|---|---|---|
| `engine` | https://github.com/mstan/gbarecomp.git | `378a1d2c067f93a62671a1d46986b8bf6b6b80bb` |
| `engine/external/arm-recomp-core` | https://github.com/mstan/arm-recomp-core.git | `321d25ba46c7e2abc8929529b17812720c65b3dc` |
| `engine/external/recomp-net` | https://github.com/RetroPortingToolKit/recomp-net.git | `8c76fb643339144a3a84d5ba8f5defe6250dcd26` |
| `engine/external/rbengine` | https://github.com/RetroPortingToolKit/rbengine.git | `2a03e73693acee0fb78076ea058642c931bef12e` |
| `engine/external/shared-cores/recomp-mod-core` | https://github.com/mstan/recomp-mod-core.git | `7bf874d692243bba04edba9c277bb6b28153a5d8` |
| `engine/external/shared-cores/recomp-audio-core` | https://github.com/mstan/recomp-audio-core.git | `40d04b4eedb93a154160c6afc0be624cc0ee7501` |
| `engine/external/shared-cores/recomp-presentation-core` | https://github.com/mstan/recomp-presentation-core.git | `44f71f7c556f5954b1f499250c57586d0488c1fd` |
| `engine/external/shared-cores/recomp-persistence-core` | https://github.com/mstan/recomp-persistence-core.git | `6d5d4a17284a1871087d6c06575c505b8de29ba2` |
| `engine/external/shared-cores/recomp-input-core` | https://github.com/mstan/recomp-input-core.git | `28a604ef9cded7453df617367f8308ea53aab3d6` |
| `engine/external/shared-cores/recomp-diagnostics-core` | https://github.com/mstan/recomp-diagnostics-core.git | `d68c0783fa2b0c262ef36323b6abb54ce6417211` |
| `recomp-ui` | https://github.com/RetroPortingToolKit/recomp-ui.git | `b36636d4baf3c166c89f1ce91f16f9b248ca287b` |

Left out on purpose: artwork and profiles' pictures of other consoles, Android and web packaging, the mGBA test oracle, the optional hqx filter, the optional GPL audio backend, and every generated file.

Their licenses are described in [THIRD_PARTY_LICENSES.md](THIRD_PARTY_LICENSES.md). Problems found in this port should be reported here, not to those projects.
