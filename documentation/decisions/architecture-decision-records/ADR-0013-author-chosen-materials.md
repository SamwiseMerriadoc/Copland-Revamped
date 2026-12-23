# ADR-0013: Exception to Rule 3 for Author-Chosen Materials

## Status
**Accepted (2026-12-22, owner decision).** Three materials are listed. Amended the same day by [ADR-0014](ADR-0014-abandonware-exemption.md): software without an update since 1999 needs no row here, and Copland itself is exempt. Amends [ADR-0005](ADR-0005-asset-isolation.md) and rule 3 of [AGENTS.md](../../../AGENTS.md).

## Context
- Rule 3 says that public releases contain only derived patch recipes, C99 source and toolchain scripts, never copyrighted Apple binaries.
- The owner wants to ship chosen third-party software with the operating system. Under rule 3 as it stood, no release could contain it.

## Decision
**The owner may choose materials that ship with the project although rule 3 would keep them out ("author-chosen materials").**

- **Only the owner chooses.** Agents propose, and never add a material on their own.
- **Only what is listed is covered.** The table below names each material with its version, source, SHA-256, the date of the owner's decision, how it ships, and what its license says about redistribution. The row is written before the material is first committed or published.
- **What stays as it was.** Apple ROMs are never committed or published. (Copland disk images were named here too, until ADR-0014 exempted Copland the same day.) Everything that is not in the table falls under rule 3 unchanged.
- **Our own changes to a listed material** are kept as patch recipes or source, as for the operating system, so that the unchanged original and our change can be told apart.

| Material | Version | Source and SHA-256 | Decided | How it ships | License on redistribution |
| --- | --- | --- | --- | --- | --- |
| Apple's Chicago typeface, as a **subset inside the nightly report PDFs** in [`documentation/reports/`](../../reports/README.md). Nothing else: not the font files, and no other document. | TrueType, 1990-91; the bold and oblique styles are derived from it by the project | `Fonts/Chicago` of the D11E4 release; the font taken out of it: `f62cb439af50c09de2e31fd6bfa53ffb54c0fe35619f78bc8ae1abd8a2611496` | 2026-12-22 | Embedded in each PDF, only the characters that the document uses | Copyright notice in the font: Apple Computer, Type Solutions and The Font Bureau, 1990-91. No permission to redistribute is known |
| **Apple's Copland headers**, for the SDK: the C headers of the Mac OS 8 DDK 0.4 disc (336 files in the project's copy). Not the disc itself, its link libraries, IDL files or samples. | DDK 0.4, June 1996; 243 of the files are marked "Universal Interfaces 3.0d4" | `copland_d11e4_jun_1996_mac_os_8_ddk_0.4_original_cd_image.dmg`: `c84d09eb1a7d6c2995dea7df9e515c8f3bbe94ca35f7b742d99bc5768697e706`. The list with a SHA-256 for each file is added before the first commit that contains them | 2026-12-22, 22:50 | Inside the SDK, in a folder of their own, with line ends and characters converted and nothing else changed | Copyright Apple Computer. The disc's read-me calls its contents confidential, and no permission to redistribute is known. The owner treats the licenses as defunct (ADR-0014) |
| **The SOM headers**, for the SDK: the 15 files in `CIncludes` and the 4 IDL files in `SOMIncludes` of "SOMobjects for Mac OS". Apple's window, dialog and button headers include them. Not the SOM compiler, the library, the manuals or the samples. | SOMobjects for Mac OS, files dated February 1996; the last update of the product was not found, so ADR-0014 does not cover them | `OpenDoc Developer Release 5 Apple Computer.iso`: `7e6368d42e0cfa7c690ec638cc2ff8d7cbb53825e407aa5e8f451112d15f9f38`. The list with a SHA-256 for each file is added before the first commit that contains them | 2026-12-22 | Inside the SDK, as for the Copland headers | Copyright IBM and Apple Computer. The disc's list of files that may be passed on names SOMobjects for Mac OS in object form, not its headers. The owner treats the licenses as defunct (ADR-0014) |

## Alternatives
- **Keep rule 3 without an exception:** each such program would have to come from the user's own copy. This stays possible for every material and needs no row here.
- **A general exception for all Apple software of the period:** rejected; it would leave rule 3 without effect.

## Consequences
- A release can contain software that others own. The owner carries that decision for each material, and the last column of the table keeps the license terms in view.
- A listed material can be removed again by a new release. Copies already downloaded cannot be recalled.
- `.gitignore` and the release checks stay as they are until a material is listed that ships as a file of its own; that change names the exact files. The typeface needs no change: it exists only inside the PDFs.
