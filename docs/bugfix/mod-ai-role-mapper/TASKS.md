# Mod AI army-side remediae — tasks

**Locked plan:** `c:\Users\ZeroTwo\.cursor\plans\aimodmap_army_sides_84fef2e7.plan.md`  
**Status:** Implementation done — awaiting manual ROTR verify  
**shipClass:** hotfix

## Task packets

### T1 — AIModMap army-side cache + KindOf + INI load
- **Status:** done
- **Proof:** `populateArmySideCache` / `isNativeSide*` / KindOf via army sides; `TheFileSystem->doesFileExist` for AIModMap.ini

### T2 — Wire C++ AI native-side checks
- **Status:** done
- **Proof:** `isForeignTemplate`, `sideCanNeverField`, `doctrineRoster`, `doFindCommandCenter` via `AIModMap::isNativeSide*`

### T3 — Synthetic unit tests + docs README
- **Status:** done
- **Proof:** AliasGeneral/RealArmy tests; README updated

### T4 — Scoped verify + Release rebuild
- **Status:** done
- **Proof:** `test_gameengine.exe aimodmap` → 6 tests, 51 checks, 0 failed; `build.bat Release` → `GeneralsMD\Run\generals.exe` rebuilt
