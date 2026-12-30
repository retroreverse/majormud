# MajorMUD (`WCCMMUD.DLL, WCCMMPLS.DLL`)

Unified MajorBBS / Worldgroup source repository (DOS + NT + support utilities).

## Status Summary

| Field | Value |
|---|---|
| **Module / Game** | MajorMUD |
| **DLL / Binary ID(s)** | `WCCMMUD.DLL, WCCMMPLS.DLL` |
| **Version(s)** | 1.11p (WG2 DOS & WG3 NT) |
| **DOS Platform** | Yes (BC++ 4.5 NE16) |
| **NT Platform** | Yes (BC++ 5.0 PE32) |
| **DOS Byte-Exact** | Whole-DLL Exact (+ `WCCMMUTL.EXE`) |
| **NT Byte-Exact** | Whole-DLL Exact (`WCCMMUD.DLL` + `WCCMMPLS.DLL` + 5/6 utils) |
| **Humanization** | Full |
| **Source Unification** | DOS (`dos/`, from Forgejo) + NT (`nt/`, local) + `utils/majormud-utils/` unified in one repo |
| **Support Utilities** | 6/7 offline utilities & NT `WCCMMPLS.DLL` in `utils/majormud-utils/` |

## Follow-Up Sweep Notes

- DOS (`SOURCE/MMUD`) and NT (`nt/src`) are both byte-exact & fully humanized; candidate for `#ifdef GCWINNT` source-level unification in sweep.

## Build & Verification

```bash
python3 build.py                 # build & verify all targets (DOS, NT, utils)
python3 build.py --target dos    # DOS only (or BUILD_TARGET=dos)
python3 build.py --target nt     # NT only  (or BUILD_TARGET=nt)
python3 build.py --target utils  # support utilities only
```

Original per-target handoff and recovery notes are preserved in `dos/`, `nt/`, `utils/`, or `docs/`.
