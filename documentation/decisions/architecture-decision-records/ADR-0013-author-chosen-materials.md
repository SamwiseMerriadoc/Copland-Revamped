# ADR-0013: Exception to Rule 3 for Author-Chosen Materials

## Status
**Accepted (2026-12-22, owner decision).** No material is listed yet. Amends [ADR-0005](ADR-0005-asset-isolation.md) and rule 3 of [AGENTS.md](../../../AGENTS.md).

## Context
- Rule 3 says that public releases contain only derived patch recipes, C99 source and toolchain scripts, never copyrighted Apple binaries.
- The owner wants to ship chosen third-party software with the operating system. Under rule 3 as it stood, no release could contain it.

## Decision
**The owner may choose materials that ship with the project although rule 3 would keep them out ("author-chosen materials").**

- **Only the owner chooses.** Agents propose, and never add a material on their own.
- **Only what is listed is covered.** The table below names each material with its version, source, SHA-256, the date of the owner's decision, how it ships, and what its license says about redistribution. The row is written before the material is first committed or published.
- **What stays as it was.** Apple ROMs and Copland disk images are never committed or published. Everything that is not in the table falls under rule 3 unchanged.
- **Our own changes to a listed material** are kept as patch recipes or source, as for the operating system, so that the unchanged original and our change can be told apart.

| Material | Version | Source and SHA-256 | Decided | How it ships | License on redistribution |
| --- | --- | --- | --- | --- | --- |
| *none yet* | | | | | |

## Alternatives
- **Keep rule 3 without an exception:** each such program would have to come from the user's own copy. This stays possible for every material and needs no row here.
- **A general exception for all Apple software of the period:** rejected; it would leave rule 3 without effect.

## Consequences
- A release can contain software that others own. The owner carries that decision for each material, and the last column of the table keeps the license terms in view.
- A listed material can be removed again by a new release. Copies already downloaded cannot be recalled.
- `.gitignore` and the release checks stay as they are until the first material is listed; that change names the exact files.
