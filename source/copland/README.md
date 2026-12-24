# source/copland: source index

Freestanding C99 PowerPC 601 modules. `make pef` builds every module below into `build/pef/`; the
manifest for each is in `config/pef/`.

| Directory | Modules |
|---|---|
| `kernel/` | `page_allocator`, `pool_allocator`, `copland_local_diag` |
| `drivers/` | `block_storage_server_d11e4`, `bs_usb_mass_storage`, `b2s_drivers`, `device_manager_server`, `framebuffer_server` |
| `system/` | `server_mgr`, `process_server`, `gestalt_hardware`, `debugger_switch`, `power_debugger`, `sounds_monitors`, `energy`, `control_panels_startup`, `opencarbon`, `opencarbon_networking`, `blue_box_68k_exception_vectors`, and the three below |

## Built but not shipped

These modules are compiled and turned into PEFs by `make pef` so they keep building, but no image
builder, `goldenpatch` step or `config/pef/canonical/` entry installs them (review item B7 / A1-06,
owner decision 2026-12-19: build them rather than move them to an attic).

| Module | Source | Manifest | PEF | Notes |
|---|---|---|---|---|
| NameRegistryServer | `system/name_registry_server.c` | `config/pef/name_registry_server.json` | `NameRegistryServer.pef` | Bootstrap and transactions only. The three shared counters and the registry ID are data imports from `NameRegistryGlobals`. |
| HFSFileSystem | `system/hfs_filesystem.c` | `config/pef/hfs_filesystem.json` | `HFSFileSystem.pef` | Agent init and entry skeleton; the request dispatch is not reconstructed. |
| CodeFragmentServer | `system/code_fragment_server.c` | `config/pef/code_fragment_server.json` | `CodeFragmentServer.pef` | Two-phase initialisation only. |

None of the three calls an import with nine or more argument words, so none needs `import_stack_words`.
The headers declare more entry points than the sources define; only the defined ones are exported.
