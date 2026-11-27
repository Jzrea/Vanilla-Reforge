# Task: cleanup-scratch

**Role:** Builder  
**Status:** done  
**Depends:** none  
**Parallel:** yes (with Stage 1)

## Objective

Delete plan-mode scratch artifacts left in `GeneralsMD/Run/`.

## Ordered steps

1. Delete `GeneralsMD/Run/_extract_PlayerTemplate.ini` if present.
2. Delete directory `GeneralsMD/Run/_rotr_pt_extract/` if present (and contents).
3. Confirm both paths are gone. Do not delete any other Run files.

## Owned files

- `GeneralsMD/Run/_extract_PlayerTemplate.ini` (delete)
- `GeneralsMD/Run/_rotr_pt_extract/` (delete)

## MUST NOT

- Touch anything under the GLM mod library.
- Delete other Run artifacts (logs, exe, bigs).
- Commit/push.

## Proof

Both paths `Test-Path` false.
