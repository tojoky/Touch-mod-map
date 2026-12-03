#!/usr/bin/env python3
"""Construit Miami_Blitz_Tojoky.ipa depuis l'IPA d'origine, en une seule commande :
   python3 build_tojoky.py Miami_Blitz_by_sg9fex.ipa Miami_Blitz_Tojoky.ipa
   (prérequis : pip install ziglang)
Étapes : compile TouchMod.c -> dylib iOS, ajoute le dylib dans le binaire, renomme l'app,
ajoute l'option dans les Réglages, réemballe l'IPA."""
import os, shutil, struct, subprocess, sys, tempfile, zipfile, plistlib

HERE = os.path.dirname(os.path.abspath(__file__))
APP = "Payload/subwaysurfers.app"

def compile_dylib(out):
    subprocess.check_call([sys.executable, "-m", "ziglang", "cc", "-target", "aarch64-macos", "-dynamiclib", "-O2", "-Wall",
        "-install_name", "@executable_path/Frameworks/TouchMod.dylib", "-o", out, os.path.join(HERE, "TouchMod.c")])

def fix_dylib(src, dst):
    """Rend le dylib valide pour iOS : plateforme iOS, segments alignés, sans LC_LOAD_DYLINKER ni signature."""
    d = bytearray(open(src, "rb").read())
    ncmds, socmds = struct.unpack_from("<II", d, 16)
    off, cmds = 32, []
    for _ in range(ncmds):
        c, s = struct.unpack_from("<II", d, off); cmds.append((c, bytes(d[off:off + s]))); off += s
    sigoff = [struct.unpack_from("<II", b, 8)[0] for c, b in cmds if c == 0x1d][0]
    res = []
    for c, b in cmds:
        if c in (0xe, 0x1d): continue
        b = bytearray(b)
        if c == 0x32: struct.pack_into("<III", b, 8, 2, 0x000D0000, 0x000D0000)       # iOS 13
        if c == 0x19:
            nm = bytes(b[8:24]).split(b"\0")[0]; fo = struct.unpack_from("<Q", b, 40)[0]
            if nm in (b"__TEXT", b"__DATA_CONST", b"__DATA"):
                struct.pack_into("<Q", b, 32, 0x4000); struct.pack_into("<Q", b, 48, 0x4000)
            if nm == b"__LINKEDIT": struct.pack_into("<Q", b, 48, sigoff - fo)
        res.append(bytes(b))
    body = b"".join(res)
    d[32:32 + socmds] = b"\0" * socmds; d[32:32 + len(body)] = body
    struct.pack_into("<II", d, 16, len(res), len(body))
    open(dst, "wb").write(bytes(d[:sigoff]))

def patch_binary(data):
    """Ajoute LC_LOAD_DYLIB @executable_path/Frameworks/TouchMod.dylib dans l'espace libre de l'en-tête."""
    b = bytearray(data)
    assert struct.unpack_from("<I", b, 0)[0] == 0xfeedfacf, "binaire arm64 attendu"
    ncmds, sz = struct.unpack_from("<II", b, 16)
    path = b"@executable_path/Frameworks/TouchMod.dylib\0"
    if path in bytes(b[32:32 + sz]): return bytes(b)
    end, cs = 32 + sz, (24 + len(path) + 7) // 8 * 8
    assert not any(b[end:end + cs]), "pas de place dans l'en-tête"
    struct.pack_into("<IIIIII", b, end, 0xC, cs, 24, 2, 0x10000, 0x10000); b[end + 24:end + 24 + len(path)] = path
    struct.pack_into("<II", b, 16, ncmds + 1, sz + cs)
    return bytes(b)

def main(src, dst):
    tmp = tempfile.mkdtemp()
    raw, fixed = os.path.join(tmp, "raw.dylib"), os.path.join(tmp, "TouchMod.dylib")
    compile_dylib(raw); fix_dylib(raw, fixed)
    pkg = os.path.join(tmp, "pkg"); os.makedirs(os.path.join(pkg, APP, "Frameworks")); os.makedirs(os.path.join(pkg, APP, "Settings.bundle"))
    z = zipfile.ZipFile(src)
    open(os.path.join(pkg, APP, "subwaysurfers"), "wb").write(patch_binary(z.read(APP + "/subwaysurfers")))
    shutil.copy(fixed, os.path.join(pkg, APP, "Frameworks", "TouchMod.dylib"))
    raw_plist = z.read(APP + "/Info.plist")
    p = plistlib.loads(raw_plist)
    p["CFBundleDisplayName"] = p["CFBundleName"] = "Miami Blitz Tojoky"
    plistlib.dump(p, open(os.path.join(pkg, APP, "Info.plist"), "wb"), fmt=plistlib.FMT_BINARY if raw_plist[:6] == b"bplist" else plistlib.FMT_XML)
    plistlib.dump({"PreferenceSpecifiers": [
        {"Type": "PSGroupSpecifier", "Title": "Miami Blitz Tojoky", "FooterText": "New Touch : enchaîne les swipes sans lever le doigt."},
        {"Type": "PSToggleSwitchSpecifier", "Title": "New Touch", "Key": "newtouch_enabled", "DefaultValue": True}]},
        open(os.path.join(pkg, APP, "Settings.bundle", "Root.plist"), "wb"), fmt=plistlib.FMT_XML)
    for f in ("subwaysurfers", "Frameworks/TouchMod.dylib"): os.chmod(os.path.join(pkg, APP, f), 0o755)
    shutil.copy(src, dst)
    subprocess.check_call(["zip", "-q", "-r", os.path.abspath(dst), "Payload"], cwd=pkg)
    shutil.rmtree(tmp); print("OK ->", dst)

if __name__ == "__main__":
    main(sys.argv[1], sys.argv[2])
