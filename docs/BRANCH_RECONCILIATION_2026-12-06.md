# ASTEROID OS — Stage 4D / 4F Branch Reconciliation

**Date:** 2026-12-06  
**Target branch:** `management-asteroid-os`  
**Target pre-reconciliation HEAD:** `4b1c586522e818bb4d762b7248f4407704d4df85`  
**Kernel language:** Freestanding C (x86-64)

## Source branch heads

- Stage 4D security: `04153ff09bf2f74755a37fa1c7b044291bf56fde`
- Stage 4F networking/firewall: `cc4efd2b264d97c6415b2160cdf2eb0eff57ab53`

Both source branches diverged from the management development line. They are being joined into management history with this reconciliation commit. `main`, `backup-asteroid-os`, `backup/ring3-cleanroom-stable-2026-12-03`, and `audit/main-security-validation` are not changed by this operation.

## Recursive tree audit

The source trees were compared by path and Git blob SHA against the management tree at `4b1c586522e818bb4d762b7248f4407704d4df85`.

| Source | Source blobs | Paths missing from management | Identical blobs | Same path, different blob |
|---|---:|---:|---:|---:|
| Stage 4D | 78 | 0 | 54 | 24 |
| Stage 4F | 112 | 0 | 99 | 13 |

Every file path in both source trees exists in the management tree. Where blob contents differ, the management-branch version is retained as the resolved version; no older source file is blindly copied over newer management code. This is a content/path audit, not a claim that every blob is byte-identical.

## Reviewed resolutions

### Stage 4D — kernel security

- The management syscall implementation includes process/console/filesystem capability checks not present in the Stage 4D source snapshot.
- The user-address range helper retains the same canonical-boundary and overflow checks.
- The Stage 4D test expected `asteroid_user_address_add(0, 0, ...)` to fail, although the helper's arithmetic contract accepts that zero-offset calculation. The management test reflects the implementation and keeps explicit upper-bound/overflow checks. The older contradictory assertion is not imported.
- The more developed management syscall and test versions are retained.

### Stage 4F — networking and firewall

- The Stage 4F source firewall header predates the expanded packet metadata now present in management.
- Management packet metadata includes IPv4 validity, source-address validity, ARP-probe classification, source/destination IPv4 addresses, protocol, ports, TCP flags and sequence/acknowledgement values, and packet time ticks.
- Management includes the additional `net_guard` anti-spoof and per-source/protocol/direction token-bucket rate limiter, plus connection tracking. These modules are not present in the older Stage 4F source snapshot.
- Management retains the newer firewall, network guard, connection tracking, tests, and updated integration.

## Reconciliation boundary

This commit records the branch-history consolidation and the audited resolution. The management tree remains the canonical resolved tree; the source branches are preserved for traceability until their separately requested deletion is verified. No files are removed, and no change is made to `main` or the backup/historical branches.

## CI gate

The previous management HEAD had passing Boot Pipeline and CodeQL runs. This reconciliation commit must receive its own fresh Boot Pipeline and CodeQL results before it is treated as verified.