# Writes the names of all files inside the game's packages (.utoc) to one text file and zips it. Reads only: the game isn't started and nothing in its folder changes.
# The names say which effects, surfaces and models the game has, so that a test can show the right ones (first use: ice, docs/DECISIONS.md D58).
param(
    [string]$Paks = "C:\Program Files (x86)\Steam\steamapps\common\Expedition 33\Sandfall\Content\Paks",
    [string]$Work = "$env:PUBLIC\e33test"
)
$ErrorActionPreference = "Stop"
# C# 5 only, for Windows PowerShell 5.1. Layout of an .utoc: FIoStoreTocHeader (144 bytes), chunk ids (12 each), offsets (10), hash seeds (4), chunks without one (4), blocks (12),
# names of the packing methods, signatures if signed, then the directory: mount point, folders (4 numbers each), files (3 numbers each), names.
Add-Type -TypeDefinition @'
using System; using System.Collections.Generic; using System.IO; using System.Text;
public static class UtocNames {
    static string Str(BinaryReader r) {
        int n = r.ReadInt32();
        if (n == 0) return "";
        if (n < -70000 || n > 70000) throw new Exception("not a name: length " + n);
        return n > 0 ? Encoding.UTF8.GetString(r.ReadBytes(n), 0, n - 1) : Encoding.Unicode.GetString(r.ReadBytes(-2 * n), 0, -2 * n - 2);
    }
    public static string Read(string path, List<string> names) {
        using (FileStream f = new FileStream(path, FileMode.Open, FileAccess.Read, FileShare.ReadWrite))
        using (BinaryReader r = new BinaryReader(f)) {
            if (Encoding.ASCII.GetString(r.ReadBytes(16)) != "-==--==--==--==-") return "not an utoc file";
            int version = r.ReadByte(); f.Position = 20;
            long header = r.ReadUInt32(), entries = r.ReadUInt32(), blocks = r.ReadUInt32(), block = r.ReadUInt32(), methods = r.ReadUInt32(), method = r.ReadUInt32();
            r.ReadUInt32();
            long size = r.ReadUInt32();
            f.Position = 80; int flags = r.ReadByte();
            f.Position = 84; long seeds = version >= 4 ? r.ReadUInt32() : 0;
            f.Position = 96; long without = version >= 5 ? r.ReadUInt32() : 0;
            string about = "version " + version + ", flags " + flags + ", entries " + entries;
            if (size == 0) return about + ", no names inside";
            if ((flags & 2) != 0) return about + ", the names are encrypted";
            long at = header + entries * 22 + seeds * 4 + without * 4 + blocks * block + methods * method;
            if ((flags & 4) != 0) { f.Position = at; at += 4 + 2L * r.ReadInt32() + 20 * blocks; }
            // The directory begins with the mount point. Should the layout differ, it is looked for.
            f.Position = Math.Min(at, f.Length - 8); int first = r.ReadInt32();
            if (first < 2 || first > 1000 || Encoding.ASCII.GetString(r.ReadBytes(3)) != "../") {
                f.Position = 0; byte[] all = r.ReadBytes((int)f.Length); at = -1;
                for (int i = 148; i + 9 < all.Length && at < 0; i++)
                    if (all[i] == 46 && Encoding.ASCII.GetString(all, i, 9) == "../../../" && BitConverter.ToInt32(all, i - 4) >= 10 && BitConverter.ToInt32(all, i - 4) < 1000) at = i - 4;
                if (at < 0) return about + ", no directory found";
                about += ", directory found by searching"; size = f.Length - at;
            }
            f.Position = at;
            using (BinaryReader d = new BinaryReader(new MemoryStream(r.ReadBytes((int)size)))) {
                string mount = Str(d);
                uint[][] dirs = new uint[d.ReadInt32()][];
                for (int i = 0; i < dirs.Length; i++) dirs[i] = new uint[] { d.ReadUInt32(), d.ReadUInt32(), d.ReadUInt32(), d.ReadUInt32() };
                uint[][] files = new uint[d.ReadInt32()][];
                for (int i = 0; i < files.Length; i++) files[i] = new uint[] { d.ReadUInt32(), d.ReadUInt32(), d.ReadUInt32() };
                string[] text = new string[d.ReadInt32()];
                for (int i = 0; i < text.Length; i++) text[i] = Str(d);
                const uint none = 0xFFFFFFFF;
                Stack<KeyValuePair<uint, string>> todo = new Stack<KeyValuePair<uint, string>>();
                if (dirs.Length > 0) todo.Push(new KeyValuePair<uint, string>(0, mount));
                int had = names.Count;
                while (todo.Count > 0) {
                    KeyValuePair<uint, string> now = todo.Pop();
                    uint[] e = dirs[now.Key];
                    string here = e[0] == none ? now.Value : now.Value + text[e[0]] + "/";
                    if (e[2] != none) todo.Push(new KeyValuePair<uint, string>(e[2], now.Value));
                    if (e[1] != none) todo.Push(new KeyValuePair<uint, string>(e[1], here));
                    for (uint i = e[3]; i != none; i = files[i][1]) names.Add(here + text[files[i][0]]);
                }
                return about + ", names " + (names.Count - had);
            }
        }
    }
}
'@
$toc = @(Get-ChildItem $Paks -Recurse -Filter "*.utoc" -ErrorAction SilentlyContinue)
if (-not $toc) { Write-Host "STOP: no .utoc files in $Paks"; exit 1 }
$names = New-Object "System.Collections.Generic.List[string]"
$about = @()
foreach ($f in $toc) {
    try { $line = "$($f.Name): $([UtocNames]::Read($f.FullName, $names))" } catch { $line = "$($f.Name): BAD $($_.Exception.InnerException.Message)" }
    Write-Host "   $line"; $about += "# $line"
}
New-Item -ItemType Directory -Force $Work | Out-Null
$names.Sort([StringComparer]::OrdinalIgnoreCase)
$txt = Join-Path $Work "game-files.txt"; $zip = Join-Path $Work "game-files.zip"
[IO.File]::WriteAllLines($txt, [string[]]($about + $names.ToArray()))
Compress-Archive -Path $txt -DestinationPath $zip -Force
Write-Host "$($names.Count) names. Done, send me this file: $zip"
Write-Host ($names.Count -gt 1000)
