# ADR-0014: Rule 3 Does Not Apply to Software Without an Update Since 1999

## Status
**Accepted (2026-12-22, 22:27, owner decision).** Amends rule 3 of [AGENTS.md](../../../AGENTS.md), [ADR-0005](ADR-0005-asset-isolation.md) and [ADR-0013](ADR-0013-author-chosen-materials.md).

## Context
- Rule 3 keeps other people's copyrighted software out of the repository and the releases.
- ADR-0013 opened it for single materials that the owner lists, and rejected a general exception. This decision adds a general one, limited by date.

## Decision
The owner's words: "Any software which has not seen an update by its developer or publisher since December 31, 1999, is to be considered exempt from Rule 3 from this moment forward and treated as abandonware."

- **The test is the date of the last update** by the developer or publisher. The date and its source are written down before a piece of software is treated as exempt. If the date is not known, rule 3 applies.
- **No row in ADR-0013 is needed** for exempt software. ADR-0013 stays in force for materials that do not pass the test.
- **The whole product counts, not the single release** (owner, the same evening). An old release of a product that was updated after 1999 is not exempt.
  - Example: Apple's Universal Interfaces. The D11E4 headers are marked 3.0d4, and Apple's Carbon Porting Guide has an entry for 3.4d2 from 2000. They are not exempt.
- **Copland counts as a product of its own, so D11E4 is exempt** (owner, 22:50). Her words: "Copland is its own OS, abandoned by Apple, and developed from an abandonware source. The system that has been built around it is wholly new and freely distributed." Its last known release is D11E4, 1996. Where rule 3 or ADR-0013 says that Copland disk images are never published, this decision takes precedence. Apple's Macintosh ROMs are not part of Copland and stay excluded.
- **Licenses of exempt or chosen software** (owner, 22:50): "the licenses are to be treated as defunct." This is the project's position. The terms that a license states are still written down with the material.

## Consequences
- "Abandonware" is this project's term. It is not a legal status: the copyright holder keeps the rights, and an exemption from rule 3 is not a license. A holder can still ask for a removal.
- The two owner decisions above settle what the project's rules allow. They do not change what the copyright holders may claim.
- `.gitignore` and the release checks are unchanged. Nothing was added to the repository or to a release because of this decision. A change that adds a file names that file.
- Our own changes to exempt software stay patch recipes or source, so that the original and the change can be told apart.
